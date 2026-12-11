/**
 * @file       test_gcs_room_session.cpp
 * @brief      gcs::RoomSession unit tests (CPLX-01/02/03): topic grammar and
 *             length statics, smoke registration, join registration ordering
 *             (listen then broadcast), dedup, re-join, registration failure,
 *             derived recomputation with the explicit-leave term, derived
 *             eviction, and the send/create/update permission denials.
 * @details    Uses the injected-pubsub CoreSession fixture seam of
 *             test_gcs_entities.cpp (no GeniusNode boot) with a creator-stamped
 *             EntityStore, an independent non-creator viewer over the SAME live
 *             session (to isolate the auto-join term and to observe eviction),
 *             and the shared key-wrap seam double from test_gcs_member_helpers.
 *             This suite links gcs_core WITHOUT gcs_ffi (D-33) so it can only
 *             pass by exercising the lib rules directly. Uses the GCS
 *             wait-condition template — never a raw thread sleep.
 * @date       2026-11-04
 */

#include "lib/gcs_entity_store.hpp"
#include "lib/gcs_membership.hpp"
#include "lib/gcs_room_session.hpp"
#include "lib/gcs_room_session_codec.hpp"
#include "test_gcs_member_helpers.hpp"
#include "test_graphsync_network.hpp"
#include "test_wait_condition.hpp"

#include "proto/gcs_chat.pb.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "crdt/globaldb/keypair_file_storage.hpp"

#include "ipfs_pubsub/gossip_pubsub.hpp"

#include <libp2p/log/configurator.hpp>
#include <libp2p/log/logger.hpp>

#include <soralog/impl/configurator_from_yaml.hpp>
#include <soralog/logging_system.hpp>

namespace
{
    /// GossipPubSub bind address used by every test.
    constexpr const char *kListenIp = "0.0.0.0";

    /// Injected local wallet address used as the Super Admin creator (D-03).
    constexpr const char *kTestCreatorAddress = "5GrwvaEF5zXb26Fz9rcQpDWS57CtERHpNehXCPcNoHGKutQY";

    /// A distinct non-creator wallet — the only identity that sees the
    /// auto-join term alone and that can actually be evicted (D-02a).
    constexpr const char *kMemberAddress = "5FLSigC9HGRKVhB9FiEo4Y3koPsNmBmLJbpXg2mp1hXcS59Y";

    /// Minimal soralog YAML — console sink only, error level, sufficient to
    /// satisfy libp2p::log::setLoggingSystem() before any SuperGenius logger is
    /// constructed (mirrors test_gcs_membership.cpp).
    constexpr const char *kLoggingYaml = R"(
     sinks:
       - name: console
         type: console
         color: false
     groups:
       - name: gcs_room_session_test
         sink: console
         level: error
         children:
           - name: libp2p
           - name: Gossip
    )";
} // namespace

namespace gcs::test
{
    /// Test rig: one live session + creator-stamped entity catalog.
    struct RoomSessionRig
    {
        std::shared_ptr<sgns::ipfs_pubsub::GossipPubSub> pubsub;
        TestGraphsyncContext                             graphsync;
        std::unique_ptr<gcs::CoreSession>                session;
        std::unique_ptr<gcs::EntityStore>                store;
    };

    /**
     * @brief Fake topic registrar that records every call and can fail one
     *        direction.
     *
     * The owner MUST outlive every RoomSession built from Make(): the returned
     * callables capture `this`. The `RecordingRegistrar`-before-`session`
     * declaration order in the viewer guarantees that lifetime.
     */
    struct RecordingRegistrar
    {
        std::vector<std::string> calls;                 ///< "listen:<topic>" / "broadcast:<topic>"
        bool                     failListen    = false; ///< Fail every listen call
        bool                     failBroadcast = false; ///< Fail every broadcast call

