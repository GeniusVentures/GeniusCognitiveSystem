/**
 * @file       test_gcs_ffi.cpp
 * @brief      Smoke tests for the gcs_ffi four-function C ABI (D-27/D-29).
 * @details    Exercises the ABI exactly as Dart will: gcs_init over serialized
 *             gcs.chat.GcsConfig bytes (codec-tagged per D-29), argument
 *             validation on gcs_publish/gcs_subscribe, and null-safe shutdown.
 *
 *             EMBEDDED-NODE CONTRACT (2026-09-19 live-app fix): gcs_init
 *             boots the embedded GeniusSDK node itself when none exists in
 *             the process (empty mnemonic = child-wallet contract: reuse the
 *             wallet persisted under the base path, create one when none
 *             exists), so a valid config yields a live handle even with no
 *             external boot; gcs_shutdown pairs that internal boot with node
 *             teardown. The null-return failure classes below are all
 *             rejected BEFORE the boot (null/empty/garbage bytes,
 *             unsupported codec).
 *
 *             Shutdown discipline: TearDown conditionally calls gcs_shutdown
 *             on any non-null handle — the GcsGlobalDb destructor touches
 *             asio::io_context internals and, if left to static destruction
 *             after __cxa_finalize, a "pthread lock: Invalid argument" abort
 *             fires at process exit (same reasoning as the GeniusElm FFI test).
 * @date       2026-08-26
 */

#include "ffi/gcs_core.h"
#include "proto/gcs_chat.pb.h"
#include "lib/gcs_core.hpp"
#include "lib/gcs_crypto.hpp"
#include "lib/gcs_entity_store.hpp"
#include "lib/gcs_membership.hpp"
#include "lib/gcs_room_session.hpp"
#include "lib/gcs_room_session_codec.hpp"

// Vendored Dart API_DL headers (reached through gcs_ffi's PUBLIC src/ include
// dir): the fake-table seam lets the pushed GcsEvent bytes land in a process
// capture log instead of a (nonexistent) Dart VM. The entry names/types match
// the cold-boot/sdk FFI fixtures (test_gcs_ffi_coldboot.cpp).
#include "ffi/dart_api_dl.h"
#include "ffi/dart_version.h"
#include "ffi/internal/dart_api_dl_impl.h"

// Own main() (std::_Exit after RUN_ALL_TESTS): gcs_init boots the embedded
// node INSIDE gcs_ffi's image, so this binary has the same exit-time
// straggler exposure as the SDK-booting tests — the node's detached retry
// threads must never observe static destruction (run 35924087303 x86 Debug:
// 8/8 passed, then "pthread lock: Invalid argument" abort at exit; see
// gcs_exit_main.hpp).
#include "gcs_exit_main.hpp"

#include "account/GeniusSigner.hpp"
#include "test_gcs_member_helpers.hpp"
#include "test_wait_condition.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>
#include <vector>

#include <gtest/gtest.h>

namespace
{
    /// Parse-failure config input — field-number/wire-type bytes protobuf rejects.
    constexpr const char kGarbageConfig[] = "\xff\xff\xff\xff";
    /// Dart -> C++ ingress topic (D-27: commands are topic publishes).
    constexpr const char *kCommandTopic = "gcs/command";
    /// Event-stream topic used by the subscribe argument-validation cases.
    constexpr const char *kEventTopic = "gcs/event";
    /// Arbitrary non-zero Dart NativePort id for subscribe validation.
    constexpr int64_t kTestDartPort = 1234;
    /// Number of gcs_init calls in the repeated-init case.
    constexpr int kRepeatedInitCallCount = 3;
    /// Pinned pubsub listen port for the embedded node, written to
    /// network_config.json under the node base path in SetUp (the config db
    /// path is <tmp>/db, so the base path is the tmp dir). GeniusNode derives
    /// ports as 40001 + hash%301 with no availability probe, so parallel node
    /// processes can collide on a derived port (observed in SuperGenius CI —
    /// child_registration.cpp); the pin sits OUTSIDE the derived range.
    constexpr uint16_t kPinnedPubsubPort = 41500;
    /// Fixed valid BIP39 mnemonic booted by every fixture config. The embedded
    /// node needs a deterministic active account so the production
    /// issuer-signing seam can be built at gcs_init (04-15 makes mint/redeem
    /// require it; an empty mnemonic would leave the seam unset and reject
    /// every invite). Tests exercise the production wiring — there is no
    /// test-only seam override.
    constexpr const char kTestMnemonic[] =
        "abandon abandon abandon abandon abandon abandon abandon abandon "
        "abandon abandon abandon about";
    /// Arbitrary non-zero fake Dart NativePort id (pushed-event capture seam).
    constexpr int64_t kFakeDartPort = 7777;

    /**
     * @brief Thread-safe log of payloads posted to the fake Dart port.
     *
     * gcs_ffi posts synchronously under its own mutex; the separate mutex here
     * keeps the capture self-contained (mirrors test_gcs_ffi_coldboot.cpp).
     */
    class PushedEventLog
    {
    public:
        /**
         * @brief Appends one posted typed-data (uint8) payload.
         *
         * @param[in] data   Payload bytes.
         * @param[in] length Payload length in bytes.
         */
        void Add( const char *data, size_t length )
        {
            std::lock_guard<std::mutex> lock( m_mutex );
            m_events.emplace_back( data, length );
        }

        /**
         * @brief Returns the buffered payloads and clears the log.
         *
         * @return All payloads posted since the previous Take, in order.
         */
        std::vector<std::string> Take()
        {
            std::lock_guard<std::mutex> lock( m_mutex );
            return std::exchange( m_events, std::vector<std::string>{} );
        }

    private:
        std::mutex m_mutex;                ///< guards m_events
        std::vector<std::string> m_events; ///< posted payloads in order
    };

    /// Process-global capture sink — the C callback carries no user-data slot.
    PushedEventLog g_pushedEvents;

    /**
     * @brief Fake Dart_PostCObject: captures typed-data (uint8) posts.
     *
     * @param[in] port    The registered fake port id (unused).
     * @param[in] message The posted CObject.
     * @return true (the post "succeeded").
     */
    bool FakePostCObject( Dart_Port_DL port, Dart_CObject *message )
    {
        (void)port;
        if ( message->type == Dart_CObject_kTypedData
             && message->value.as_typed_data.type == Dart_TypedData_kUint8 )
        {
            g_pushedEvents.Add( reinterpret_cast<const char *>( message->value.as_typed_data.values ),
                                static_cast<size_t>( message->value.as_typed_data.length ) );
        }
        return true;
    }

    /**
     * @brief Installs the fake API_DL table into gcs_ffi so pushed GcsEvent
     *        bytes land in g_pushedEvents instead of a (nonexistent) Dart VM.
     *
     * @return true when the library accepted the table (major version match).
     */
    bool InstallFakeApiDlTable()
    {
        static const DartApiEntry kEntries[] = {
            { "Dart_PostCObject", reinterpret_cast<void ( * )()>( &FakePostCObject ) },
            { nullptr, nullptr },
        };
        static const DartApi kTable = { DART_API_DL_MAJOR_VERSION, DART_API_DL_MINOR_VERSION, kEntries };
        return Dart_InitializeApiDL( const_cast<DartApi *>( &kTable ) ) == 0;
    }