        /**
         * @brief Build an enabled registrar bound to this recorder.
         *
         * @return The injected seam (listen then broadcast, both recording).
         */
        gcs::RoomSession::TopicRegistrar Make()
        {
            gcs::RoomSession::TopicRegistrar registrar;
            registrar.enabled = true;
            registrar.listen  = [this]( const std::string &topic ) -> outcome::result<void>
            {
                calls.push_back( "listen:" + topic );
                if ( failListen )
                {
                    return outcome::failure( sgns::gcs::Error::GcsDbError );
                }
                return outcome::success();
            };
            registrar.broadcast = [this]( const std::string &topic ) -> outcome::result<void>
            {
                calls.push_back( "broadcast:" + topic );
                if ( failBroadcast )
                {
                    return outcome::failure( sgns::gcs::Error::GcsDbError );
                }
                return outcome::success();
            };
            return registrar;
        }
    };

    /**
     * @brief Fixture owning a per-test temp dir, the injected pubsub + graphsync
     *        seam, and the creator-stamped EntityStore (mirrors
     *        test_gcs_membership.cpp's fixture).
     */
    class GcsRoomSessionTest : public ::testing::Test
    {
    protected:
        /**
         * @brief Owning bundle for an independent non-creator identity.
         *
         * Declaration order is load-bearing: `registrar` is declared BEFORE
         * `session`, so it is destroyed AFTER the service that captures it.
         * Every pointer is owning because RoomSession is neither copyable nor
         * movable and cannot be returned by value.
         */
        struct Viewer
        {
            RecordingRegistrar                                              registrar;
            std::unique_ptr<gcs::EntityStore>                               store;
            std::unique_ptr<gcs::Membership>                                membership;
            std::unique_ptr<gcs::RoomSession>                               session;
            std::shared_ptr<std::vector<gcs::RoomSession::RegisteredRooms>> sinkEvents;
        };

        static void SetUpTestSuite()
        {
            auto       loggerConfigurator = std::make_shared<libp2p::log::Configurator>();
            auto       configFromYaml = std::make_shared<soralog::ConfiguratorFromYAML>( loggerConfigurator,
                                                                                         std::string{ kLoggingYaml } );
            auto       loggingSystem  = std::make_shared<soralog::LoggingSystem>( configFromYaml );
            const auto confResult     = loggingSystem->configure();
            ASSERT_FALSE( confResult.has_error ) << "Could not configure test logging system";
            libp2p::log::setLoggingSystem( loggingSystem );
        }

        void SetUp() override
        {
            const auto *info       = ::testing::UnitTest::GetInstance()->current_test_info();
            const auto  uniqueSalt = std::chrono::steady_clock::now().time_since_epoch().count();
            m_tempPath = ( std::filesystem::temp_directory_path() /
                           ( std::string{ "gcs_room_session_" } + info->name() + "_" + std::to_string( uniqueSalt ) ) )
                             .string();
            std::filesystem::create_directories( m_tempPath );
        }

        void TearDown() override
        {
            if ( m_rig.session )
            {
                m_rig.session->Shutdown();
            }
            m_rig.store.reset();
            m_rig.session.reset();
            if ( m_rig.pubsub )
            {
                m_rig.pubsub->Stop();
                m_rig.pubsub.reset();
            }
            std::error_code ec;
            std::filesystem::remove_all( m_tempPath, ec );
        }

        /**
         * @brief Stand up a real GossipPubSub on port 0 (mirrors
         *        test_gcs_membership.cpp).
         *
         * @param[in] keyDir Directory for the KeyPairFileStorage key store.
         * @return A started GossipPubSub, or nullptr on failure.
         */
        std::shared_ptr<sgns::ipfs_pubsub::GossipPubSub> MakeStartedPubSub( const std::string &keyDir )
        {
            sgns::crdt::KeyPairFileStorage keyStore( keyDir );
            auto                           keyPairResult = keyStore.GetKeyPair();
            EXPECT_FALSE( keyPairResult.has_error() );
            if ( keyPairResult.has_error() )
            {
                return nullptr;
            }
            auto pubsub      = std::make_shared<sgns::ipfs_pubsub::GossipPubSub>( keyPairResult.value() );
            auto startFuture = pubsub->Start( 0, {}, kListenIp, {} ); // port 0 = ephemeral
            auto startError  = startFuture.get();
            EXPECT_FALSE( startError ) << "Could not start GossipPubSub: " << startError.message();
            if ( startError )
            {
                return nullptr;
            }
            return pubsub;
        }

        /**
         * @brief Start the rig's session + creator-stamped entity store.
         *
         * @param[in] creator Wallet address stamped as the creator (D-03).
         */
        void StartRig( const std::string &creator )
        {
            m_rig.pubsub = MakeStartedPubSub( m_tempPath + "/key" );
            ASSERT_NE( m_rig.pubsub, nullptr );
            m_rig.graphsync = gcs::test::MakeGraphsyncContext( m_rig.pubsub );

            gcs::CoreSession::Config cfg{};
            cfg.m_dbPath  = m_tempPath + "/db";
            m_rig.session = std::make_unique<gcs::CoreSession>( cfg );
            ASSERT_TRUE( m_rig.session->Initialize( m_rig.pubsub, m_rig.graphsync.network ).has_value() );

            const std::string dbPath = cfg.m_dbPath;
            ASSERT_TRUE( gcs::test::WaitForCondition( [&dbPath]() { return std::filesystem::exists( dbPath ); },
                                                      gcs::test::kWaitTimeout ) );

            m_rig.store = std::make_unique<gcs::EntityStore>( *m_rig.session, creator );
            ASSERT_TRUE( m_rig.store->LoadFromStore().has_value() );
        }

        /**
         * @brief Build a creator-stamped Membership using the shared seam double.
         *
         * @return The membership (deferred registration — no I/O).
         */
        std::unique_ptr<gcs::Membership> MakeCreatorMembership()
        {
            return std::make_unique<gcs::Membership>( *m_rig.session,
                                                      *m_rig.store,
                                                      kTestCreatorAddress,
                                                      gcs::Membership::EventSink{},
                                                      gcs::test::MakeTestKeyWrapSeam( kTestCreatorAddress ) );
        }

        /**
         * @brief Build an independent non-creator viewer over the SAME session.
         *
         * The viewer's store is stamped kMemberAddress and reloaded AFTER the
         * creator's writes, so its derived joins exercise the auto-join term
         * alone (the creator term is false for it) and its registry can
         * actually be evicted (a creator's own room stays derived regardless
         * of autoJoinRooms — gcs_entity_store.cpp D-02a).
         *
         * @return The owning bundle (unique_ptr keeps every captured address
         *         stable across the return).
         */
        std::unique_ptr<Viewer> BuildViewer()
        {
            auto viewer = std::make_unique<Viewer>();

            viewer->store = std::make_unique<gcs::EntityStore>( *m_rig.session, kMemberAddress );
            EXPECT_TRUE( viewer->store->LoadFromStore().has_value() );

            auto captured      = std::make_shared<std::vector<gcs::RoomSession::RegisteredRooms>>();
            viewer->membership = std::make_unique<gcs::Membership>( *m_rig.session,
                                                                    *viewer->store,
                                                                    kMemberAddress,
                                                                    gcs::Membership::EventSink{},
                                                                    gcs::test::MakeTestKeyWrapSeam( kMemberAddress ) );

            std::vector<gcs::RoomSession::RegisteredRooms> *const sinkTarget = captured.get();
            viewer->session                                                  = std::make_unique<gcs::RoomSession>(
                *m_rig.session,
                *viewer->store,
                *viewer->membership,
                std::vector<std::string>{},
                [sinkTarget]( const gcs::RoomSession::RegisteredRooms &rooms ) { sinkTarget->push_back( rooms ); },
                viewer->registrar.Make() );
            viewer->sinkEvents = captured;
            return viewer;
        }

        /// @brief A sink that captures every pushed room list (test-thread only).
        static gcs::RoomSession::Sink CapturingSink( std::vector<gcs::RoomSession::RegisteredRooms> *out )
        {
            return [out]( const gcs::RoomSession::RegisteredRooms &rooms ) { out->push_back( rooms ); };
        }

        RoomSessionRig m_rig;
        std::string    m_tempPath;
    };