    /**
     * @brief Extracts the newest SpaceTree among captured event payloads.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @return The last SpaceTree payload found, or nullopt when none pushed.
     */
    std::optional<gcs::chat::SpaceTree> FindLatestSpaceTree( const std::vector<std::string> &events )
    {
        std::optional<gcs::chat::SpaceTree> latest;
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( event.ParseFromString( eventBytes ) && event.has_space_tree() )
            {
                latest = event.space_tree();
            }
        }
        return latest;
    }

    /**
     * @brief Extracts the newest MemberList payload for a scope.
     *
     * @param[in] events  Pushed payload bytes (one serialized GcsEvent each).
     * @param[in] scopeId The scope whose roster is wanted.
     * @return The last matching MemberList payload, or nullopt when none pushed.
     */
    std::optional<gcs::chat::MemberList> FindLatestMemberList( const std::vector<std::string> &events,
                                                               const std::string &scopeId )
    {
        std::optional<gcs::chat::MemberList> latest;
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( event.ParseFromString( eventBytes ) && event.has_member_list()
                 && event.member_list().scope_id() == scopeId )
            {
                latest = event.member_list();
            }
        }
        return latest;
    }

    /**
     * @brief Extracts the newest InviteLink payload among captured events.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @return The last InviteLink payload found, or nullopt when none pushed.
     */
    std::optional<gcs::chat::InviteLink> FindLatestInviteLink( const std::vector<std::string> &events )
    {
        std::optional<gcs::chat::InviteLink> latest;
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( event.ParseFromString( eventBytes ) && event.has_invite_link() )
            {
                latest = event.invite_link();
            }
        }
        return latest;
    }

    /**
     * @brief Whether any captured payload is an ErrorNotice (D-29 raw string).
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @return true when at least one payload carries an ErrorNotice.
     */
    bool HasErrorNotice( const std::vector<std::string> &events )
    {
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( event.ParseFromString( eventBytes ) && event.has_error() )
            {
                return true;
            }
        }
        return false;
    }

    /**
     * @brief Reports whether any captured RoomList payload carries the topic.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @param[in] topic   The room topic to look for.
     * @return true when at least one RoomList lists the topic.
     */
    bool RoomListCarriesTopic( const std::vector<std::string> &events, const std::string &topic )
    {
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( !event.ParseFromString( eventBytes ) || !event.has_room_list() )
            {
                continue;
            }
            for ( const std::string &listed : event.room_list().room_topic() )
            {
                if ( listed == topic )
                {
                    return true;
                }
            }
        }
        return false;
    }

    /**
     * @brief Extracts the newest RoomList payload among captured events.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @return The last RoomList payload found, or nullopt when none pushed.
     */
    std::optional<gcs::chat::RoomList> FindLatestRoomList( const std::vector<std::string> &events )
    {
        std::optional<gcs::chat::RoomList> latest;
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( event.ParseFromString( eventBytes ) && event.has_room_list() )
            {
                latest = event.room_list();
            }
        }
        return latest;
    }

    /**
     * @brief The pushed-event kind sequence ("space_tree" / "member_list" /
     *        "room_list" / "error" / "other") — the CR-02 order assertions
     *        read the arm's publish order by kind.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @return The kind names in push order.
     */
    std::vector<std::string> EventKinds( const std::vector<std::string> &events )
    {
        std::vector<std::string> kinds;
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( !event.ParseFromString( eventBytes ) )
            {
                kinds.push_back( "other" );
            }
            else if ( event.has_space_tree() )
            {
                kinds.push_back( "space_tree" );
            }
            else if ( event.has_member_list() )
            {
                kinds.push_back( "member_list" );
            }
            else if ( event.has_room_list() )
            {
                kinds.push_back( "room_list" );
            }
            else if ( event.has_error() )
            {
                kinds.push_back( "error" );
            }
            else
            {
                kinds.push_back( "other" );
            }
        }
        return kinds;
    }

    /**
     * @brief Whether the pushed-event kind sequence ends with the given arm
     *        tail. Membership's own sink also posts events DURING a mutator
     *        call (before the arm's pushes), so the CR-02 order assertions
     *        pin the adapter arm's publish order as the trailing kinds.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @param[in] tail   The expected trailing kind names.
     * @return true when the kind sequence ends with tail.
     */
    bool EndsWithKinds( const std::vector<std::string> &events,
                        const std::vector<std::string> &tail )
    {
        const std::vector<std::string> kinds = EventKinds( events );
        if ( kinds.size() < tail.size() )
        {
            return false;
        }
        return std::equal( tail.begin(), tail.end(), kinds.end() - tail.size() );
    }

    /**
     * @brief Count of a given kind among the pushed events.
     *
     * @param[in] events Pushed payload bytes (one serialized GcsEvent each).
     * @param[in] kind   The kind name to count.
     * @return The number of matching events.
     */
    std::size_t CountKind( const std::vector<std::string> &events, const std::string &kind )
    {
        const std::vector<std::string> kinds = EventKinds( events );
        return static_cast<std::size_t>( std::count( kinds.begin(), kinds.end(), kind ) );
    }

    /**
     * @brief Find a member record by address in a roster.
     *
     * @param[in] list    The roster to scan.
     * @param[in] address The wallet address to find.
     * @return The record, or nullptr when absent.
     */
    const gcs::chat::MemberRecord *FindMember( const gcs::chat::MemberList &list,
                                               const std::string &address )
    {
        for ( const gcs::chat::MemberRecord &member : list.member() )
        {
            if ( member.address() == address )
            {
                return &member;
            }
        }
        return nullptr;
    }

    /// Arbitrary persisted timestamp for wire-seeded member records.
    constexpr int64_t kSeedMemberAtMs = 4242;

    /**
     * @brief Real-signer D-06 seam (the multinode MakeSeam shape): the
     *        wrap/unwrap/authenticator quartet comes from the crypto owner;
     *        sign/verifyIssuer come from the injected GeniusSigner.
     *
     * @param[in] signer The fixture-owned signer (must outlive the seam).
     * @return The wired seam.
     */
    gcs::Membership::KeyWrapSeam MakeRealSignerSeam( sgns::GeniusSigner &signer )
    {
        gcs::Membership::KeyWrapSeam seam;
        seam.wrap       = &gcs::crypto::WrapRoomKey;
        seam.unwrap     = &gcs::crypto::UnwrapRoomKey;
        seam.mintAuth   = &gcs::crypto::MintInviteAuthenticator;
        seam.verifyAuth = &gcs::crypto::VerifyInviteAuthenticator;
        seam.enabled    = true;
        seam.sign       = [ &signer ]( const std::string &payload,
                                       const std::string &issuer ) -> gcs::outcome::result<std::string>
        {
            if ( issuer != signer.GetAddress() )
            {
                return gcs::outcome::failure( sgns::gcs::Error::GcsDbError );
            }
            const std::vector<uint8_t> data( payload.begin(), payload.end() );
            const std::vector<uint8_t> raw = signer.Sign( data );
            if ( raw.empty() )
            {
                return gcs::outcome::failure( sgns::gcs::Error::GcsDbError );
            }
            return gcs::outcome::success( std::string( raw.begin(), raw.end() ) );
        };
        seam.verifyIssuer = []( const std::string &issuer,
                                const std::string &payload,
                                const std::string &signature ) -> gcs::outcome::result<bool>
        {
            std::string bareAddress = issuer;
            if ( bareAddress.rfind( "0x", 0 ) == 0 )
            {
                bareAddress.erase( 0, 2 );
            }
            if ( signature.size() != gcs::Membership::kSignatureBytes )
            {
                return gcs::outcome::success( false );
            }
            const std::vector<uint8_t> signatureBytes( signature.begin(), signature.end() );
            const std::vector<uint8_t> payloadBytes( payload.begin(), payload.end() );
            return gcs::outcome::success( sgns::GeniusSigner::VerifySignature(
                bareAddress, signatureBytes, payloadBytes ) );
        };
        return seam;
    }

    /**
     * @brief Wire-seed a real-signed self-GUEST member record (the SeedMember
     *        field shape with production crypto): signed by its own subject
     *        wallet, so it verifies through the real trust chain and the
     *        adapter's OnMemberArrived heal admits it to the roster.
     *
     * @param[in] session The adapter's live session.
     * @param[in] scopeId The scope to join.
     * @param[in] signer  The subject wallet's signer (must outlive the call).
     * @return true when the record was Put on the membership topic.
     */
    bool SeedRealSignedMember( gcs::CoreSession &session, const std::string &scopeId,
                               sgns::GeniusSigner &signer )
    {
        const std::string address = signer.GetAddress();
        gcs::chat::MemberRecord record;
        record.set_scope_id( scopeId );
        record.set_address( address );
        record.set_role( gcs::chat::ROLE_GUEST );
        record.set_deleted( false );
        record.set_prior_role( gcs::chat::ROLE_UNSPECIFIED );
        record.set_created_at_ms( kSeedMemberAtMs );
        record.set_updated_at_ms( kSeedMemberAtMs );
        record.set_created_by( address );
        const std::string             payload = gcs::test::BuildMemberIssuerPayload( scopeId, address, record );
        const std::vector<uint8_t>    data( payload.begin(), payload.end() );
        const std::vector<uint8_t>    raw = signer.Sign( data );
        if ( raw.empty() )
        {
            return false;
        }
        record.set_record_signature(
            gcs::crypto::HexEncode( std::string( raw.begin(), raw.end() ) ) );
        const std::unordered_set<std::string> topics{ gcs::Membership::kMembershipTopic };
        return session
            .Put( std::string( gcs::Membership::kMembersKeyPrefix ) + scopeId + "/" + address,
                  record.SerializeAsString(), topics )
            .has_value();
    }
} // namespace