    /**
     * @brief Test 1: the topic grammar statics pin the namespace, the
     *        single-segment shape, the 128-byte cap, and the topic <-> id
     *        round-trip.
     */
    TEST_F( GcsRoomSessionTest, GrammarStaticsPinNamespaceAndShape )
    {
        EXPECT_TRUE( gcs::RoomSession::IsValidTopicShape( "gcs/chat/a" ) );
        EXPECT_FALSE( gcs::RoomSession::IsValidTopicShape( "gcs/chat/" ) );
        EXPECT_FALSE( gcs::RoomSession::IsValidTopicShape( "gcs/chat/a/b" ) );
        EXPECT_FALSE( gcs::RoomSession::IsValidTopicShape( "other/a" ) );
        EXPECT_FALSE( gcs::RoomSession::IsValidTopicShape( "gcs/chatx/a" ) );

        EXPECT_FALSE( gcs::RoomSession::IsTopicTooLong( std::string( gcs::RoomSession::kMaxTopicLength, 'x' ) ) );
        EXPECT_TRUE( gcs::RoomSession::IsTopicTooLong( std::string( gcs::RoomSession::kMaxTopicLength + 1, 'x' ) ) );

        const std::string topic = "gcs/chat/room-x";
        EXPECT_EQ( gcs::RoomSession::TopicForRoomId( gcs::RoomSession::RoomIdFromTopic( topic ) ), topic );
        EXPECT_EQ( gcs::RoomSession::kMaxTopicLength, std::size_t{ 128 } );
    }

    /**
     * @brief Test 2: smoke registration joins both topics in order against the
     *        live session (listen then broadcast, D-07/D-26).
     */
    TEST_F( GcsRoomSessionTest, RegisterSmokeTopicsJoinsListenThenBroadcast )
    {
        StartRig( kTestCreatorAddress );

        const gcs::RoomSession::SmokeJoinResult result = gcs::RoomSession::RegisterSmokeTopics( *m_rig.session );
        const std::vector<std::string> expected{ gcs::RoomSession::kSmokeTopicA, gcs::RoomSession::kSmokeTopicB };
        EXPECT_EQ( result.joined, expected );
        EXPECT_TRUE( result.failed.empty() );
    }

    /**
     * @brief Test 3: JoinTopic registers listen then broadcast, records the
     *        topic, and pushes one room list containing it.
     */
    TEST_F( GcsRoomSessionTest, JoinTopicRegistersListensThenBroadcastAndPushesRoomList )
    {
        StartRig( kTestCreatorAddress );
        auto membership = MakeCreatorMembership();

        RecordingRegistrar                             recorder;
        std::vector<gcs::RoomSession::RegisteredRooms> events;
        gcs::RoomSession session( *m_rig.session,
                                  *m_rig.store,
                                  *membership,
                                  std::vector<std::string>{ gcs::RoomSession::kSmokeTopicA },
                                  CapturingSink( &events ),
                                  recorder.Make() );

        const std::string roomTopic = "gcs/chat/room-x";
        EXPECT_EQ( session.JoinTopic( roomTopic ), gcs::RoomSession::JoinOutcome::kJoined );

        const std::vector<std::string> expectedCalls{ "listen:" + roomTopic, "broadcast:" + roomTopic };
        EXPECT_EQ( recorder.calls, expectedCalls );

        const std::vector<std::string> joined = session.JoinedTopics();
        EXPECT_EQ( joined.size(), 2U );
        EXPECT_NE( std::find( joined.begin(), joined.end(), roomTopic ), joined.end() );
        EXPECT_NE( std::find( joined.begin(), joined.end(), std::string{ gcs::RoomSession::kSmokeTopicA } ),
                   joined.end() );

        ASSERT_EQ( events.size(), 1U );
        EXPECT_NE( std::find( events.front().topics.begin(), events.front().topics.end(), roomTopic ),
                   events.front().topics.end() );
        EXPECT_TRUE( session.IsJoined( roomTopic ) );
    }

    /**
     * @brief Test 4: a re-join re-registers both directions but keeps one
     *        registry entry, reports kAlreadyJoined, and re-pushes the list.
     */
    TEST_F( GcsRoomSessionTest, RejoinReregistersButKeepsOneRoomAndRepushes )
    {
        StartRig( kTestCreatorAddress );
        auto membership = MakeCreatorMembership();

        RecordingRegistrar                             recorder;
        std::vector<gcs::RoomSession::RegisteredRooms> events;
        gcs::RoomSession session( *m_rig.session,
                                  *m_rig.store,
                                  *membership,
                                  std::vector<std::string>{ gcs::RoomSession::kSmokeTopicA },
                                  CapturingSink( &events ),
                                  recorder.Make() );

        const std::string roomTopic = "gcs/chat/room-x";
        EXPECT_EQ( session.JoinTopic( roomTopic ), gcs::RoomSession::JoinOutcome::kJoined );
        const std::size_t joinedAfterFirst = session.JoinedTopics().size();

        EXPECT_EQ( session.JoinTopic( roomTopic ), gcs::RoomSession::JoinOutcome::kAlreadyJoined );
        EXPECT_EQ( recorder.calls.size(), 4U );
        EXPECT_EQ( session.JoinedTopics().size(), joinedAfterFirst );
        EXPECT_EQ( events.size(), 2U );
    }

    /**
     * @brief Test 5: a failed broadcast or listen leaves no registry trace; a
     *        failed listen short-circuits and never issues the broadcast.
     */
    TEST_F( GcsRoomSessionTest, JoinRegistrationFailureLeavesNoTrace )
    {
        StartRig( kTestCreatorAddress );
        auto membership = MakeCreatorMembership();

        const std::vector<std::string> initialTopics{ gcs::RoomSession::kSmokeTopicA };
        const std::string              roomTopic = "gcs/chat/room-x";

        {
            RecordingRegistrar recorder;
            recorder.failBroadcast = true;
            std::vector<gcs::RoomSession::RegisteredRooms> events;
            gcs::RoomSession                               session( *m_rig.session,
                                                                    *m_rig.store,
                                                                    *membership,
                                                                    initialTopics,
                                                                    CapturingSink( &events ),
                                                                    recorder.Make() );

            EXPECT_EQ( session.JoinTopic( roomTopic ), gcs::RoomSession::JoinOutcome::kRegistrationFailed );
            EXPECT_EQ( session.JoinedTopics(), initialTopics );
            EXPECT_TRUE( events.empty() );
            EXPECT_FALSE( session.IsJoined( roomTopic ) );
        }

        {
            RecordingRegistrar recorder;
            recorder.failListen = true;
            std::vector<gcs::RoomSession::RegisteredRooms> events;
            gcs::RoomSession                               session( *m_rig.session,
                                                                    *m_rig.store,
                                                                    *membership,
                                                                    initialTopics,
                                                                    CapturingSink( &events ),
                                                                    recorder.Make() );

            EXPECT_EQ( session.JoinTopic( roomTopic ), gcs::RoomSession::JoinOutcome::kRegistrationFailed );
            EXPECT_EQ( session.JoinedTopics(), initialTopics );
            EXPECT_TRUE( events.empty() );
            EXPECT_FALSE( session.IsJoined( roomTopic ) );
            // A failed listen must short-circuit before the broadcast call.
            const std::vector<std::string> expectedCalls{ "listen:" + roomTopic };
            EXPECT_EQ( recorder.calls, expectedCalls );
        }
    }

    /**
     * @brief Test 6: a parent space's autoJoinRooms derives its nested room for
     *        a NON-creator identity, pushes no sink event, and is idempotent.
     */
    TEST_F( GcsRoomSessionTest, AutoJoinParentDerivesItsRooms )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        auto room = m_rig.store->CreateRoom( "r", space.value().id(), false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        auto viewer = BuildViewer();
        ASSERT_NE( viewer, nullptr );

        const gcs::RoomSession::DerivedJoinResult first = viewer->session->RefreshDerivedJoins();
        ASSERT_EQ( first.registered.size(), 1U );
        EXPECT_EQ( first.registered.front(), roomTopic );
        EXPECT_TRUE( first.failed.empty() );
        EXPECT_TRUE( viewer->session->IsJoined( roomTopic ) );
        // D-36: the service never pushes; the adapter owns the event sequence.
        EXPECT_TRUE( viewer->sinkEvents->empty() );

        const gcs::RoomSession::DerivedJoinResult second = viewer->session->RefreshDerivedJoins();
        EXPECT_TRUE( second.registered.empty() );
    }