namespace gcs::test
{
    /**
     * @brief Fixture owning a per-test temp directory (for GcsConfig db paths)
     *        and the session handle under test.
     */
    class GcsFFI : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            // The embedded node boots INSIDE gcs_ffi's image (gcs_init boots
            // it), so the secure-storage factory must be set on the DLL's
            // copy — hence the exported seam, not the C++ helper (IMAGE RULE,
            // gcs_storage/common/test_env.hpp). Before any gcs_init; without
            // it the OS keychain makes account creation flaky on CI runners
            // (runs 35904291986 / 35918456744: "Failed to generate Genius
            // address from private key").
            gcs_use_test_secure_storage();

            const auto *info       = ::testing::UnitTest::GetInstance()->current_test_info();
            const auto  uniqueSalt = std::chrono::steady_clock::now().time_since_epoch().count();
            m_tempPath = ( std::filesystem::temp_directory_path()
                           / ( std::string{ "gcs_ffi_" } + info->name() + "_" + std::to_string( uniqueSalt ) ) )
                             .string();
            std::filesystem::create_directories( m_tempPath );

            // Pin the embedded node's pubsub port (child_registration.cpp
            // pattern): the node reads this file at InitNetwork.
            std::ofstream networkConfig( m_tempPath + "/network_config.json" );
            networkConfig << "{ \"port_seed\": " << kPinnedPubsubPort
                          << ", \"auto_dht\": false, \"upnp_enabled\": false"
                          << ", \"pubsub_port\": \"" << kPinnedPubsubPort << "\" }";
        }

        void TearDown() override
        {
            // Destroy the C++ session before GTest global teardown — see file header.
            if ( m_handle != nullptr )
            {
                gcs_shutdown( m_handle );
                m_handle = nullptr;
            }
            std::error_code ec;
            std::filesystem::remove_all( m_tempPath, ec );
        }

        /**
         * @brief Serializes a GcsConfig (D-29 codec-tagged init bytes).
         *
         * The config pins kTestMnemonic so the embedded node always exposes a
         * deterministic active account for the issuer-signing seam (04-16).
         *
         * @param[in] dbPath RocksDB path carried by the config.
         * @param[in] codec  Wire codec bound to the store at creation.
         * @return The serialized protobuf bytes; the caller passes .data()/.size().
         */
        std::string MakeConfigBytes( const std::string &dbPath, gcs::chat::Codec codec )
        {
            gcs::chat::GcsConfig config;
            config.set_db_path( dbPath );
            config.set_codec( codec );
            config.set_mnemonic( kTestMnemonic );
            return config.SerializeAsString();
        }

        /**
         * @brief gcs_init against this fixture's temp db path (PROTOBUF config).
         *
         * @return The session handle, or nullptr when the embedded boot failed.
         */
        GcsSession *InitSession()
        {
            const std::string bytes = MakeConfigBytes( m_tempPath + "/db", gcs::chat::CODEC_PROTOBUF );
            return gcs_init( reinterpret_cast<const uint8_t *>( bytes.data() ), bytes.size() );
        }

        /**
         * @brief Installs the fake API_DL table, inits, subscribes, and drains
         *        the subscribe-time replay batch.
         *
         * The fake table must be installed BEFORE any push so PostToDart's
         * Dart_PostCObject_DL resolves into g_pushedEvents instead of no-op'ing.
         * gcs_publish/gcs_subscribe are synchronous under g_mutex and post their
         * events before returning, so the capture log is complete with no
         * thread-wait: this file performs no sleeping of any kind.
         *
         * @return The session handle, or nullptr when the embedded boot failed.
         */
        GcsSession *InitSubscribedSession()
        {
            EXPECT_TRUE( InstallFakeApiDlTable() );
            GcsSession *handle = InitSession();
            if ( handle != nullptr )
            {
                EXPECT_EQ( gcs_subscribe( handle, kEventTopic, kFakeDartPort ), GCS_OK );
                (void)g_pushedEvents.Take(); // drop the subscribe-time replay batch
            }
            return handle;
        }

        /**
         * @brief Publishes a serialized GcsCommand to the command topic.
         *
         * @param[in] handle  Session handle from gcs_init.
         * @param[in] command The command envelope to publish.
         * @return The gcs_publish status code.
         */
        int PublishCommand( GcsSession *handle, const gcs::chat::GcsCommand &command )
        {
            const std::string payload = command.SerializeAsString();
            return gcs_publish( handle,
                                kCommandTopic,
                                reinterpret_cast<const uint8_t *>( payload.data() ),
                                payload.size() );
        }

        GcsSession *m_handle = nullptr; ///< Session handle under test (TearDown shuts it down)

        std::string m_tempPath; ///< Per-test temp directory (created in SetUp, removed in TearDown)
    };

    /**
     * @brief A parseable PROTOBUF config with no externally booted node boots
     *        the embedded GeniusSDK node inside gcs_init (the fixture's pinned
     *        mnemonic supplies the active account) and returns a live session
     *        handle. TearDown's gcs_shutdown pairs the internal boot with node
     *        teardown.
     */
    TEST_F( GcsFFI, InitWithValidConfigBootsEmbeddedNode )
    {
        const std::string bytes = MakeConfigBytes( m_tempPath + "/db", gcs::chat::CODEC_PROTOBUF );
        m_handle                = gcs_init( reinterpret_cast<const uint8_t *>( bytes.data() ), bytes.size() );
        EXPECT_NE( m_handle, nullptr );
    }

    /**
     * @brief Null config bytes and zero-length configs are invalid arguments —
     *        both must return nullptr without touching the bytes.
     */
    TEST_F( GcsFFI, InitRejectsNullConfigBytes )
    {
        EXPECT_EQ( gcs_init( nullptr, sizeof( kGarbageConfig ) ), nullptr );

        // data() on an empty string is a valid non-null pointer — isolates the
        // zero-length rejection from the null-pointer rejection above.
        const std::string emptyBytes;
        EXPECT_EQ( gcs_init( reinterpret_cast<const uint8_t *>( emptyBytes.data() ), emptyBytes.size() ), nullptr );
    }

    /**
     * @brief Garbage (unparseable) config bytes must never reach a partially
     *        parsed state — gcs_init returns nullptr.
     */
    TEST_F( GcsFFI, InitRejectsGarbageConfigBytes )
    {
        EXPECT_EQ( gcs_init( reinterpret_cast<const uint8_t *>( kGarbageConfig ), sizeof( kGarbageConfig ) - 1 ),
                   nullptr );
    }

    /**
     * @brief A parseable config with CODEC_JSON parses but violates the per-store
     *        codec binding (D-29: GCS Phase 1 is PROTOBUF only) — gcs_init returns
     *        nullptr.
     */
    TEST_F( GcsFFI, InitRejectsUnsupportedCodec )
    {
        const std::string bytes = MakeConfigBytes( m_tempPath + "/db", gcs::chat::CODEC_JSON );
        EXPECT_EQ( gcs_init( reinterpret_cast<const uint8_t *>( bytes.data() ), bytes.size() ), nullptr );
    }

    /**
     * @brief Repeated gcs_init calls with valid configs all return the SAME
     *        live handle (IN-05: the idempotent path ignores later configs) —
     *        one session, one internally booted node, no re-boot churn.
     */
    TEST_F( GcsFFI, RepeatedInitCallsReturnSameIdempotentHandle )
    {
        const std::string bytes = MakeConfigBytes( m_tempPath + "/db", gcs::chat::CODEC_PROTOBUF );
        GcsSession *first       = nullptr;
        for ( int callIndex = 0; callIndex < kRepeatedInitCallCount; ++callIndex )
        {
            GcsSession *handle = gcs_init( reinterpret_cast<const uint8_t *>( bytes.data() ), bytes.size() );
            ASSERT_NE( handle, nullptr );
            if ( callIndex == 0 )
            {
                first = handle;
            }
            else
            {
                EXPECT_EQ( handle, first );
            }
        }
        m_handle = first; // TearDown shuts the one session down
    }

    /**
     * @brief gcs_shutdown(nullptr) is a safe no-op (null-tolerant teardown).
     */
    TEST_F( GcsFFI, ShutdownNullptrIsSafeNoOp )
    {
        gcs_shutdown( nullptr );
        SUCCEED();
    }

    /**
     * @brief gcs_publish validates its arguments before anything else — with no
     *        session alive, every null/malformed combination returns
     *        GCS_ERROR_INVALID_ARGUMENT.
     */
    TEST_F( GcsFFI, PublishValidatesArgumentsWithoutNode )
    {
        const std::string bytes = MakeConfigBytes( m_tempPath + "/db", gcs::chat::CODEC_PROTOBUF );
        EXPECT_EQ( gcs_publish( nullptr, kCommandTopic, reinterpret_cast<const uint8_t *>( bytes.data() ),
                                bytes.size() ),
                   GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_EQ( gcs_publish( nullptr, nullptr, reinterpret_cast<const uint8_t *>( bytes.data() ), bytes.size() ),
                   GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_EQ( gcs_publish( nullptr, kCommandTopic, nullptr, 0 ), GCS_ERROR_INVALID_ARGUMENT );
    }

    /**
     * @brief gcs_subscribe validates its arguments — null session/topic and a
     *        zero port all return GCS_ERROR_INVALID_ARGUMENT.
     */
    TEST_F( GcsFFI, SubscribeValidatesArgumentsWithoutNode )
    {
        EXPECT_EQ( gcs_subscribe( nullptr, kEventTopic, kTestDartPort ), GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_EQ( gcs_subscribe( nullptr, nullptr, kTestDartPort ), GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_EQ( gcs_subscribe( nullptr, kEventTopic, 0 ), GCS_ERROR_INVALID_ARGUMENT );
    }

    // === Phase 4 (04-05 Task 1): Membership wiring at the FFI plane ===
    // The Membership component and its heal callback are file-static in
    // gcs_ffi, so they are observed through their effects: a create_space
    // minting the creator's Super Admin record pushes a MemberList through
    // Membership's own sink (unreachable unless g_membership exists and the
    // /gcs/members/.* callback was registered), and that MemberList carries
    // self_address stamped from the injected local wallet (never re-stamped by
    // the FFI).

    /**
     * @brief Creating a space constructs g_membership, mints the creator's
     *        Super Admin record (D-03), and pushes a MemberList whose
     *        self_address is the injected local wallet.
     */
    TEST_F( GcsFFI, CreateSpacePushesCreatorMemberListWithSelfAddress )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        createSpace.mutable_create_space()->set_is_public( true );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );

        const std::vector<std::string> events = g_pushedEvents.Take();
        const auto                     tree   = FindLatestSpaceTree( events );
        ASSERT_TRUE( tree.has_value() );
        ASSERT_EQ( tree->space_size(), 1 );
        const std::string spaceId = tree->space( 0 ).id();

        const auto roster = FindLatestMemberList( events, spaceId );
        ASSERT_TRUE( roster.has_value() );
        ASSERT_EQ( roster->member_size(), 1 );
        EXPECT_FALSE( roster->self_address().empty() );
        EXPECT_EQ( roster->self_address(), roster->member( 0 ).address() );
        EXPECT_EQ( roster->member( 0 ).role(), gcs::chat::ROLE_SUPER_ADMIN );
    }

    /**
     * @brief Re-subscribing replays a MemberList for every member scope (D-04)
     *        — the space created below surfaces its roster on the second
     *        subscribe without any per-scope pull from Dart.
     */
    TEST_F( GcsFFI, SubscribeReplaysMemberListForEveryMemberScope )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );

        const auto createdTree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( createdTree.has_value() );
        ASSERT_EQ( createdTree->space_size(), 1 );
        const std::string spaceId = createdTree->space( 0 ).id();

        // Re-subscribe: the session-init replay pushes a MemberList per space.
        ASSERT_EQ( gcs_subscribe( m_handle, kEventTopic, kFakeDartPort ), GCS_OK );
        const auto replay = g_pushedEvents.Take();
        const auto roster = FindLatestMemberList( replay, spaceId );
        ASSERT_TRUE( roster.has_value() );
        EXPECT_EQ( roster->scope_id(), spaceId );
        ASSERT_GE( roster->member_size(), 1 );
    }

    // === Phase 4 (04-05 Task 2): membership command arms + P5 guards ===
    // Each arm re-validates the hostile command shape C++-side (V5) and
    // delegates the D-08 permission decision to the Membership write guard; a
    // rejection pushes a raw ErrorNotice and returns GCS_ERROR_INVALID_ARGUMENT.

    /**
     * @brief kInvite with an empty scope_id is rejected at the ABI boundary:
     *        INVALID_ARGUMENT plus an ErrorNotice, never a Membership call.
     */
    TEST_F( GcsFFI, InviteRejectsEmptyScopeId )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand invite;
        invite.mutable_invite()->set_scope_id( "" );
        EXPECT_EQ( PublishCommand( m_handle, invite ), GCS_ERROR_INVALID_ARGUMENT );

        EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) );
    }

    /**
     * @brief A space creator (Super Admin) mints a D-05 capability invite link:
     *        the pushed InviteLink carries the exact scoped
     *        `gcs://invite/space/<spaceId>/<inviteId>?key=<IK>` shape and the
     *        command's scope id.
     */
    TEST_F( GcsFFI, InviteMintsSpaceInviteLinkWithCapabilityShape )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto tree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( tree.has_value() );
        ASSERT_EQ( tree->space_size(), 1 );
        const std::string spaceId = tree->space( 0 ).id();

        gcs::chat::GcsCommand invite;
        invite.mutable_invite()->set_scope_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, invite ), GCS_OK );

        const auto link = FindLatestInviteLink( g_pushedEvents.Take() );
        ASSERT_TRUE( link.has_value() );
        const std::string url = link->url();
        // The scope segment comes BEFORE the opaque invite id (T-04-15-05).
        const std::string prefix = "gcs://invite/space/" + spaceId + "/";
        EXPECT_EQ( url.rfind( prefix, 0 ), 0u );
        EXPECT_NE( url.find( "?key=" ), std::string::npos );
        const std::size_t keyPos = url.find( "?key=" );
        ASSERT_NE( keyPos, std::string::npos );
        // A non-empty invite id sits between the scope segment and the query.
        EXPECT_GT( keyPos, prefix.size() );
        EXPECT_FALSE( url.substr( prefix.size(), keyPos - prefix.size() ).empty() );
        EXPECT_EQ( link->scope_id(), spaceId );
    }

    /**
     * @brief The production wiring signs at mint and verifies at redeem: the
     *        creator redeems their OWN minted link in the same session and the
     *        call succeeds, with the creator's live record still SUPER_ADMIN
     *        (04-13 preserves live state — this is a pure wiring proof that the
     *        production verifier accepted the production signature over the
     *        production payload).
     */
    TEST_F( GcsFFI, RedeemOwnInviteIsAcceptedByTheProductionIssuerCheck )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto tree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( tree.has_value() );
        ASSERT_EQ( tree->space_size(), 1 );
        const std::string spaceId = tree->space( 0 ).id();

        gcs::chat::GcsCommand invite;
        invite.mutable_invite()->set_scope_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, invite ), GCS_OK );
        const auto link = FindLatestInviteLink( g_pushedEvents.Take() );
        ASSERT_TRUE( link.has_value() );

        gcs::chat::GcsCommand redeem;
        redeem.mutable_redeem()->set_invite_url( link->url() );
        ASSERT_EQ( PublishCommand( m_handle, redeem ), GCS_OK );

        const auto events = g_pushedEvents.Take();
        EXPECT_FALSE( HasErrorNotice( events ) );
        const auto roster = FindLatestMemberList( events, spaceId );
        ASSERT_TRUE( roster.has_value() );
        ASSERT_EQ( roster->member_size(), 1 );
        EXPECT_EQ( roster->member( 0 ).role(), gcs::chat::ROLE_SUPER_ADMIN );
    }

    /**
     * @brief kRedeem re-parses the scoped URL C++-side (P8/T-04-15-05): a
     *        malformed kind/scope/invite/key shape is rejected with
     *        INVALID_ARGUMENT plus an ErrorNotice.
     */
    TEST_F( GcsFFI, RedeemRejectsMalformedUrl )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        const std::vector<std::string> malformed = {
            "not-an-invite-url",
            "gcs://invite/space?key=abc",                     // missing scope kind
            "gcs://invite/space//invite-1?key=abc",           // empty scope segment
            "gcs://invite/space/space-1/?key=abc",            // empty invite id
            "gcs://invite/space/space-1/invite-1",            // missing key query
            "gcs://invite/space/space-1/invite-1?notkey=abc", // missing key parameter
        };
        for ( const std::string &inviteUrl : malformed )
        {
            gcs::chat::GcsCommand redeem;
            redeem.mutable_redeem()->set_invite_url( inviteUrl );
            EXPECT_EQ( PublishCommand( m_handle, redeem ), GCS_ERROR_INVALID_ARGUMENT )
                << inviteUrl;
            EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) ) << inviteUrl;
        }
    }

    /**
     * @brief D-03/MEMB-03: demoting the scope creator (Super Admin) is rejected
     *        by the Membership guard — INVALID_ARGUMENT plus an ErrorNotice.
     */
    TEST_F( GcsFFI, ChangeRoleRejectsDemotingCreator )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto events = g_pushedEvents.Take();
        const auto tree   = FindLatestSpaceTree( events );
        ASSERT_TRUE( tree.has_value() );
        ASSERT_EQ( tree->space_size(), 1 );
        const std::string spaceId = tree->space( 0 ).id();
        const auto        roster  = FindLatestMemberList( events, spaceId );
        ASSERT_TRUE( roster.has_value() );
        ASSERT_EQ( roster->member_size(), 1 );
        const std::string creator = roster->member( 0 ).address();
        ASSERT_FALSE( creator.empty() );

        gcs::chat::GcsCommand changeRole;
        changeRole.mutable_change_role()->set_scope_id( spaceId );
        changeRole.mutable_change_role()->set_target( creator );
        changeRole.mutable_change_role()->set_role( gcs::chat::ROLE_MEMBER );
        EXPECT_EQ( PublishCommand( m_handle, changeRole ), GCS_ERROR_INVALID_ARGUMENT );

        EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) );
    }

    /**
     * @brief kApprove with an empty target is rejected at the ABI boundary:
     *        INVALID_ARGUMENT plus an ErrorNotice, never a Membership call.
     */
    TEST_F( GcsFFI, ApproveRejectsEmptyTarget )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand approve;
        approve.mutable_approve()->set_scope_id( "space-missing" );
        approve.mutable_approve()->set_target( "" );
        EXPECT_EQ( PublishCommand( m_handle, approve ), GCS_ERROR_INVALID_ARGUMENT );

        EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) );
    }

    // === Phase 4.1 (04.1-04 Task 1): delegation pinned at the adapter boundary ===
    // The join grammar and the joined predicate now live in
    // gcs::RoomSession (src/lib); these adapter-level cases pin that the arms
    // actually delegate — an arm that stops calling the service cannot pass
    // them. The rank/roster denials cannot be produced here (the local wallet
    // is always the scope creator / Super Admin, D-02 note below) and stay
    // pinned at the lib boundary in test_gcs_room_session.cpp.

    /**
     * @brief join_topic rejects the two grammar failures the service owns —
     *        an extra '/' segment and an overlong topic — each with
     *        INVALID_ARGUMENT plus an ErrorNotice, and never a registration.
     */
    TEST_F( GcsFFI, JoinTopicRejectsExtraSlashAndOverlongTopics )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand extraSlash;
        extraSlash.mutable_join_topic()->set_room_topic( "gcs/chat/a/b" );
        EXPECT_EQ( PublishCommand( m_handle, extraSlash ), GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) );

        // "gcs/chat/" (9 bytes) + 120 'a's = 129 bytes — one past the 128-byte
        // cap the service enforces.
        gcs::chat::GcsCommand overlong;
        overlong.mutable_join_topic()->set_room_topic( "gcs/chat/" + std::string( 120, 'a' ) );
        EXPECT_EQ( PublishCommand( m_handle, overlong ), GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) );
    }

    /**
     * @brief send_text to a well-formed but never-joined topic is rejected —
     *        the joined predicate is the service's, reached through the arm.
     */
    TEST_F( GcsFFI, SendTextRejectsUnjoinedRoom )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand sendText;
        sendText.mutable_send_text()->set_room_topic( "gcs/chat/never-joined" );
        sendText.mutable_send_text()->set_text( "hello" );
        EXPECT_EQ( PublishCommand( m_handle, sendText ), GCS_ERROR_INVALID_ARGUMENT );
        EXPECT_TRUE( HasErrorNotice( g_pushedEvents.Take() ) );
    }

    // === Phase 4 (04-05 Task 3): D-02 explicit_leave term on derived joins ===
    // joined(room) = parentSpace.autoJoinRooms && !member.explicit_leave. The
    // leave arm cannot produce the explicit_leave==true case from the FFI: the
    // local wallet is always the space creator (Super Admin), and
    // Membership::Leave rejects the Super Admin, so a single-wallet FFI test can
    // never make HasExplicitLeave() true. That branch is covered at the owning
    // module's boundary in test_gcs_membership.cpp (MembershipTest explicit-
    // leave cases). What the FFI can prove is the non-filtered branch: a room
    // derived from an autoJoinRooms parent with no explicit leave still enters
    // the derived set, so the D-02 filter never over-evicts.

    /**
     * @brief A room derived from an autoJoinRooms parent (no explicit leave)
     *        still joins: its derived topic reaches the pushed RoomList, i.e.
     *        the D-02 explicit_leave filter keeps the room.
     */
    TEST_F( GcsFFI, DerivedAutoJoinedRoomSurvivesExplicitLeaveFilter )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        createSpace.mutable_create_space()->set_is_public( true );
        createSpace.mutable_create_space()->set_auto_join_rooms( true );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto tree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( tree.has_value() );
        ASSERT_EQ( tree->space_size(), 1 );
        const std::string spaceId = tree->space( 0 ).id();

        gcs::chat::GcsCommand createRoom;
        createRoom.mutable_create_room()->set_name( "general" );
        createRoom.mutable_create_room()->set_parent_space_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, createRoom ), GCS_OK );

        const auto        events = g_pushedEvents.Take();
        const auto        roomTree = FindLatestSpaceTree( events );
        ASSERT_TRUE( roomTree.has_value() );
        ASSERT_EQ( roomTree->room_size(), 1 );
        const std::string roomId = roomTree->room( 0 ).id();
        EXPECT_EQ( roomTree->room( 0 ).parent_space_id(), spaceId );

        // The derived topic reaches the RoomList — the explicit_leave term is
        // false for a local creator with no leave, so D-02 keeps it joined.
        const std::string roomTopic = std::string( "gcs/chat/" ) + roomId;
        EXPECT_TRUE( RoomListCarriesTopic( events, roomTopic ) );
    }

    /**
     * @brief D-02a (user decision 2026-11-03): a room's creator is joined to
     *        their own room immediately after creation even when the parent
     *        space has autoJoinRooms=false — the UAT 2026-11-02 grayed-room
     *        finding. create_room recomputes derived joins and pushes RoomList
     *        before returning, so no restart is involved.
     */
    TEST_F( GcsFFI, CreatorRoomReachesRoomListWithoutAutoJoin )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        createSpace.mutable_create_space()->set_is_public( true );
        createSpace.mutable_create_space()->set_auto_join_rooms( false );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto tree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( tree.has_value() );
        ASSERT_EQ( tree->space_size(), 1 );
        const std::string spaceId = tree->space( 0 ).id();

        gcs::chat::GcsCommand createRoom;
        createRoom.mutable_create_room()->set_name( "general" );
        createRoom.mutable_create_room()->set_parent_space_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, createRoom ), GCS_OK );

        const auto events = g_pushedEvents.Take();
        const auto roomTree = FindLatestSpaceTree( events );
        ASSERT_TRUE( roomTree.has_value() );
        ASSERT_EQ( roomTree->room_size(), 1 );
        const std::string roomId = roomTree->room( 0 ).id();
        EXPECT_FALSE( roomTree->room( 0 ).creator().empty() ); // D-02a stamp

        const std::string roomTopic = std::string( "gcs/chat/" ) + roomId;
        EXPECT_TRUE( RoomListCarriesTopic( events, roomTopic ) );
    }

    /**
     * @brief D-02a: a standalone room — never derivation-joined before this
     *        decision — reaches the pushed RoomList for its creator right
     *        after creation.
     */
    TEST_F( GcsFFI, CreatorStandaloneRoomReachesRoomList )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createRoom;
        createRoom.mutable_create_room()->set_name( "lounge" );
        ASSERT_EQ( PublishCommand( m_handle, createRoom ), GCS_OK );

        const auto events = g_pushedEvents.Take();
        const auto roomTree = FindLatestSpaceTree( events );
        ASSERT_TRUE( roomTree.has_value() );
        ASSERT_EQ( roomTree->room_size(), 1 );
        const std::string roomId = roomTree->room( 0 ).id();
        EXPECT_FALSE( roomTree->room( 0 ).creator().empty() ); // D-02a stamp

        const std::string roomTopic = std::string( "gcs/chat/" ) + roomId;
        EXPECT_TRUE( RoomListCarriesTopic( events, roomTopic ) );
    }

    // === 04.1-05 Task 2: CR-02 real-adapter regressions (owner ruling
    // 2026-12-08) — recompute on leave and on deletion-taking-effect, existing
    // event order preserved, RoomList appended after as the recorded D-32
    // exception, no restart anywhere. ===

    /**
     * @brief CR-02 (immediate deletion): deleting a single-admin scope
     *        recomputes the derived-join projection BEFORE the follow-up
     *        publishes, keeps [SpaceTree, MemberList] order, appends RoomList
     *        after them, and the auto-joined room disappears — a subsequent
     *        send fails without a restart.
     */
    TEST_F( GcsFFI, ImmediateDeletionRecomputesAndAppendsRoomList )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        createSpace.mutable_create_space()->set_is_public( true );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto spaceTree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( spaceTree.has_value() );
        const std::string spaceId = spaceTree->space( 0 ).id();

        gcs::chat::GcsCommand createRoom;
        createRoom.mutable_create_room()->set_name( "warroom" );
        createRoom.mutable_create_room()->set_parent_space_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, createRoom ), GCS_OK );
        const auto creationEvents = g_pushedEvents.Take();
        const auto roomTree        = FindLatestSpaceTree( creationEvents );
        ASSERT_TRUE( roomTree.has_value() );
        ASSERT_EQ( roomTree->room_size(), 1 );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( roomTree->room( 0 ).id() );
        ASSERT_TRUE( RoomListCarriesTopic( creationEvents, roomTopic ) ); // derived join happened

        gcs::chat::GcsCommand sendText;
        sendText.mutable_send_text()->set_room_topic( roomTopic );
        sendText.mutable_send_text()->set_text( "before" );
        ASSERT_EQ( PublishCommand( m_handle, sendText ), GCS_OK ); // joined + Super Admin
        (void)g_pushedEvents.Take();

        gcs::chat::GcsCommand deleteScope;
        deleteScope.mutable_delete_scope()->set_scope_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, deleteScope ), GCS_OK );

        const auto deletionEvents = g_pushedEvents.Take();
        // Existing arm order preserved; RoomList appended after them as the
        // recorded D-32 exception.
        EXPECT_TRUE( EndsWithKinds( deletionEvents,
                                    std::vector<std::string>{ "space_tree", "member_list", "room_list" } ) );
        EXPECT_EQ( CountKind( deletionEvents, "room_list" ), std::size_t{ 1 } );
        EXPECT_FALSE( RoomListCarriesTopic( deletionEvents, roomTopic ) ); // projection recomputed

        // No restart: the stale join is gone, so the send is rejected.
        EXPECT_EQ( PublishCommand( m_handle, sendText ), GCS_ERROR_INVALID_ARGUMENT );
    }

    /**
     * @brief CR-02 (leave): a non-creator member's successful leave recomputes
     *        the projection before the follow-up MemberList and appends
     *        RoomList; the auto-joined foreign room disappears without a
     *        restart. The foreign-owned scope is seeded in a first session
     *        (cold-boot pattern) because the local wallet is the Super Admin
     *        of everything it creates and can never leave its own scopes.
     */
    TEST_F( GcsFFI, LeaveRecomputesDerivedJoinsAndAppendsRoomList )
    {
        auto                        otherSigner = std::make_unique<sgns::GeniusSigner>(
            sgns::GeniusSigner::Generate() );
        const std::string           otherAddress = otherSigner->GetAddress();
        const auto                  realSeam     = MakeRealSignerSeam( *otherSigner );

        // Session 1: seed a foreign auto-join space + room and mint an invite
        // the local wallet redeems through the real adapter.
        GcsSession *first = InitSession();
        ASSERT_NE( first, nullptr );
        auto &session1 = *reinterpret_cast<gcs::CoreSession *>( first );

        gcs::EntityStore otherStore( session1, otherAddress );
        ASSERT_TRUE( otherStore.LoadFromStore().has_value() );
        const auto space = otherStore.CreateSpace( "foreign", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();
        const auto        room    = otherStore.CreateRoom( "lounge", spaceId, false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        gcs::Membership otherMembership( session1, otherStore, otherAddress,
                                         gcs::Membership::EventSink{}, realSeam );
        ASSERT_TRUE( otherMembership.OnScopeCreated( spaceId, "", true ).has_value() );
        const auto minted = otherMembership.MintInvite( spaceId );
        ASSERT_TRUE( minted.has_value() );

        gcs::chat::GcsCommand redeem;
        redeem.mutable_redeem()->set_invite_url( minted.value() );
        ASSERT_EQ( PublishCommand( first, redeem ), GCS_OK ); // local GUEST record

        gcs_shutdown( first );
        m_handle = nullptr;

        // Session 2 (same db): the foreign space/room load from the store and
        // the local wallet derives the room (autoJoin, not the creator).
        EXPECT_TRUE( InstallFakeApiDlTable() );
        m_handle = InitSession();
        ASSERT_NE( m_handle, nullptr );
        ASSERT_EQ( gcs_subscribe( m_handle, kEventTopic, kFakeDartPort ), GCS_OK );
        const auto replay = g_pushedEvents.Take();
        ASSERT_TRUE( RoomListCarriesTopic( replay, roomTopic ) ); // derived across cold boot
        // The local wallet's address (the C-ABI leave acts on it) — from the
        // replayed roster's self_address stamp.
        const auto replayRoster = FindLatestMemberList( replay, spaceId );
        ASSERT_TRUE( replayRoster.has_value() );
        const std::string leaveSubject = replayRoster->self_address();
        EXPECT_FALSE( leaveSubject.empty() );

        gcs::chat::GcsCommand leave;
        leave.mutable_leave()->set_scope_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, leave ), GCS_OK );

        const auto leaveEvents = g_pushedEvents.Take();
        EXPECT_TRUE( EndsWithKinds( leaveEvents,
                                    std::vector<std::string>{ "member_list", "room_list" } ) );
        EXPECT_EQ( CountKind( leaveEvents, "room_list" ), std::size_t{ 1 } );
        // 04.1-05 diagnostics: Leave() returned success yet the stored record
        // read back pre-leave (run 48882564482). Discriminate: (i) field dump
        // of the read-back record, (ii) a second read AFTER another
        // subscribe/drain (eventual-write vs lost write), (iii) whether the
        // verified roster read still carries the wallet.
        {
            auto                     &liveSession = *reinterpret_cast<gcs::CoreSession *>( m_handle );
            const std::string         memberKey   = std::string( gcs::Membership::kMembersKeyPrefix )
                                                    + spaceId + "/" + leaveSubject;
            const auto dumpRecord = [&]( const char *tag ) -> gcs::chat::MemberRecord {
                const auto stored = liveSession.Get( memberKey );
                EXPECT_TRUE( stored.has_value() ); // EXPECT, not ASSERT: this lambda returns a value
                gcs::chat::MemberRecord storedRecord;
                EXPECT_TRUE( storedRecord.ParseFromString( stored.value() ) );
                RecordProperty( tag,
                                std::string( "explicit_leave=" )
                                    + ( storedRecord.explicit_leave() ? "1" : "0" )
                                    + " leave_signature_len="
                                    + std::to_string( storedRecord.leave_signature().size() )
                                    + " updated_at_ms="
                                    + std::to_string( storedRecord.updated_at_ms() )
                                    + " address_matches="
                                    + ( storedRecord.address() == leaveSubject ? "1" : "0" )
                                    + " scope_matches="
                                    + ( storedRecord.scope_id() == spaceId ? "1" : "0" ) );
                return storedRecord;
            };
            const gcs::chat::MemberRecord firstRead = dumpRecord( "leave_probe_first_read" );
            EXPECT_TRUE( firstRead.explicit_leave() ); // (i) the write landed
            // (ii) eventual vs lost: poll the key under the wait-condition
            // template (no sleeps). A late landing within the timeout means
            // Leave()'s CRDT write is applied asynchronously and the arm's
            // immediate recompute reads stale state; never landing means the
            // preserved-timestamp write is dropped outright.
            bool leaveLanded = firstRead.explicit_leave();
            ASSERT_TRUE( gcs::test::WaitForCondition(
                [ & ]()
                {
                    if ( leaveLanded )
                    {
                        return true;
                    }
                    const auto stored = liveSession.Get( memberKey );
                    if ( !stored.has_value() )
                    {
                        return false;
                    }
                    gcs::chat::MemberRecord current;
                    if ( !current.ParseFromString( stored.value() ) )
                    {
                        return false;
                    }
                    leaveLanded = current.explicit_leave();
                    return leaveLanded;
                },
                gcs::test::kWaitTimeout ) );
            RecordProperty( "leave_probe_landed",
                            leaveLanded ? "immediate_or_eventual" : "never_within_timeout" );
            EXPECT_TRUE( leaveLanded ); // (ii)
            // (iii) the verified roster read still carries the wallet (the
            // replay batch is captured, not drained).
            ASSERT_EQ( gcs_subscribe( m_handle, kEventTopic, kFakeDartPort ), GCS_OK );
            const auto replayBatch     = g_pushedEvents.Take();
            const auto postLeaveRoster = FindLatestMemberList( replayBatch, spaceId );
            ASSERT_TRUE( postLeaveRoster.has_value() );
            EXPECT_NE( FindMember( postLeaveRoster.value(), leaveSubject ),
                       nullptr ); // (iii) the record still verifies
        }
        EXPECT_FALSE( RoomListCarriesTopic( leaveEvents, roomTopic ) ); // projection recomputed

        // No restart: the send into the stale-joined room is rejected.
        gcs::chat::GcsCommand sendText;
        sendText.mutable_send_text()->set_room_topic( roomTopic );
        sendText.mutable_send_text()->set_text( "after" );
        EXPECT_EQ( PublishCommand( m_handle, sendText ), GCS_ERROR_INVALID_ARGUMENT );
    }

    /**
     * @brief CR-02 (approval-completed deletion): with a second admin the
     *        deletion goes dormant (no recompute, no RoomList yet); the
     *        member-op approval applies without touching the projection; the
     *        approving deletion completion recomputes before its follow-up
     *        publishes and appends RoomList — and the room is gone without a
     *        restart.
     */
    TEST_F( GcsFFI, ApprovalCompletedDeletionRecomputesAndAppendsRoomList )
    {
        m_handle = InitSubscribedSession();
        ASSERT_NE( m_handle, nullptr );

        gcs::chat::GcsCommand createSpace;
        createSpace.mutable_create_space()->set_name( "ops" );
        createSpace.mutable_create_space()->set_is_public( true );
        ASSERT_EQ( PublishCommand( m_handle, createSpace ), GCS_OK );
        const auto spaceTree = FindLatestSpaceTree( g_pushedEvents.Take() );
        ASSERT_TRUE( spaceTree.has_value() );
        const std::string spaceId = spaceTree->space( 0 ).id();

        gcs::chat::GcsCommand createRoom;
        createRoom.mutable_create_room()->set_name( "warroom" );
        createRoom.mutable_create_room()->set_parent_space_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, createRoom ), GCS_OK );
        const auto creationEvents = g_pushedEvents.Take();
        const auto roomTree        = FindLatestSpaceTree( creationEvents );
        ASSERT_TRUE( roomTree.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( roomTree->room( 0 ).id() );
        ASSERT_TRUE( RoomListCarriesTopic( creationEvents, roomTopic ) );

        // Wire-seed a second wallet's self-signed GUEST record. Every roster
        // read (MembersFor, AdminCount, TryReadMember) scans the CRDT store
        // synchronously, and the seed Put returns only after the store write —
        // so the record is verifiable immediately; the heal callback is only a
        // push notification and is not awaited.
        auto                      secondSigner = std::make_unique<sgns::GeniusSigner>(
            sgns::GeniusSigner::Generate() );
        const std::string         secondAddress = secondSigner->GetAddress();
        auto                     &session       = *reinterpret_cast<gcs::CoreSession *>( m_handle );
        ASSERT_TRUE( SeedRealSignedMember( session, spaceId, *secondSigner ) );
        (void)g_pushedEvents.Take(); // drain any heal push the seed triggered

        // Promote the second wallet to ADMIN. With only the creator verified
        // so far (AdminCount == 1 — a GUEST does not count), the promotion
        // applies IMMEDIATELY: dormancy at 2+ admins applies to the DELETION
        // below, not to this grant. Assert the promotion took effect through
        // the replayed roster before relying on the two-admin count.
        gcs::chat::GcsCommand changeRole;
        changeRole.mutable_change_role()->set_scope_id( spaceId );
        changeRole.mutable_change_role()->set_target( secondAddress );
        changeRole.mutable_change_role()->set_role( gcs::chat::ROLE_ADMIN );
        ASSERT_EQ( PublishCommand( m_handle, changeRole ), GCS_OK );
        (void)g_pushedEvents.Take();
        ASSERT_EQ( gcs_subscribe( m_handle, kEventTopic, kFakeDartPort ), GCS_OK );
        const auto promotedRoster
            = FindLatestMemberList( g_pushedEvents.Take(), spaceId );
        ASSERT_TRUE( promotedRoster.has_value() );
        const gcs::chat::MemberRecord *promotedMember
            = FindMember( promotedRoster.value(), secondAddress );
        ASSERT_NE( promotedMember, nullptr ); // the seeded wallet verified into the roster
        EXPECT_EQ( promotedMember->role(), gcs::chat::ROLE_ADMIN );

        // Dormant deletion (2 admins): takes no effect yet.
        gcs::chat::GcsCommand deleteScope;
        deleteScope.mutable_delete_scope()->set_scope_id( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, deleteScope ), GCS_OK );
        const auto dormantEvents = g_pushedEvents.Take();
        EXPECT_TRUE( EndsWithKinds( dormantEvents,
                                    std::vector<std::string>{ "space_tree", "member_list" } ) );
        EXPECT_EQ( CountKind( dormantEvents, "room_list" ),
                   std::size_t{ 0 } ); // no RoomList while the deletion is pending

        // The approval completes the deletion — the third path where it takes
        // effect: recompute, existing order, RoomList appended after.
        gcs::chat::GcsCommand approveDeletion;
        approveDeletion.mutable_approve()->set_scope_id( spaceId );
        approveDeletion.mutable_approve()->set_target( spaceId );
        ASSERT_EQ( PublishCommand( m_handle, approveDeletion ), GCS_OK );
        const auto completionEvents = g_pushedEvents.Take();
        EXPECT_TRUE( EndsWithKinds(
            completionEvents,
            std::vector<std::string>{ "member_list", "space_tree", "room_list" } ) );
        EXPECT_EQ( CountKind( completionEvents, "room_list" ), std::size_t{ 1 } );
        EXPECT_FALSE(
            RoomListCarriesTopic( completionEvents, roomTopic ) ); // projection recomputed

        // No restart: the send into the deleted room's stale join is rejected.
        gcs::chat::GcsCommand sendText;
        sendText.mutable_send_text()->set_room_topic( roomTopic );
        sendText.mutable_send_text()->set_text( "after" );
        EXPECT_EQ( PublishCommand( m_handle, sendText ), GCS_ERROR_INVALID_ARGUMENT );
    }

    /**
     * @brief D-37 (04.1-05 Task 3): the adapter's pushed RoomList event bytes
     *        are exactly the codec's canonical encoding — pinned on the
     *        deterministic fresh-session projection (the two smoke topics in
     *        registration order). No proto or C-ABI input changed in the codec
     *        move, so the payload bytes and the generated bindings are
     *        byte-identical by construction; this golden pins the payload half.
     */
    TEST_F( GcsFFI, PushedRoomListBytesMatchTheCodecEncoding )
    {
        EXPECT_TRUE( InstallFakeApiDlTable() );
        m_handle = InitSession();
        ASSERT_NE( m_handle, nullptr );
        ASSERT_EQ( gcs_subscribe( m_handle, kEventTopic, kFakeDartPort ), GCS_OK );

        const auto events = g_pushedEvents.Take();
        std::optional<std::string> roomListBytes;
        for ( const std::string &eventBytes : events )
        {
            gcs::chat::GcsEvent event;
            if ( event.ParseFromString( eventBytes ) && event.has_room_list() )
            {
                roomListBytes = eventBytes;
            }
        }
        ASSERT_TRUE( roomListBytes.has_value() );

        const std::vector<std::string> smokeTopics{ gcs::RoomSession::kSmokeTopicA,
                                                    gcs::RoomSession::kSmokeTopicB };
        gcs::chat::GcsEvent reference;
        *reference.mutable_room_list()      = gcs::EncodeRoomList( smokeTopics );
        EXPECT_EQ( roomListBytes.value(), reference.SerializeAsString() );
    }

} // namespace gcs::test