    /**
     * @brief Test 7: the D-02a creator term derives a standalone room for its
     *        creator (the only join arm a standalone room has).
     */
    TEST_F( GcsRoomSessionTest, CreatorTermDerivesOwnStandaloneRoom )
    {
        StartRig( kTestCreatorAddress );

        auto room = m_rig.store->CreateRoom( "mine", "", false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        auto             membership = MakeCreatorMembership();
        gcs::RoomSession session( *m_rig.session, *m_rig.store, *membership );

        const gcs::RoomSession::DerivedJoinResult result = session.RefreshDerivedJoins();
        ASSERT_EQ( result.registered.size(), 1U );
        EXPECT_EQ( result.registered.front(), roomTopic );
        EXPECT_TRUE( result.failed.empty() );
    }

    /**
     * @brief Test 8: an explicit leave suppresses the auto-joined room for the
     *        member while the creator (positive control) still derives it.
     */
    TEST_F( GcsRoomSessionTest, ExplicitLeaveSuppressesAutoJoinedRooms )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();
        auto              room    = m_rig.store->CreateRoom( "r", spaceId, false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        auto creator = MakeCreatorMembership();
        ASSERT_TRUE( creator->OnScopeCreated( spaceId, "", true ).has_value() );
        auto minted = creator->MintInvite( spaceId );
        ASSERT_TRUE( minted.has_value() );

        auto viewer = BuildViewer();
        ASSERT_NE( viewer, nullptr );
        ASSERT_TRUE( viewer->membership->RedeemInvite( minted.value() ).has_value() );
        ASSERT_TRUE( viewer->membership->Leave( spaceId ).has_value() );
        ASSERT_TRUE( viewer->membership->HasExplicitLeave( spaceId ) );

        const gcs::RoomSession::DerivedJoinResult memberResult = viewer->session->RefreshDerivedJoins();
        EXPECT_TRUE( memberResult.registered.empty() );
        EXPECT_FALSE( viewer->session->IsJoined( roomTopic ) );

        gcs::RoomSession                          creatorSession( *m_rig.session, *m_rig.store, *creator );
        const gcs::RoomSession::DerivedJoinResult creatorResult = creatorSession.RefreshDerivedJoins();
        ASSERT_EQ( creatorResult.registered.size(), 1U );
        EXPECT_EQ( creatorResult.registered.front(), roomTopic );
    }

    /**
     * @brief Test 9: eviction drops a topic that is no longer derived, but an
     *        explicit join survives every later derivation change.
     */
    TEST_F( GcsRoomSessionTest, EvictionDropsNonDerivedRoomButKeepsExplicitJoin )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();
        auto              room    = m_rig.store->CreateRoom( "r", spaceId, false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        auto viewer = BuildViewer();
        ASSERT_NE( viewer, nullptr );

        const gcs::RoomSession::DerivedJoinResult first = viewer->session->RefreshDerivedJoins();
        ASSERT_EQ( first.registered.size(), 1U );
        EXPECT_EQ( first.registered.front(), roomTopic );
        EXPECT_TRUE( viewer->session->IsJoined( roomTopic ) );

        // Turn the parent's auto-join off; the derived topic is evicted.
        chat::SpaceRecord desired;
        for ( const chat::SpaceRecord &record : m_rig.store->Spaces() )
        {
            if ( record.id() == spaceId )
            {
                desired = record;
                break;
            }
        }
        ASSERT_EQ( desired.id(), spaceId );
        desired.set_auto_join_rooms( false );
        ASSERT_TRUE( m_rig.store->UpdateSpace( desired ).has_value() );
        ASSERT_TRUE( viewer->store->LoadFromStore().has_value() );

        const gcs::RoomSession::DerivedJoinResult evicted = viewer->session->RefreshDerivedJoins();
        EXPECT_TRUE( evicted.registered.empty() );
        EXPECT_FALSE( viewer->session->IsJoined( roomTopic ) );

        // An explicit join outranks derivation from now on.
        EXPECT_EQ( viewer->session->JoinTopic( roomTopic ), gcs::RoomSession::JoinOutcome::kJoined );

        desired.set_auto_join_rooms( true );
        ASSERT_TRUE( m_rig.store->UpdateSpace( desired ).has_value() );
        ASSERT_TRUE( viewer->store->LoadFromStore().has_value() );
        const gcs::RoomSession::DerivedJoinResult rederived = viewer->session->RefreshDerivedJoins();
        ASSERT_EQ( rederived.registered.size(), 1U );
        EXPECT_EQ( rederived.registered.front(), roomTopic );
        EXPECT_TRUE( viewer->session->IsJoined( roomTopic ) );

        desired.set_auto_join_rooms( false );
        ASSERT_TRUE( m_rig.store->UpdateSpace( desired ).has_value() );
        ASSERT_TRUE( viewer->store->LoadFromStore().has_value() );
        const gcs::RoomSession::DerivedJoinResult held = viewer->session->RefreshDerivedJoins();
        EXPECT_TRUE( held.registered.empty() );
        EXPECT_TRUE( viewer->session->IsJoined( roomTopic ) );
    }

    /**
     * @brief Test 10: a scope with no roster stays ungated (legacy path) for
     *        send, nested creation, and space update.
     */
    TEST_F( GcsRoomSessionTest, PremembershipScopeIsUngated )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();
        auto              room    = m_rig.store->CreateRoom( "r", spaceId, false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        auto             membership = MakeCreatorMembership();
        gcs::RoomSession session( *m_rig.session, *m_rig.store, *membership );

        EXPECT_FALSE( session.SendTextDenial( roomTopic ).has_value() );
        EXPECT_FALSE( session.CreateRoomDenial( spaceId ).has_value() );
        EXPECT_FALSE( session.UpdateSpaceDenial( spaceId ).has_value() );
    }

    /**
     * @brief Test 11: send requires Member+ once the effective scope has a
     *        roster; a smoke topic or an unknown room id stays ungated.
     */
    TEST_F( GcsRoomSessionTest, SendTextDenialNeedsMemberAndIgnoresUnknownTopics )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();
        auto              room    = m_rig.store->CreateRoom( "r", spaceId, false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        auto creator = MakeCreatorMembership();
        ASSERT_TRUE( creator->OnScopeCreated( spaceId, "", true ).has_value() );
        auto minted = creator->MintInvite( spaceId );
        ASSERT_TRUE( minted.has_value() );

        gcs::RoomSession creatorSession( *m_rig.session, *m_rig.store, *creator );
        EXPECT_FALSE( creatorSession.SendTextDenial( roomTopic ).has_value() );

        auto viewer = BuildViewer();
        ASSERT_NE( viewer, nullptr );
        ASSERT_TRUE( viewer->membership->RedeemInvite( minted.value() ).has_value() );

        const std::optional<std::string> denial = viewer->session->SendTextDenial( roomTopic );
        ASSERT_TRUE( denial.has_value() );
        EXPECT_EQ( denial.value(), spaceId );

        // No entity record (smoke topic) or an unknown room id: ungated.
        EXPECT_FALSE( viewer->session->SendTextDenial( gcs::RoomSession::kSmokeTopicA ).has_value() );
        EXPECT_FALSE( viewer->session->SendTextDenial( "gcs/chat/room-unknown" ).has_value() );
    }

    /**
     * @brief Test 12: nested-room creation and space update require Admin+ once
     *        the space has a roster; standalone creation is always ungated.
     */
    TEST_F( GcsRoomSessionTest, ConfigDenialsNeedAdminAndStandaloneCreationIsUngated )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();

        auto creator = MakeCreatorMembership();
        ASSERT_TRUE( creator->OnScopeCreated( spaceId, "", true ).has_value() );
        auto minted = creator->MintInvite( spaceId );
        ASSERT_TRUE( minted.has_value() );

        gcs::RoomSession creatorSession( *m_rig.session, *m_rig.store, *creator );
        EXPECT_FALSE( creatorSession.CreateRoomDenial( spaceId ).has_value() );
        EXPECT_FALSE( creatorSession.UpdateSpaceDenial( spaceId ).has_value() );

        auto viewer = BuildViewer();
        ASSERT_NE( viewer, nullptr );
        ASSERT_TRUE( viewer->membership->RedeemInvite( minted.value() ).has_value() );

        const std::optional<std::string> createDenial = viewer->session->CreateRoomDenial( spaceId );
        ASSERT_TRUE( createDenial.has_value() );
        EXPECT_EQ( createDenial.value(), spaceId );
        const std::optional<std::string> updateDenial = viewer->session->UpdateSpaceDenial( spaceId );
        ASSERT_TRUE( updateDenial.has_value() );
        EXPECT_EQ( updateDenial.value(), spaceId );

        // Standalone creation (empty parent) is always ungated.
        EXPECT_FALSE( viewer->session->CreateRoomDenial( "" ).has_value() );
    }

    /**
     * @brief Test 13 (CR-01, 04.1-05): a failed roster scan fails closed —
     *        send, nested creation, and space update are denied through the
     *        existing denial response (the effective scope id). The
     *        successful empty-roster read stays ungated, pinned by Test 10.
     */
    TEST_F( GcsRoomSessionTest, RosterScanFailureFailsClosedForAllDenials )
    {
        StartRig( kTestCreatorAddress );

        auto space = m_rig.store->CreateSpace( "s", true, true, false );
        ASSERT_TRUE( space.has_value() );
        const std::string spaceId = space.value().id();
        auto              room    = m_rig.store->CreateRoom( "r", spaceId, false );
        ASSERT_TRUE( room.has_value() );
        const std::string roomTopic = gcs::RoomSession::TopicForRoomId( room.value().id() );

        gcs::Membership::ScanFn failingScan =
            []( const std::string & )
            -> outcome::result<std::vector<std::pair<std::string, std::string>>> {
            return outcome::failure( sgns::gcs::Error::GcsDbError );
        };
        const auto membership = std::make_unique<gcs::Membership>( *m_rig.session,
                                                                   *m_rig.store,
                                                                   kTestCreatorAddress,
                                                                   gcs::Membership::EventSink{},
                                                                   gcs::test::MakeTestKeyWrapSeam( kTestCreatorAddress ),
                                                                   failingScan );
        gcs::RoomSession session( *m_rig.session, *m_rig.store, *membership );

        const std::optional<std::string> sendDenial = session.SendTextDenial( roomTopic );
        ASSERT_TRUE( sendDenial.has_value() );
        EXPECT_EQ( sendDenial.value(), spaceId );
        const std::optional<std::string> createDenial = session.CreateRoomDenial( spaceId );
        ASSERT_TRUE( createDenial.has_value() );
        EXPECT_EQ( createDenial.value(), spaceId );
        const std::optional<std::string> updateDenial = session.UpdateSpaceDenial( spaceId );
        ASSERT_TRUE( updateDenial.has_value() );
        EXPECT_EQ( updateDenial.value(), spaceId );
    }

    /**
     * @brief Test 14 (D-37, 04.1-05 Task 3): the RoomSession codec is the ONE
     *        protobuf translation for the domain — byte-identical to the
     *        proto-canonical construction, order-preserving, and empty-safe.
     *        The codec header forward-declares the proto type, so this domain
     *        suite still compiles with no generated header through it.
     */
    TEST_F( GcsRoomSessionTest, CodecEncodesRoomListByteIdentically )
    {
        const std::vector<std::string> topics{ "gcs/chat/smoke-test",
                                               "gcs/chat/smoke-test-2",
                                               "gcs/chat/room-x" };

        const gcs::chat::RoomList encoded = gcs::EncodeRoomList( topics );

        gcs::chat::RoomList reference;
        reference.add_room_topic( "gcs/chat/smoke-test" );
        reference.add_room_topic( "gcs/chat/smoke-test-2" );
        reference.add_room_topic( "gcs/chat/room-x" );

        ASSERT_EQ( encoded.room_topic_size(), 3 );
        EXPECT_EQ( encoded.SerializeAsString(), reference.SerializeAsString() );
        EXPECT_EQ( encoded.room_topic( 0 ), "gcs/chat/smoke-test" );
        EXPECT_EQ( encoded.room_topic( 2 ), "gcs/chat/room-x" );

        const gcs::chat::RoomList empty = gcs::EncodeRoomList( {} );
        EXPECT_EQ( empty.room_topic_size(), 0 );
        EXPECT_TRUE( empty.SerializeAsString().empty() );
    }
} // namespace gcs::test
