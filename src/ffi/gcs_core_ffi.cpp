/**
 * @file       gcs_core_ffi.cpp
 * @brief      gcs_ffi thunk — parses GcsCommand publishes and pushes GcsEvent bytes.
 * @details    Implements the four-function topic pub/sub C ABI declared in
 *             gcs_core.h (D-27/D-29). Dart publishes serialized gcs.chat.GcsCommand
 *             envelopes (oneof join_topic/send_text) to the command topic; this
 *             thunk parses them, dispatches through gcs::CoreSession, stamps the
 *             authoritative ChatMessageState fields (D-04 — C++ owns state), and
 *             pushes serialized gcs.chat.GcsEvent envelopes (message/room-list/
 *             readiness/raw-error-string) toward the registered Dart NativePort
 *             as Dart_CObject typed-data (uint8) posted through the vendored
 *             Dart API_DL indirection (Dart_PostCObject_DL). Thread-safe via
 *             global mutex; no exceptions escape the ABI; caller-owned payload
 *             buffers are copied inside the call and never retained.
 * @date       2026-08-26
 * @copyright  (c) 2026 GNUS.AI
 */
#include "gcs_core.h"
#include "dart_api_dl.h"
#include "proto/gcs_chat.pb.h"

#include "lib/gcs_core.hpp"
#include "lib/gcs_messaging.hpp"
#include "lib/gcs_crypto.hpp"
#include "lib/gcs_entity_store.hpp"
#include "lib/gcs_membership.hpp"
#include "lib/gcs_room_session.hpp"
#include "gcs_storage/common/logging.hpp"
#include "gcs_storage/common/test_env.hpp"

#include "GeniusSDK.hpp"
#include "account/GeniusAccount.hpp"
#include "account/GeniusSigner.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace
{
    // Dart -> C++ ingress topic (D-27: commands are topic publishes to one topic).
    constexpr const char* kCommandTopic = "gcs/command";
    // Maximum entity display-name length in Unicode code points (T-02-09 —
    // matches the Dart dialog's kMaxNameLength, which counts characters, not
    // bytes; the FFI re-validates so any client, not just the dialog, is
    // bounded). Counted via Utf8CodePointCount so non-ASCII names keep the
    // same effective cap on both sides of the boundary (WR-05).
    constexpr size_t kMaxEntityNameLength = 64;
    // Maximum message-text length in bytes at the FFI boundary (IN-08
    // hardening). A transport-size bound, not a character contract: no Dart
    // cap exists yet, so bytes bound the copied/serialized/persisted payload
    // directly — 4 KiB is generous for chat text while blocking the
    // multi-megabyte publishes the payload-narrowing guard alone permitted.
    constexpr size_t kMaxMessageTextLength = 4096;
    // Bounded in-flight drain window on the process-exit teardown path
    // (WR-01): the exit hook may not block forever on a wedged sender, so
    // the drain gives up after this timeout and proceeds best-effort.
    constexpr std::chrono::seconds kExitTeardownDrainTimeout{ 2 };
    // Retry interval between bounded try_lock attempts on the process-exit
    // teardown path (P1): short enough that a live mutex holder releasing it
    // is picked up promptly, long enough that the retry loop never spins.
    constexpr std::chrono::milliseconds kExitLockRetryInterval{ 10 };
    // Dev config accepted by GeniusSDKInit's parser — offline-safe placeholder
    // token parameters (identical to the C++ test fixtures' kDevConfig). Used
    // when gcs_init boots the embedded node itself.
    constexpr const char kDevConfig[] = R"(
     {
       "Address": "0x0000000000000000000000000000000000000001",
       "Cut": "100",
       "TokenValue": "1000",
       "TokenID": "0x0000000000000000000000000000000000000000000000000000000000000001"
     }
    )";

    std::mutex g_mutex;                            // guards g_session + g_entities + g_messaging + g_membership + g_roomSession
    std::unique_ptr<gcs::CoreSession> g_session;   // Phase 1: single global session
    std::unique_ptr<gcs::EntityStore> g_entities;  // Phase 2: entity catalog over g_session
    std::unique_ptr<gcs::Messaging> g_messaging;   // Phase 3: messaging over g_session (D-03/D-08)
    std::unique_ptr<gcs::Membership> g_membership; // Phase 4: membership over g_session + g_entities (D-01..D-08)
    // Phase 4.1: the joined-room registry and its policies (CPLX-01/02/03).
    // Borrows g_session (topic registration), g_entities (positive join
    // terms), and g_membership (leave term, rank authority) by reference —
    // destroyed FIRST in the unlocked teardown phase, before the membership
    // and the entity catalog it borrows. Guarded by g_mutex for installation
    // and eviction only; the service serializes its own registry.
    std::unique_ptr<gcs::RoomSession> g_roomSession;
    // Phase 4 (04-16): the issuer-signing key holder, built ONCE per session
    // from the embedded node's active account. NewFromMnemonic returns a
    // shared_ptr, and each seam callable captures a copy, so the global may be
    // reset at teardown without dangling the live Membership's callables.
    // nullptr means no active account: the sign/verify seam is left unset and
    // production invites fail closed. Guarded by g_mutex (assignment/reset only).
    std::shared_ptr<sgns::GeniusAccount> g_inviteAccount;
    bool g_sdkBootedHere = false;                  // gcs_init booted the embedded GeniusSDK node —
                                                   // pairs that boot with GeniusSDKShutdown in
                                                   // TeardownSessionAndNode (guarded by g_mutex)
    bool g_exitHookRegistered = false;             // std::atexit pairing hook registered once per
                                                   // process (written only under g_mutex)
    std::atomic<int64_t> g_dartPort{ 0 };          // registered Dart port (0 = unregistered)
    // One-shot guard for the per-process Dart API_DL table state check in gcs_init
    // (the table itself is initialized via the exported Dart_InitializeApiDL).
    std::atomic<bool> g_apiDlInitialized{ false };
    // In-flight count of operations running UNLOCKED against the session/
    // messaging globals (send_text's SendMessage window, live subscribes,
    // receive funnels) and the condition variable gcs_shutdown waits on for
    // the count to return to zero before teardown destroys those objects
    // (WR-02 — the raw-pointer unlocked windows are safe because teardown
    // provably drains them; the "Dart serializes commands and shutdown"
    // assumption is enforced, not assumed). Both guarded by g_mutex.
    unsigned int g_inFlight = 0;
    std::condition_variable g_idleCond;
    // Teardown intake gate (CR-02): receive callbacks (the pubsub live bridge
    // and the CRDT DagWorker bridge) check this ATOMICALLY before taking
    // g_mutex, so a shutdown flips it and no callback funnels into a session
    // mid-teardown. Re-armed (cleared) by the next gcs_init.
    std::atomic<bool> g_receivingDisabled{ false };
    // Teardown's unlocked destruction phase is in progress (CR-02): gcs_init
    // refuses to build a session while the old one is destroyed with g_mutex
    // released — the mutex no longer excludes init across the teardown joins.
    std::atomic<bool> g_tearingDown{ false };

    /**
     * \brief Counts Unicode code points in a UTF-8 string.
     *
     * A code point begins at every byte that is not a 0b10xxxxxx continuation
     * byte, so the count of non-continuation bytes equals the code-point
     * count. Mirrors the Dart dialog's character-based name cap: counting
     * raw bytes instead would shrink the effective limit for every non-ASCII
     * name (30 CJK characters are 90 UTF-8 bytes) and reject names the
     * client already accepted (WR-05).
     *
     * \param[in] text  The UTF-8 string to count.
     * \return The number of Unicode code points in text.
     */
    size_t Utf8CodePointCount( const std::string &text )
    {
        return static_cast<size_t>( std::count_if( text.begin(), text.end(),
            []( unsigned char byte ) { return ( byte & 0xC0 ) != 0x80; } ) );
    }

    /**
     * \brief Derives the session base path everything GCS writes calls home.
     *
     * The node, the wallet, and the GCS log file all live beside the store:
     * for a db_path of "<base>/db" that is "<base>" (mirroring the C++ test
     * fixtures' temp-root + "/db" layout). A bare filename has no parent —
     * use the CWD. An empty db_path (store default) still needs a home for
     * the node and logs — the system temp dir keeps it out of the CWD.
     *
     * Per-instance contract: the base path IS the node's identity scope —
     * the wallet persists under it (own peer id and sender address per
     * base), and InitNetwork derives the libp2p port from the wallet
     * address (GenerateRandomPort(port_seed, address)). Host apps running
     * multiple instances must therefore give each one its own base path
     * (the Flutter app: data/KEY/db, so data/KEY is the base).
     *
     * \param[in] config The parsed GcsConfig carrying db_path.
     * \return The base directory for node data, wallet, and logs.
     */
    std::filesystem::path SessionBasePath( const gcs::chat::GcsConfig& config )
    {
        if ( config.db_path().empty() )
        {
            std::error_code tempEc;
            return std::filesystem::temp_directory_path( tempEc ) / "gcs";
        }
        std::filesystem::path basePath = std::filesystem::path( config.db_path() ).parent_path();
        if ( basePath.empty() )
        {
            basePath = ".";
        }
        return basePath;
    }

    /**
     * \brief Bounded best-effort acquisition of g_mutex for the exit hook (P1).
     *
     * A single try_lock fails whenever any callback or FFI call holds g_mutex
     * at the instant the hook fires, but at atexit those holders are live
     * threads that release it in bounded time — so retry try_lock until the
     * same budget the in-flight drain uses elapses. Sleeping between attempts
     * (never blocking on the mutex itself) keeps the hook safe against a
     * thread that died holding g_mutex: the loop gives up at the deadline
     * instead of wedging exit forever.
     *
     * \param[in,out] exitLock  The deferred unique_lock to acquire.
     * \return true when the lock is held on return; false when the budget
     *         elapsed — the caller must then NOT touch the guarded globals.
     */
    bool TryAcquireExitLockBounded( std::unique_lock<std::mutex> *exitLock )
    {
        const auto deadline = std::chrono::steady_clock::now() + kExitTeardownDrainTimeout;
        while ( !exitLock->try_lock() )
        {
            if ( std::chrono::steady_clock::now() >= deadline )
            {
                return false;
            }
            std::this_thread::sleep_for( kExitLockRetryInterval );
        }
        return true;
    }

    /**
     * \brief Tears the global session and the embedded node down.
     *
     * Single teardown body shared by gcs_shutdown (passing its held
     * unique_lock) and the exit-time pairing hook (passing nullptr — see
     * EnsureSdkBooted). Port first so nothing posts into a dying Dart VM,
     * then the session, then the node — but only the node this library
     * booted: an externally booted node (host harness) outlives the session
     * and is not ours to tear down. Safe to call repeatedly: every arm
     * checks its own guard.
     *
     * When lock is non-null it must be HELD on entry: the guarded globals
     * are evicted under it, then it is RELEASED across the blocking
     * teardown calls and re-acquired before returning (CR-02). Every join
     * below can wait on a thread whose callback funnels through g_mutex —
     * GeniusSDKShutdown's node/pubsub threads (the EventSink takes
     * g_mutex), Messaging's archive worker (its Puts can trigger DagWorker
     * bridges that take g_mutex), and ShutdownNow's WaitForWorkersToExit
     * (the CRDT new-element bridge takes g_mutex). Holding g_mutex across
     * those joins is the CR-02 shutdown deadlock; releasing it lets the
     * gated callbacks acquire the mutex, observe the evicted (null)
     * globals, and unwind.
     *
     * The process-exit caller passes nullptr and holds no lock. WR-01: it
     * still gates receive intake first (atomically, before touching
     * anything), then acquires g_mutex with a BOUNDED try_lock retry loop
     * (a single shot failed whenever a live callback held g_mutex at that
     * instant; a blocking lock would wedge exit on a dead holder) so the
     * eviction below is serialized against receive callbacks and a
     * concurrent gcs_shutdown, and the in-flight count is drained under it
     * with a BOUNDED wait (exit must not hang on a wedged sender). When the
     * budget elapses without acquiring the mutex the hook ABANDONS teardown
     * (P1): proceeding to evict the guarded globals without the lock raced
     * every live thread's guarded reads, so the objects are left for process
     * reclamation instead.
     *
     * \param[in] lock  gcs_shutdown's held unique_lock, or nullptr on the
     *                  process-exit path.
     */
    void TeardownSessionAndNode( std::unique_lock<std::mutex> *lock )
    {
        // WR-01: gate receive intake on EVERY path into this body — the exit
        // hook previously skipped this, so pubsub/DagWorker bridge callbacks
        // kept funnelling into g_messaging while the hook destroyed it.
        g_receivingDisabled.store( true );
        g_tearingDown.store( true );
        // Quiesce the node BEFORE tearing down the session. GcsGlobalDb
        // borrows the node's pubsub and shared graphsync Network (D-17), so
        // the session's ShutdownNow() destructor chain unsubscribes from the
        // node's pubsub and closes node-owned peer streams. Running that
        // chain while the node's threads are still live (pubsub reactor,
        // io threads, consensus timer) races destruction against concurrent
        // callbacks — a destroyed mutex gets locked and the noexcept
        // ~GraphsyncImpl terminates the process (EINVAL system_error —
        // SIGABRT on macOS app quit, crash report 2026-09-19 19:11).
        // GeniusSDKShutdown() runs ~GeniusNode's coordinated stop first; the
        // borrowed objects stay alive for the session teardown because the
        // shared Network owns shared_ptrs to the host and scheduler.

        // WR-01: the process-exit caller holds no lock. Acquire g_mutex with
        // a BOUNDED try_lock retry (never a blocking lock — a thread may
        // have died holding it, and the hook must not wedge at exit) so the
        // eviction below is serialized against receive callbacks and a
        // concurrent gcs_shutdown, then drain the in-flight count under it
        // with a bounded wait. Never attempted when the caller already holds
        // the lock (double-locking a std::mutex on the normal path would be
        // undefined). P1: when the budget elapses the hook ABANDONS teardown
        // — moving the guarded globals without the lock raced every live
        // thread's guarded reads (use-after-free at exit), which is strictly
        // worse than leaving the objects for process reclamation. The SDK
        // pairing flag is consumed only AFTER acquisition so an abandoned
        // hook leaves the boot/shutdown pairing intact for whoever runs next.
        std::unique_lock<std::mutex> exitLock( g_mutex, std::defer_lock );
        if ( lock == nullptr )
        {
            if ( !TryAcquireExitLockBounded( &exitLock ) )
            {
                spdlog::error( "gcs_ffi: exit-path teardown could not acquire the session "
                               "mutex within the bounded budget — abandoning teardown" );
                return;
            }
            g_idleCond.wait_for( exitLock, kExitTeardownDrainTimeout,
                                 [] { return g_inFlight == 0; } );
        }
        const bool sdkBootedHere = g_sdkBootedHere;
        g_sdkBootedHere = false;

        // Evict the guarded globals while the lock is held, then destroy the
        // evicted objects with the lock RELEASED. The eviction is what makes
        // the unlocked phase safe: any late callback or command that
        // acquires g_mutex afterwards sees null globals and no-ops instead
        // of touching half-destroyed state.
        std::unique_ptr<gcs::CoreSession> session;
        std::unique_ptr<gcs::EntityStore> entities;
        std::unique_ptr<gcs::Messaging> messaging;
        std::unique_ptr<gcs::Membership> membership;
        std::unique_ptr<gcs::RoomSession> roomSession;
        if ( g_session != nullptr )
        {
            g_dartPort = 0; // unregister the port BEFORE teardown
            session    = std::move( g_session );
            entities   = std::move( g_entities );
            messaging  = std::move( g_messaging );
            membership = std::move( g_membership );
            roomSession = std::move( g_roomSession );
            // After the eviction, before the session is shut down: the
            // Membership's seam callables each hold a shared_ptr copy, so the
            // account stays alive until membership.reset() below and no live
            // callable can observe a freed account (T-04-16-02).
            g_inviteAccount.reset();
        }
        if ( lock != nullptr )
        {
            lock->unlock();
        }
        else if ( exitLock.owns_lock() )
        {
            exitLock.unlock();
        }
        if ( sdkBootedHere )
        {
            GeniusSDKShutdown();
        }
        if ( session != nullptr )
        {
            // Destroy the messaging component FIRST (WR-01): its destructor
            // drains + joins the archive worker, and the drain's Puts must
            // land on a STILL-RUNNING store — shutting the session down
            // first makes GcsGlobalDb::Put's m_running gate drop every
            // queued write (local message loss). The receive-intake gate
            // plus the in-flight drain in gcs_shutdown guarantee nothing
            // re-enqueues or calls into Messaging past this point. The
            // entity catalog is destroyed after the drain but still before
            // the session it borrows.
            //
            // IN-06: the drain deliberately runs AFTER GeniusSDKShutdown()
            // (node destroyed, pubsub down) — verified against the SDK that
            // GlobalDB::Put does not fail wholesale on a stopped pubsub: its
            // synchronous path (DagWorker merge -> RocksDB, dagSyncer addNode,
            // heads update) is session-owned and still alive here, while the
            // pubsub carries only the decoupled outbound broadcast, whose
            // failures are logged and never propagate to the Put result.
            // Queued records therefore land locally; the skipped announcement
            // is healed by the sender's own replication.
            //
            // WR-01: Membership borrows BOTH the session and the entity
            // catalog by reference, so it must be destroyed while both are
            // still alive. It owns no worker thread (unlike Messaging, whose
            // archive drain is why it resets first), so it resets in the same
            // phase as Messaging — before session->Shutdown(). The RoomSession
            // service additionally borrows the Membership (leave term, rank
            // authority), so it resets FIRST in this phase, before the
            // membership and the catalog it reads.
            roomSession.reset();
            messaging.reset();
            membership.reset();
            session->Shutdown();
            entities.reset();
            session.reset();
        }
        if ( lock != nullptr )
        {
            lock->lock();
            g_tearingDown.store( false );
        }
    }

    /**
     * \brief Guarantees a booted GeniusSDK node for the store (D-20 ordering).
     *
     * GcsGlobalDb::Initialize requires GeniusSDKGetNode() to be non-null, and
     * nothing on the Dart side of this four-function ABI boots the SDK — so
     * gcs_init boots it here. A node that already exists (a host harness
     * booted one, e.g. the C++ test fixtures) is reused as-is and its lifetime
     * is never touched by this library. Otherwise the node boots under the
     * db_path's parent directory with the offline-safe dev config. An empty
     * mnemonic (the GcsConfig default) keeps GeniusSDKInit's wallet contract:
     * reuse the wallet persisted under the base path, creating a child wallet
     * when none exists — that child wallet connects to a parent wallet through
     * other mechanisms (Child Wallets, later phase). A non-empty mnemonic
     * boots the provided account's wallet instead. The mnemonic pointer is
     * consumed inside the call (the SDK copies it); nothing is retained.
     *
     * \param[in] config The parsed GcsConfig carrying db_path and mnemonic.
     * \return true when a node is running on return; false when the SDK could
     *         not boot (gcs_init must fail).
     */
    bool EnsureSdkBooted( const gcs::chat::GcsConfig& config )
    {
        if ( GeniusSDKGetNode() != nullptr )
        {
            return true; // externally booted — reuse it and leave its lifetime alone
        }

        const std::filesystem::path basePath = SessionBasePath( config );
        std::error_code createEc;
        std::filesystem::create_directories( basePath, createEc ); // best-effort; the SDK reports real failures

        const std::string basePathString = basePath.string();
        const char* initPath = nullptr;
        if ( config.mnemonic().empty() )
        {
            initPath = GeniusSDKInit( basePathString.c_str(), kDevConfig );
        }
        else
        {
            initPath = GeniusSDKInitWithMnemonic( basePathString.c_str(), kDevConfig, config.mnemonic().c_str() );
        }
        if ( initPath == nullptr )
        {
            spdlog::error( "gcs_ffi: embedded GeniusSDK node failed to boot under '{}'", basePathString );
            return false;
        }
        g_sdkBootedHere = true;
        spdlog::info( "gcs_ffi: booted embedded GeniusSDK node under '{}' (child wallet created when none present)",
                      basePathString );
        // Exit-time pairing for that boot. A macOS app quit never runs the
        // Dart dispose path (NSApplication terminate: goes straight through
        // exit()), so gcs_shutdown is never called and the SDK's static
        // shared_ptr<GeniusNode> destructor destroys a STILL-RUNNING node at
        // exit — ~GeniusNode throws with its worker threads alive and the
        // process dies with SIGABRT (crash report 2026-09-19). Registering
        // here (at gcs_init, later than the dylib-load-time static
        // destructor) means LIFO runs this hook FIRST, while the process
        // world is intact; the static destructor afterwards sees an empty
        // shared_ptr. One registration per process — the hook re-checks the
        // pairing flag when it actually fires.
        if ( !g_exitHookRegistered )
        {
            g_exitHookRegistered = ( std::atexit( [] { TeardownSessionAndNode( nullptr ); } ) == 0 );
            if ( !g_exitHookRegistered )
            {
                spdlog::error( "gcs_ffi: std::atexit registration failed — quitting the host app will crash at exit" );
            }
        }
        return true;
    }

    /**
     * \brief Serializes a GcsEvent envelope to codec-encoded bytes.
     *
     * \param[in] event  The event envelope to serialize.
     * \return The serialized protobuf bytes.
     */
    std::string SerializeGcsEvent( const gcs::chat::GcsEvent& event )
    {
        std::string bytes;
        if ( !event.SerializeToString( &bytes ) )
        {
            // Nearly impossible in proto3, but the failure must not be
            // silent: an empty/partial buffer would reach the Dart port and
            // fail to parse there with no diagnostic (IN-02).
            spdlog::error( "gcs_ffi: GcsEvent SerializeToString failed — posting empty bytes" );
        }
        return bytes;
    }

    /**
     * \brief Pushes a GcsEvent envelope to the registered Dart port.
     *
     * Serializes the event and posts it as a Dart_CObject typed-data (uint8)
     * message through the Dart API_DL indirection (D-26: protobuf bytes, never
     * a raw string). Callers must hold g_mutex when the event is built from
     * guarded state.
     *
     * \param[in] event  The event envelope to push.
     */
    void PostToDart( const gcs::chat::GcsEvent& event )
    {
        const std::string bytes = SerializeGcsEvent( event );
        const int64_t port = g_dartPort.load();
        if ( port == 0 || Dart_PostCObject_DL == nullptr )
        {
            return; // no registered port / API_DL table not initialized (no Dart VM attached)
        }

        // The local bytes buffer outlives the synchronous post — the Dart VM
        // copies typed-data before returning, so no dangling buffer (T-01-05-02).
        Dart_CObject message{};
        message.type = Dart_CObject_kTypedData;
        message.value.as_typed_data.type = Dart_TypedData_kUint8;
        message.value.as_typed_data.length = static_cast<intptr_t>( bytes.size() );
        message.value.as_typed_data.values = reinterpret_cast<const uint8_t*>( bytes.data() );
        // A closed/failing port returns false — safe to ignore (Pitfall 6 / T-01-05-01).
        (void)Dart_PostCObject_DL( port, &message );
    }

    /**
     * \brief Builds a RoomList event from the joined-room service.
     *
     * Callers must hold g_mutex (reads g_roomSession); the service serializes
     * its own registry snapshot, so this read never blocks a join in flight.
     *
     * \return A GcsEvent envelope carrying the RoomList.
     */
    gcs::chat::GcsEvent BuildRoomListEvent()
    {
        gcs::chat::GcsEvent event;
        gcs::chat::RoomList* roomList = event.mutable_room_list();
        for ( const std::string& topic : g_roomSession->JoinedTopics() )
        {
            roomList->add_room_topic( topic );
        }
        return event;
    }

    /**
     * \brief Builds a SpaceTree event from the entity catalog (D-02).
     *
     * Flat records — Dart builds the tree. Tombstoned entities are already
     * skipped by EntityStore::Spaces()/Rooms(). Callers must hold g_mutex
     * (reads g_entities).
     *
     * \return A GcsEvent envelope carrying the SpaceTree.
     */
    gcs::chat::GcsEvent BuildSpaceTreeEvent()
    {
        gcs::chat::GcsEvent event;
        gcs::chat::SpaceTree* tree = event.mutable_space_tree();
        for ( const gcs::chat::SpaceRecord& space : g_entities->Spaces() )
        {
            *tree->add_space() = space;
        }
        for ( const gcs::chat::RoomRecord& room : g_entities->Rooms() )
        {
            *tree->add_room() = room;
        }
        return event;
    }

    /**
     * \brief Builds a MemberList event for one scope (D-04).
     *
     * Flat, full-replacement roster — the SpaceTree push pattern. The event
     * already carries self_address because Membership::MembersFor stamps it
     * from the injected sender address; the FFI never re-stamps or overwrites
     * it here, so Dart derives the "You" marker from authority. Callers must
     * hold g_mutex (reads g_membership); MembersFor is a converged local
     * prefix scan that never pushes through the sink, so it is the sanctioned
     * under-mutex Membership read (the kSendText-window rule applies only to
     * mutators that push).
     *
     * \param[in] scopeId Space id or standalone room id.
     * \return A GcsEvent envelope carrying the scope's MemberList.
     */
    gcs::chat::GcsEvent BuildMemberListEvent( const std::string &scopeId )
    {
        gcs::chat::GcsEvent event;
        gcs::chat::MemberList* list = event.mutable_member_list();
        auto members = g_membership->MembersFor( scopeId );
        if ( members.has_value() )
        {
            *list = std::move( members.value() );
        }
        else
        {
            // An unreachable scan (no stored record yet) still emits a scoped
            // list so Dart never renders another scope's roster by accident.
            list->set_scope_id( scopeId );
        }
        return event;
    }

    /**
     * \brief Builds an InviteLink event carrying a minted invite URL (D-05).
     *
     * The scope id is the authority Dart keys the pending link by — Dart
     * never parses it out of the URL (WR-07). Membership::MintInvite returns
     * only the URL, so the FFI supplies the scope from the originating
     * command.
     *
     * \param[in] url     The `gcs://invite/...` URL returned by MintInvite.
     * \param[in] scopeId The scope id the invite was minted for.
     * \return A GcsEvent envelope carrying the InviteLink.
     */
    gcs::chat::GcsEvent BuildInviteLinkEvent( const std::string &url,
                                              const std::string &scopeId )
    {
        gcs::chat::GcsEvent event;
        event.mutable_invite_link()->set_url( url );
        event.mutable_invite_link()->set_scope_id( scopeId );
        return event;
    }

    /**
     * \brief Pushes the room's converged history as a MessageHistory batch.
     *
     * Callers must hold g_mutex (the sink serializes under it). This is the
     * sanctioned under-mutex Messaging call (IN-01): QueryHistory never
     * pushes through the sink and its GlobalDB scan is a converged local
     * read, so it cannot participate in the 03-06 ABBA cycle. The returned
     * MessageHistory is already decrypted and role-flipped by
     * Messaging::QueryHistory (D-08), so it is posted verbatim — no FFI-side
     * decrypt or re-mapping. A failed scan is logged only (no error notice).
     *
     * \param[in] roomTopic The room topic to replay.
     */
    void PushMessageHistory( const std::string &roomTopic )
    {
        auto history = g_messaging->QueryHistory( roomTopic );
        if ( !history.has_value() )
        {
            spdlog::error( "gcs_ffi: history scan failed for room '{}'", roomTopic );
            return;
        }
        gcs::chat::GcsEvent event;
        *event.mutable_message_history() = history.value();
        PostToDart( event );
    }

    /**
     * \brief Pushes an ErrorNotice carrying a raw error string (D-29).
     *
     * \param[in] message  The raw error string to push.
     */
    void PostErrorNotice( const std::string& message )
    {
        gcs::chat::GcsEvent event;
        event.mutable_error()->set_message( message );
        PostToDart( event );
    }

    /**
     * \brief Arms the raw GossipSub live subscribe for a room topic (D-03).
     *
     * Callers hold g_mutex via lock, but the subscribe itself runs with the
     * lock RELEASED (CR-01): GcsGlobalDb::Subscribe blocks on the future
     * only the GossipSub strand fulfills, and a strand already delivering
     * into the receive funnel needs g_mutex — holding g_mutex across the
     * .get() is the join-path twin of the 03-06 send-path ABBA deadlock.
     * The session pointer is safe across the unlocked window because the
     * call is counted in g_inFlight and gcs_shutdown drains that count
     * before evicting the globals (WR-02). The callback fires on the
     * GossipPubSub strand thread (not the FFI command thread), so the
     * lambda checks the teardown intake gate atomically and takes g_mutex
     * ONLY to copy the Messaging pointer, calling OnLiveMessage outside the
     * lock (ABBA fix, 03-06; T-03-14).
     *
     * \param[in] lock      The caller's held unique_lock of g_mutex.
     * \param[in] roomTopic The room topic to subscribe to.
     * \return true when the live subscription armed successfully; false after
     *         a failed subscribe, which also pushes an ErrorNotice (WR-03).
     */
    bool SubscribeLive( std::unique_lock<std::mutex> &lock, const std::string &roomTopic )
    {
        gcs::CoreSession* session = g_session.get();
        g_inFlight += 1;
        lock.unlock();
        const bool liveOk = session->Subscribe( roomTopic,
                                                []( const std::string &topic, const std::string &data )
                                                {
                                                    if ( g_receivingDisabled.load() )
                                                    {
                                                        return; // teardown intake gate (CR-02)
                                                    }
                                                    gcs::Messaging* messaging = nullptr;
                                                    {
                                                        std::lock_guard<std::mutex> lock( g_mutex );
                                                        messaging = g_messaging.get();
                                                        if ( messaging != nullptr )
                                                        {
                                                            g_inFlight += 1; // counted until the funnel returns (WR-02)
                                                        }
                                                    }
                                                    if ( messaging == nullptr )
                                                    {
                                                        return;
                                                    }
                                                    messaging->OnLiveMessage( topic, data );
                                                    {
                                                        std::lock_guard<std::mutex> lock( g_mutex );
                                                        g_inFlight -= 1;
                                                    }
                                                    g_idleCond.notify_all();
                                                } )
                                .has_value();
        lock.lock();
        g_inFlight -= 1;
        g_idleCond.notify_all();
        if ( !liveOk )
        {
            spdlog::error( "gcs_ffi: live subscribe failed for room '{}'", roomTopic );
            // WR-03: surface the partial failure on the push port like every
            // other failure on the join path — the room otherwise appears
            // joined while live delivery is dead (CRDT heal only).
            PostErrorNotice( "live subscribe failed for room '" + roomTopic + "'" );
        }
        return liveOk;
    }

    /**
     * \brief Whether a scope already carries a member roster (P5 gate).
     *
     * The P5 retroactive guards enforce the D-08 matrix only once a scope has
     * member records — a pre-membership scope (no creator record, e.g. a
     * Phase 2/3 catalog or a smoke topic) stays ungated so legacy flows keep
     * working. Callers must hold g_mutex (reads g_membership).
     *
     * \param[in] scopeId Space id or standalone room id.
     * \return true when the scope has at least one live member record.
     */
    bool ScopeHasRoster( const std::string &scopeId )
    {
        auto members = g_membership->MembersFor( scopeId );
        return members.has_value() && members.value().member_size() > 0;
    }

    /**
     * \brief Whether @p role's capability rank is at least @p minimum (D-08).
     *
     * The proto Role enum is ordered by DESCENDING privilege
     * (ROLE_SUPER_ADMIN=1, ROLE_ADMIN=2, ROLE_MODERATOR=3, ROLE_MEMBER=4,
     * ROLE_GUEST=5), so "at least @p minimum" is `role <= minimum`, NOT `>=`.
     * ROLE_UNSPECIFIED (0) is never "at least" anything — it is excluded so a
     * malformed role can never satisfy a write guard. The D-08 capability
     * matrix (Admin+ config, Member+ write, Guest read-only) is expressed with
     * this single rank predicate so no arm can invert the comparison.
     *
     * \param[in] role    The caller's resolved role.
     * \param[in] minimum The minimum required role (e.g. ROLE_ADMIN).
     * \return true when role is a concrete role of at least the minimum rank.
     */
    bool RoleAtLeast( gcs::chat::Role role, gcs::chat::Role minimum )
    {
        return role != gcs::chat::ROLE_UNSPECIFIED && role <= minimum;
    }

    /**
     * \brief Recomputes the derived-join set through the room-session service
     *        (D-04) and replays history + live subscribe for the rooms it
     *        newly registered.
     *
     * The service owns the whole projection (positive terms from the entity
     * catalog, the leave term, registration, eviction, and the
     * explicit-outranks-derivation rule) and NEVER invokes the sink here
     * (D-36), so the adapter keeps its push sequence: this call, then the
     * caller's SpaceTree and RoomList pushes. Only two adapter-owned effects
     * remain — logging the registration failures with the frozen diagnostic
     * text and arming the per-room replay/subscribe for the newly
     * registered topics. Callers hold g_mutex via lock; the lock is released
     * only around each blocking live subscribe (CR-01 — see SubscribeLive).
     *
     * \param[in] lock The caller's held unique_lock of g_mutex.
     */
    void ApplyDerivedJoins( std::unique_lock<std::mutex> &lock )
    {
        const gcs::RoomSession::DerivedJoinResult derived = g_roomSession->RefreshDerivedJoins();
        for ( const std::string& topic : derived.failed )
        {
            spdlog::error( "gcs_ffi: derived join topic '{}' failed to register — "
                           "not added to the room list",
                           topic );
        }
        // D-06: a newly derived (auto-joined) room replays its history and
        // arms the live subscribe so it receives live messages (derived joins).
        for ( const std::string& topic : derived.registered )
        {
            PushMessageHistory( topic );
            SubscribeLive( lock, topic );
        }
    }

} // namespace

extern "C"
{
    GCS_FFI_API GcsSession* gcs_init( const uint8_t* configBytes, size_t configLength ) GCS_FFI_NOEXCEPT
    {
        // unique_lock (not lock_guard): ApplyDerivedJoins releases the
        // lock around each blocking live subscribe (CR-01 — see
        // SubscribeLive) and needs to re-acquire it afterwards.
        std::unique_lock<std::mutex> lock( g_mutex );

        if ( g_tearingDown.load() )
        {
            return nullptr; // a teardown's unlocked destruction phase is mid-flight (CR-02)
        }

        // One-time Dart API_DL state check (per-process init contract of
        // dart_api_dl.h). DEVIATION from plan text (Rule 1): the plan calls for
        // Dart_InitializeApiDL(nullptr) here, but the vendored SDK source
        // dereferences its argument unconditionally (dart_api_dl.c —
        // `dart_api_data->major`), so a null table pointer would fault. The
        // Dart VM's table pointer (NativeApi.initializeApiDLData) is not carried
        // by the four-function ABI; the Dart side initializes the table by
        // calling this library's exported Dart_InitializeApiDL symbol (verified
        // exported from libgcs_ffi.dylib). Until that runs, Dart_PostCObject_DL
        // stays null and PostToDart is a safe no-op — non-callback FFI calls
        // remain fully usable (the plan's log-and-continue outcome).
        if ( !g_apiDlInitialized.exchange( true ) )
        {
            if ( Dart_PostCObject_DL == nullptr )
            {
                spdlog::error( "gcs_ffi: Dart API_DL table not initialized — pushed GcsEvent "
                               "delivery disabled until Dart calls Dart_InitializeApiDL" );
            }
        }

        if ( g_session )
        {
            return reinterpret_cast<GcsSession*>( g_session.get() ); // idempotent
        }
        if ( configBytes == nullptr || configLength == 0 )
        {
            return nullptr;
        }
        if ( configLength > static_cast<size_t>( std::numeric_limits<int>::max() ) )
        {
            return nullptr; // unvalidated size_t->int narrowing at the ABI boundary (IN-01)
        }

        gcs::chat::GcsConfig config;
        if ( !config.ParseFromArray( configBytes, static_cast<int>( configLength ) ) )
        {
            return nullptr; // untrusted bytes never reach partially-parsed state
        }
        if ( config.codec() != gcs::chat::CODEC_PROTOBUF )
        {
            return nullptr; // D-29: codec bound at creation, immutable for the store's lifetime
        }

        // GCS component logs mirror to a rotating gcs_chat.log beside the
        // store — file logs are the post-hoc diagnostic surface for packaged
        // apps (the node's own sgnslog.log lands under the same base).
        // Configured BEFORE the node boot so boot failures are captured.
        sgns::gcs::SetGcsFileLogBasePath( SessionBasePath( config ) );
        sgns::gcs::ApplyFileSinkToDefaultLogger();

        // D-20 ordering: the store needs a booted GeniusSDK node and nothing
        // on the Dart side of this ABI boots one — boot the embedded node here
        // (reusing an externally booted node when present).
        if ( !EnsureSdkBooted( config ) )
        {
            return nullptr;
        }

        gcs::CoreSession::Config coreConfig{};
        coreConfig.m_dbPath = config.db_path(); // empty allowed — store default

        auto session = std::make_unique<gcs::CoreSession>( std::move( coreConfig ) );
        if ( !session->Initialize().has_value() )
        {
            // IN-02: pair the embedded boot this gcs_init performed — the
            // node (wallet, threads, ports) must not keep running after a
            // failed init leaves no session owning it. Mirrors the smoke-topic
            // failure path below (Shutdown is an idempotent no-op for a
            // session whose Initialize failed); resetting the pairing flag
            // keeps a later successful boot/shutdown cycle balanced.
            session->Shutdown();
            if ( g_sdkBootedHere )
            {
                g_sdkBootedHere = false;
                GeniusSDKShutdown();
            }
            return nullptr;
        }

        // D-26: pre-join the smoke-topic set so the pushed room list is
        // non-empty; only topics that joined both ways are listed (listen
        // first, then broadcast — GcsGlobalDb::Initialize's D-07 ordering).
        // The joined set is handed to the room-session service below as its
        // initial registry (CPLX-01).
        std::vector<std::string> initialSmokeTopics;
        const gcs::RoomSession::SmokeJoinResult smoke = gcs::RoomSession::RegisterSmokeTopics( *session );
        for ( const std::string& smokeTopic : smoke.failed )
        {
            spdlog::error( "gcs_ffi: smoke topic '{}' failed to join during init", smokeTopic );
        }
        initialSmokeTopics = std::move( smoke.joined );
        // A session that joined NO smoke topic cannot honor the non-empty
        // room-list contract (gcs_core.h) — fail init instead of returning a
        // silently degraded session the caller cannot distinguish from a
        // healthy one once Readiness(ready=true) is pushed.
        if ( initialSmokeTopics.empty() )
        {
            spdlog::error( "gcs_ffi: no smoke topic could be joined — failing gcs_init" );
            session->Shutdown();
            return nullptr;
        }

        // WR-06 (registration half): every node subscribes to the membership
        // replication topic, so member and invite records for a scope this node
        // has NOT joined still converge (a recipient by definition has not
        // joined the invited scope). Listen first, then broadcast — the same
        // D-07 ordering as the smoke topics and derived rooms. This topic is
        // infrastructure, NOT a user-facing room, so it is deliberately kept
        // out of the room-session service's joined set: the pushed
        // RoomList/SpaceTree must never surface a phantom room (T-04-11-04).
        // Registration precedes installing
        // g_session so a failure can shut the LOCAL session down and fail init
        // without leaving a half-initialized global (the smoke-topic contract;
        // T-04-11-02).
        if ( !session->AddListenTopic( gcs::Membership::kMembershipTopic ).has_value()
             || !session->AddBroadcastTopic( gcs::Membership::kMembershipTopic ).has_value() )
        {
            spdlog::error( "gcs_ffi: membership topic '{}' failed to join during init",
                           gcs::Membership::kMembershipTopic );
            session->Shutdown();
            return nullptr;
        }

        g_session = std::move( session );

        // Re-arm receive intake: a prior gcs_shutdown latched the teardown
        // gate closed (CR-02) — the fresh session's receive callbacks funnel.
        g_receivingDisabled.store( false );

        // Phase 3 (D-08): construct the messaging component with the REAL
        // vendored-OpenSSL crypto seam injected and encryption enabled by
        // default for all Phase 3 rooms. The EventSink self-locks g_mutex
        // around PostToDart — the precise ABBA rule (03-06, IN-01) is that
        // no Messaging method that PUSHES via the sink may run under
        // g_mutex (see the kSendText arm and the receive lambdas), so the
        // sink must provide its own serialization. Messaging::QueryHistory
        // via PushMessageHistory is the sanctioned exception: it never
        // invokes the sink and its GlobalDB scan is a converged local read,
        // so it runs under g_mutex on the join paths (a future scan that
        // waits on the CRDT job pipeline would have to move out from under
        // the mutex). The FFI names the adapter functions here but never
        // calls EVP directly — encryption/decryption happen inside
        // Messaging, and the FFI/Dart only push/see plaintext events (D-08).
        {
            gcs::Messaging::CryptoSeam cryptoSeam;
            cryptoSeam.encrypt = &gcs::crypto::EncryptPayload;
            cryptoSeam.decrypt = &gcs::crypto::DecryptPayload;
            cryptoSeam.enabled = true;
            g_messaging = std::make_unique<gcs::Messaging>(
                *g_session, std::string( GeniusSDKGetAddress().address ),
                []( const gcs::chat::GcsEvent &event )
                {
                    std::lock_guard<std::mutex> lock( g_mutex );
                    PostToDart( event );
                },
                cryptoSeam );
        }

        // Bridge CRDT-synced message arrivals into the Messaging receive funnel
        // (D-03 heal path). The callback fires on the io/DagWorker thread, so
        // it checks the teardown intake gate ATOMICALLY (CR-02) and takes
        // g_mutex ONLY to copy the Messaging pointer, calling OnMessageArrived
        // outside the lock — holding g_mutex across a Messaging call can
        // deadlock against a command thread blocked in SendMessage's
        // WaitForJob (ABBA fix, 03-06; T-03-14). Decryption happens inside
        // the Messaging funnel (D-08).
        if ( !g_session->RegisterNewElementCallback(
                   gcs::Messaging::kMessagesKeyCallbackPattern,
                   []( const std::string &key, const std::string &value )
                   {
                       if ( g_receivingDisabled.load() )
                       {
                           return; // teardown intake gate (CR-02)
                       }
                       gcs::Messaging* messaging = nullptr;
                       {
                           std::lock_guard<std::mutex> lock( g_mutex );
                           messaging = g_messaging.get();
                           if ( messaging != nullptr )
                           {
                               g_inFlight += 1; // counted until the funnel returns (WR-02)
                           }
                       }
                       if ( messaging == nullptr )
                       {
                           return;
                       }
                       messaging->OnMessageArrived( key, value );
                       {
                           std::lock_guard<std::mutex> lock( g_mutex );
                           g_inFlight -= 1;
                       }
                       g_idleCond.notify_all();
                   } )
                  .has_value() )
        {
            spdlog::error( "gcs_ffi: message receive-callback registration failed" );
        }

        // Bridge CRDT-synced member arrivals into the Membership receive funnel
        // (D-01/D-04 heal path, P6). Identical discipline to the messages
        // callback above: the DagWorker thread checks the teardown intake gate
        // ATOMICALLY (CR-02), takes g_mutex ONLY to copy the Membership pointer,
        // and calls OnMemberArrived OUTSIDE the lock — holding g_mutex across a
        // Membership call can deadlock against a command thread blocked in a
        // Membership Put's WaitForJob (ABBA fix, 03-06; T-04-05-DoS). The
        // registration precedes the g_membership construction below; the lambda
        // reads the global lazily, so an arrival before construction is a safe
        // no-op. Hostile/forged member records are skip-and-logged inside
        // OnMemberArrived, never trusted.
        if ( !g_session->RegisterNewElementCallback(
                   gcs::Membership::kMembersKeyCallbackPattern,
                   []( const std::string &key, const std::string &value )
                   {
                       if ( g_receivingDisabled.load() )
                       {
                           return; // teardown intake gate (CR-02)
                       }
                       gcs::Membership* membership = nullptr;
                       {
                           std::lock_guard<std::mutex> lock( g_mutex );
                           membership = g_membership.get();
                           if ( membership != nullptr )
                           {
                               g_inFlight += 1; // counted until the funnel returns (WR-02)
                           }
                       }
                       if ( membership == nullptr )
                       {
                           return;
                       }
                       membership->OnMemberArrived( key, value );
                       {
                           std::lock_guard<std::mutex> lock( g_mutex );
                           g_inFlight -= 1;
                       }
                       g_idleCond.notify_all();
                   } )
                  .has_value() )
        {
            spdlog::error( "gcs_ffi: member receive-callback registration failed" );
        }

        // Phase 2: replay the persisted entity catalog (D-02). Construct the
        // store ONLY after the g_session move — the entity store registers its
        // CRDT writes through that session. A load failure is logged and never fails init:
        // LoadFromStore treats a missing manifest as an empty catalog, so an
        // error here still leaves a usable session with an empty catalog. No
        // pushes in this block — the Dart port is not yet registered, so posts
        // would be silent no-ops (Pitfall 9: SpaceTree pushes live in
        // gcs_subscribe and after mutations).
        // D-03: stamp the real local wallet address into `creator` on every
        // new space / standalone room (the Super Admin authority). The same
        // address is the Membership identity below.
        g_entities = std::make_unique<gcs::EntityStore>( *g_session,
                                                         std::string( GeniusSDKGetAddress().address ) );
        if ( g_entities->LoadFromStore().has_error() )
        {
            spdlog::error( "gcs_ffi: entity catalog load failed — continuing with an empty catalog" );
        }

        // Phase 4: construct the membership component with the REAL vendored
        // D-06 key-wrap seam injected and the D-06 path enabled by default.
        // The EventSink self-locks g_mutex around PostToDart (exact ABBA rule,
        // 03-06/IN-01): no Membership mutator that PUSHES via the sink may run
        // under g_mutex, so the sink must provide its own serialization (see
        // the membership dispatch arms, which copy the pointer under the lock
        // and call the mutator outside it — same as kSendText). Constructed
        // AFTER the entity load so ApplyDerivedJoins (whose derived-join
        // filter consults HasExplicitLeave, D-02) always sees a live
        // g_membership. The seam is
        // built by member assignment, NOT brace-init (KeyWrapSeam has a
        // user-provided default ctor — same reason as the CryptoSeam above).
        //
        // All SIX callables are required for a production invite to be both
        // bearer-gated and issuer-authenticated (WR-04 parity with the 04-09
        // fixtures): leaving either auth callable empty makes
        // InviteAuthEnabled() false and silently reverts production to ungated
        // invites (T-04-11-05); leaving the issuer pair empty makes
        // IssuerAuthEnabled() false and rejects every mint/redeem (MEMB-01/
        // CR-08). No crypto is implemented here — the seam points at the crypto
        // owner's functions, and the issuer pair is derived from the embedded
        // node's active account.
        {
            gcs::Membership::KeyWrapSeam keyWrapSeam;
            keyWrapSeam.wrap = &gcs::crypto::WrapRoomKey;
            keyWrapSeam.unwrap = &gcs::crypto::UnwrapRoomKey;
            keyWrapSeam.mintAuth = &gcs::crypto::MintInviteAuthenticator;
            keyWrapSeam.verifyAuth = &gcs::crypto::VerifyInviteAuthenticator;

            // The node's active account is the only holder of the signing key
            // (T-04-16-01): read its mnemonic into a local, build the account,
            // and never store or log the mnemonic. GeniusSDKGetMnemonic()
            // returns the struct BY VALUE and zeroes it when no node/account
            // exists, so an empty string means "no active account".
            const std::string mnemonic( GeniusSDKGetMnemonic().mnemonic );
            if ( mnemonic.empty() )
            {
                spdlog::error( "gcs_ffi: no active account mnemonic — the "
                               "issuer-signing seam cannot be built; production "
                               "invites will fail closed" );
            }
            else
            {
                // SessionBasePath is the node/wallet identity scope at boot
                // (EnsureSdkBooted); reuse it rather than deriving a second
                // base path. NewFromMnemonic needs boost::filesystem::path
                // while SessionBasePath returns std::filesystem::path.
                const boost::filesystem::path accountBasePath(
                    SessionBasePath( config ).string() );
                std::shared_ptr<sgns::GeniusAccount> inviteAccount =
                    sgns::GeniusAccount::NewFromMnemonic(
                        GeniusSDKGetNode()->GetTokenID(), mnemonic, accountBasePath );
                if ( inviteAccount == nullptr )
                {
                    spdlog::error( "gcs_ffi: could not build the issuer account "
                                   "from the active mnemonic — production invites "
                                   "will fail closed" );
                }
                else
                {
                    g_inviteAccount = inviteAccount;
                    spdlog::info( "gcs_ffi: issuer signer active for wallet '{}'",
                                  std::string( GeniusSDKGetAddress().address ) );
                    // Each lambda captures its OWN copy of the shared_ptr, so a
                    // later global reset cannot dangle a live callable.
                    keyWrapSeam.sign =
                        [inviteAccount]( const std::string &payload,
                                         const std::string &issuer )
                        -> outcome::result<std::string>
                    {
                        if ( inviteAccount == nullptr
                             || issuer != std::string( GeniusSDKGetAddress().address ) )
                        {
                            return outcome::failure( sgns::gcs::Error::GcsDbError );
                        }
                        const std::vector<uint8_t> data( payload.begin(), payload.end() );
                        const std::vector<uint8_t> raw = inviteAccount->Sign( data );
                        if ( raw.empty() )
                        {
                            return outcome::failure( sgns::gcs::Error::GcsDbError );
                        }
                        // Binary-safe: never a C-string operation on raw bytes.
                        return outcome::success( std::string( raw.begin(), raw.end() ) );
                    };
                    keyWrapSeam.verifyIssuer =
                        [inviteAccount]( const std::string &issuer,
                                         const std::string &payload,
                                         const std::string &signature )
                        -> outcome::result<bool>
                    {
                        if ( inviteAccount == nullptr )
                        {
                            return outcome::success( false );
                        }
                        // The seam order is (issuer, payload, signature);
                        // GeniusSigner takes (address, signature, data) — the
                        // payload must never occupy the signature slot
                        // (T-04-16-04). The signer needs BARE hex (base::unhex).
                        std::string bareAddress = issuer;
                        if ( bareAddress.rfind( "0x", 0 ) == 0 )
                        {
                            bareAddress.erase( 0, 2 );
                        }
                        if ( signature.size() != gcs::Membership::kSignatureBytes )
                        {
                            return outcome::success( false );
                        }
                        const std::vector<uint8_t> signatureBytes( signature.begin(),
                                                                   signature.end() );
                        const std::vector<uint8_t> payloadBytes( payload.begin(),
                                                                 payload.end() );
                        return outcome::success( sgns::GeniusSigner::VerifySignature(
                            bareAddress, signatureBytes, payloadBytes ) );
                    };
                }
            }

            keyWrapSeam.enabled = true;
            g_membership = std::make_unique<gcs::Membership>(
                *g_session, *g_entities, std::string( GeniusSDKGetAddress().address ),
                []( const gcs::chat::GcsEvent &event )
                {
                    std::lock_guard<std::mutex> lock( g_mutex );
                    PostToDart( event );
                },
                keyWrapSeam );
        }

        // Phase 4.1: install the joined-room service with the smoke topics as
        // its initial registry (CPLX-01). The service owns every join rule —
        // grammar, registration, dedup/re-join, explicit provenance, derived
        // eviction, and the send/create/update permission denials — so the
        // arms below only validate arguments and translate typed outcomes
        // (CPLX-02/03). The sink is the Membership-sink idiom: the service
        // invokes it with its own mutex released after every successful
        // JoinTopic, and the sink self-locks g_mutex around the RoomList push
        // (the payload is rebuilt from the service's joined set under the
        // lock, so the push serializes with every other g_mutex holder).
        g_roomSession = std::make_unique<gcs::RoomSession>(
            *g_session, *g_entities, *g_membership, std::move( initialSmokeTopics ),
            []( const gcs::RoomSession::RegisteredRooms & )
            {
                std::lock_guard<std::mutex> lock( g_mutex );
                PostToDart( BuildRoomListEvent() );
            },
            gcs::RoomSession::TopicRegistrar{} );
        ApplyDerivedJoins( lock );

        return reinterpret_cast<GcsSession*>( g_session.get() );
    }

    GCS_FFI_API int gcs_publish( GcsSession* session, const char* topic,
                                 const uint8_t* payloadBytes, size_t payloadLength ) GCS_FFI_NOEXCEPT
    {
        // unique_lock (not lock_guard): the kSendText arm releases g_mutex
        // across Messaging::SendMessage — its topics-aware archive Put blocks
        // in WaitForJob, and the job pipeline fires the CRDT heal callback on
        // the DagWorker thread, whose lambda takes g_mutex. Holding g_mutex
        // across the blocking Put is an ABBA deadlock (03-06 multinode test).
        std::unique_lock<std::mutex> lock( g_mutex );

        if ( g_session == nullptr || reinterpret_cast<gcs::CoreSession*>( session ) != g_session.get()
             || topic == nullptr || payloadBytes == nullptr || payloadLength == 0 )
        {
            // payloadLength zero is invalid per the gcs_publish doc contract —
            // reject it as an argument error instead of letting it parse as an
            // empty proto and surface later as PAYLOAD_NOT_SET (IN-03).
            return GCS_ERROR_INVALID_ARGUMENT;
        }
        if ( payloadLength > static_cast<size_t>( std::numeric_limits<int>::max() ) )
        {
            return GCS_ERROR_INVALID_ARGUMENT; // unvalidated size_t->int narrowing at the ABI boundary (IN-01)
        }
        if ( !g_session->IsRunning() )
        {
            return GCS_ERROR_NOT_RUNNING;
        }
        if ( std::strcmp( topic, kCommandTopic ) != 0 )
        {
            return GCS_ERROR_INVALID_ARGUMENT; // Phase 1: the store's namespace grows in later phases
        }

        // Copy the caller-owned buffer inside the lock — the caller owns it only for
        // the call duration and no pointer to it is retained after return.
        const std::string payload( reinterpret_cast<const char*>( payloadBytes ), payloadLength );

        gcs::chat::GcsCommand command;
        if ( !command.ParseFromArray( payload.data(), static_cast<int>( payload.size() ) ) )
        {
            PostErrorNotice( "GcsCommand parse failed" ); // D-29: raw error string on the push port
            return GCS_ERROR_INVALID_ARGUMENT;
        }

        switch ( command.payload_case() )
        {
        case gcs::chat::GcsCommand::kJoinTopic:
        {
            const std::string roomTopic = command.join_topic().room_topic();
            if ( roomTopic.empty() )
            {
                PostErrorNotice( "join_topic rejected: room_topic is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // The join rule is the room-session service's (CPLX-01/02):
            // length/shape grammar, listen-then-broadcast registration
            // (D-07 — a failed listen skips the broadcast and mutates no
            // registry state), idempotent dedup, explicit provenance (WR-03 —
            // derived eviction can never revoke an explicit join), and the
            // RoomList push through the service's sink. Called WITHOUT
            // g_mutex (the sink re-enters g_mutex — the Membership sink
            // idiom, ABBA 03-06); the raw pointer is safe across the
            // unlocked window because the call is counted in g_inFlight and
            // gcs_shutdown drains that count (WR-02).
            gcs::RoomSession* roomSession = g_roomSession.get();
            g_inFlight += 1;
            lock.unlock();
            const gcs::RoomSession::JoinOutcome joinResult = roomSession->JoinTopic( roomTopic );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            switch ( joinResult )
            {
            case gcs::RoomSession::JoinOutcome::kInvalidTooLong:
                PostErrorNotice( "join_topic rejected: room_topic exceeds maximum length" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            case gcs::RoomSession::JoinOutcome::kInvalidShape:
                // WR-03: a topic with an extra '/' (or outside the gcs/chat/
                // namespace) makes the archive key grammar ambiguous — a
                // prefix scan for one room would return another room's records.
                PostErrorNotice( "join_topic rejected: room_topic must be 'gcs/chat/<id>' "
                                 "with no additional '/'" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            case gcs::RoomSession::JoinOutcome::kRegistrationFailed:
                // Registration failed with the registry untouched, so the
                // pushed RoomList keeps matching every topic that joined
                // BOTH ways (the failure is surfaced here).
                spdlog::error( "gcs_ffi: join_topic('{}') failed — topic not "
                               "added to the room list",
                               roomTopic );
                PostErrorNotice( "join_topic failed for room '" + roomTopic + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_GENERIC;
            default:
                break;
            }
            // The service already pushed the RoomList from inside JoinTopic
            // (its sink fired after the registry commit). D-06: replay the
            // room's history as a pushed MessageHistory batch on EVERY join,
            // re-join included (P1 review): the Dart side drops a batch while
            // the room is not the active one, so a selection-driven re-join is
            // what refills the flow when a room becomes active. IN-05's
            // re-join hazard was the live subscribe below — each re-arm
            // registers another gossipsub callback — which the early return
            // still skips.
            PushMessageHistory( roomTopic );
            if ( joinResult == gcs::RoomSession::JoinOutcome::kAlreadyJoined )
            {
                return GCS_OK; // IN-05: a re-join refreshes the room list + history only
            }
            // Arm the raw live subscribe AFTER the batch so any live message
            // lands after it and is absorbed by the id-keyed dedupe (Pitfall 3).
            if ( !SubscribeLive( lock, roomTopic ) )
            {
                // WR-03: the join itself registered (the RoomList with the
                // topic was already pushed), but live delivery is dead —
                // mirror the arm's other partial failures: the ErrorNotice is
                // pushed inside SubscribeLive, the error code returned here.
                return GCS_ERROR_GENERIC;
            }
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kSendText:
        {
            const gcs::chat::SendTextCommand& sendText = command.send_text();
            if ( sendText.room_topic().empty() )
            {
                PostErrorNotice( "send_text rejected: room_topic is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( gcs::RoomSession::IsTopicTooLong( sendText.room_topic() ) )
            {
                PostErrorNotice( "send_text rejected: room_topic exceeds maximum length" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( !gcs::RoomSession::IsValidTopicShape( sendText.room_topic() ) )
            {
                // WR-03: same archive-key grammar guard as join_topic — an
                // ambiguous topic shape never reaches the key space.
                PostErrorNotice( "send_text rejected: room_topic must be 'gcs/chat/<id>' "
                                 "with no additional '/'" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( !g_roomSession->IsJoined( sendText.room_topic() ) )
            {
                PostErrorNotice( "send_text rejected: room '" + sendText.room_topic() + "' is not joined" );
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( sendText.text().size() > kMaxMessageTextLength )
            {
                PostErrorNotice( "send_text rejected: text exceeds maximum length" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // D-08/P5: writing requires Member+ once the member scope has a
            // roster (Guest is read-only). The member scope is the parent space
            // for a nested room, else the standalone room itself; a smoke topic
            // has no entity record, so the scope stays empty and the legacy
            // path is ungated. A pre-membership scope (no roster) stays ungated.
            {
                const std::string roomId =
                    gcs::RoomSession::RoomIdFromTopic( sendText.room_topic() );
                std::string scopeId;
                for ( const gcs::chat::RoomRecord& room : g_entities->Rooms() )
                {
                    if ( room.id() != roomId )
                    {
                        continue;
                    }
                    scopeId = room.parent_space_id().empty() ? room.id() : room.parent_space_id();
                    break;
                }
                if ( !scopeId.empty() && ScopeHasRoster( scopeId )
                     && !RoleAtLeast( g_membership->LocalRoleFor( scopeId ),
                                      gcs::chat::ROLE_MEMBER ) )
                {
                    PostErrorNotice( "send_text rejected: member permission required in scope '"
                                     + scopeId + "'" ); // D-29: raw error string on the push port
                    return GCS_ERROR_INVALID_ARGUMENT;
                }
            }
            // D-03/D-04/D-07/D-08: delegate to the Messaging component, which
            // mints the id, stamps the sender, pushes pending -> live publish +
            // archive -> complete, and encrypts the envelope (production seam).
            // Called WITHOUT g_mutex: the archive Put blocks in WaitForJob and
            // the DagWorker heal lambda takes g_mutex (ABBA fix, 03-06). The
            // raw Messaging pointer is safe across the unlocked window because
            // the call is counted in g_inFlight and gcs_shutdown drains that
            // count to zero before tearing the globals down (WR-02); Messaging
            // is internally synchronized (m_seenMutex/m_archiveMutex).
            gcs::Messaging* messaging = g_messaging.get();
            g_inFlight += 1;
            lock.unlock();
            const bool sendOk = messaging->SendMessage( sendText.room_topic(), sendText.text() ).has_value();
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !sendOk )
            {
                PostErrorNotice( "send_text failed for room '" + sendText.room_topic() + "'" );
                return GCS_ERROR_GENERIC;
            }
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kCreateSpace:
        {
            const gcs::chat::CreateSpaceCommand& createSpace = command.create_space();
            if ( createSpace.name().empty() )
            {
                PostErrorNotice( "create_space rejected: name is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( Utf8CodePointCount( createSpace.name() ) > kMaxEntityNameLength )
            {
                PostErrorNotice( "create_space rejected: name exceeds maximum length" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // C++ mints the id and stamps every authority field (D-01/D-27);
            // Dart's command is data-only. A new space has no rooms yet, so
            // the derived-join set — and the RoomList — cannot change here.
            // D-08: anyone may create a space (the creator becomes its Super
            // Admin), so no role guard applies here. MEMB-05: the creation-time
            // invite gate is C++-persisted (never client-authoritative).
            auto created = g_entities->CreateSpace( createSpace.name(), createSpace.is_public(),
                                                    createSpace.auto_join_rooms(),
                                                    createSpace.members_can_invite() );
            if ( !created.has_value() )
            {
                spdlog::error( "gcs_ffi: create_space store write failed for '{}'",
                               createSpace.name() );
                PostErrorNotice( "create_space store write failed for '" + createSpace.name()
                                 + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_GENERIC;
            }
            // D-03: mint the creator's Super Admin record for the new scope.
            // Membership pushes the scope's MemberList via the sink internally.
            // Called WITHOUT g_mutex (the kSendText unlocked-window rule): the
            // member-record Put blocks in WaitForJob while the DagWorker heal
            // lambda waits on g_mutex (ABBA, 03-06); the raw pointer is safe
            // across the window because the call is counted in g_inFlight and
            // gcs_shutdown drains it (WR-02).
            const std::string scopeId      = created.value().id();
            gcs::Membership*  membership   = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const bool creatorOk = membership->OnScopeCreated( scopeId, "", /*isSpace=*/true ).has_value();
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !creatorOk )
            {
                spdlog::error( "gcs_ffi: create_space membership record write failed for '{}'", scopeId );
                PostErrorNotice( "create_space membership write failed for '" + scopeId
                                 + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_GENERIC;
            }
            PostToDart( BuildSpaceTreeEvent() );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kCreateRoom:
        {
            const gcs::chat::CreateRoomCommand& createRoom = command.create_room();
            if ( createRoom.name().empty() )
            {
                PostErrorNotice( "create_room rejected: name is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( Utf8CodePointCount( createRoom.name() ) > kMaxEntityNameLength )
            {
                PostErrorNotice( "create_room rejected: name exceeds maximum length" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // Empty parent = standalone room (D-01 unified room model); a
            // non-empty parent must reference a known, non-tombstoned space
            // (T-02-05) — rejected before any store write.
            if ( !createRoom.parent_space_id().empty()
                 && !g_entities->IsValidParentSpace( createRoom.parent_space_id() ) )
            {
                PostErrorNotice( "create_room rejected: parent space '" + createRoom.parent_space_id()
                                 + "' not found" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // D-08/P5: a NESTED room requires Admin+ in the parent space once
            // that space has a roster (a standalone room is its own scope —
            // anyone may create it). A pre-membership parent (no member
            // records yet) stays ungated so legacy catalogs keep working.
            const bool isStandalone = createRoom.parent_space_id().empty();
            if ( !isStandalone && ScopeHasRoster( createRoom.parent_space_id() )
                 && !RoleAtLeast( g_membership->LocalRoleFor( createRoom.parent_space_id() ),
                                  gcs::chat::ROLE_ADMIN ) )
            {
                PostErrorNotice( "create_room rejected: admin permission required in parent space '"
                                 + createRoom.parent_space_id() + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            auto created = g_entities->CreateRoom( createRoom.name(), createRoom.parent_space_id(),
                                                   createRoom.members_can_invite() );
            if ( !created.has_value() )
            {
                spdlog::error( "gcs_ffi: create_room store write failed for '{}'", createRoom.name() );
                PostErrorNotice( "create_room store write failed for '" + createRoom.name()
                                 + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_GENERIC;
            }
            const std::string roomId = created.value().id();
            if ( !isStandalone )
            {
                // D-06: a NESTED room gets its own random 32-byte room key at
                // creation and stores it for the room's HKDF ikm. A standalone
                // room mints + stores its key inside OnScopeCreated below — so
                // never mint here for that branch. A mint failure (RAND_bytes)
                // simply leaves no stored key, and DeriveRoomKey falls back to
                // the pre-membership topic derivation (never a silent empty-key
                // store).
                std::vector<unsigned char> roomKey = gcs::crypto::MintRoomKey();
                if ( !roomKey.empty() )
                {
                    gcs::crypto::StoreRoomKey( gcs::RoomSession::TopicForRoomId( roomId ), roomKey );
                }
            }
            else
            {
                // D-03: a standalone room is its own Super Admin scope — mint
                // the creator record (which also mints + stores the room key
                // and pushes the MemberList via the sink). Called WITHOUT
                // g_mutex (kSendText unlocked-window rule, ABBA 03-06; the
                // pointer is safe via g_inFlight, WR-02).
                gcs::Membership* membership = g_membership.get();
                g_inFlight += 1;
                lock.unlock();
                const bool creatorOk = membership->OnScopeCreated( roomId,
                                                                   gcs::RoomSession::TopicForRoomId( roomId ),
                                                                   /*isSpace=*/false )
                                           .has_value();
                lock.lock();
                g_inFlight -= 1;
                g_idleCond.notify_all();
                if ( !creatorOk )
                {
                    spdlog::error( "gcs_ffi: create_room membership record write failed for '{}'", roomId );
                    PostErrorNotice( "create_room membership write failed for '" + roomId
                                     + "'" ); // D-29: raw error string on the push port
                    return GCS_ERROR_GENERIC;
                }
                PostToDart( BuildMemberListEvent( roomId ) );
            }
            // The new room may be auto-joined (parent autoJoinRooms) — recompute
            // the derived set so RoomList reflects it (D-04, retroactive by
            // construction).
            ApplyDerivedJoins( lock );
            PostToDart( BuildSpaceTreeEvent() );
            PostToDart( BuildRoomListEvent() );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kUpdateSpace:
        {
            const gcs::chat::UpdateSpaceCommand& updateSpace = command.update_space();
            if ( updateSpace.space_id().empty() || updateSpace.name().empty() )
            {
                PostErrorNotice( "update_space rejected: space_id and name must be non-empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            if ( Utf8CodePointCount( updateSpace.name() ) > kMaxEntityNameLength )
            {
                PostErrorNotice( "update_space rejected: name exceeds maximum length" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // D-08/P5: config changes require Super Admin/Admin once the space
            // has a roster (a pre-membership space stays ungated).
            if ( ScopeHasRoster( updateSpace.space_id() )
                 && !RoleAtLeast( g_membership->LocalRoleFor( updateSpace.space_id() ),
                                  gcs::chat::ROLE_ADMIN ) )
            {
                PostErrorNotice( "update_space rejected: admin permission required for '"
                                 + updateSpace.space_id() + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            // Full desired state, never a patch (per-key LWW replaces the whole
            // value); EntityStore preserves the immutable fields from the stored
            // record and re-stamps updated_at_ms. D-08/MEMB-05: members_can_invite
            // is desired state and applied as-is (the space owns the post-creation
            // toggle).
            gcs::chat::SpaceRecord desired;
            desired.set_id( updateSpace.space_id() );
            desired.set_name( updateSpace.name() );
            desired.set_is_public( updateSpace.is_public() );
            desired.set_auto_join_rooms( updateSpace.auto_join_rooms() );
            desired.set_members_can_invite( updateSpace.members_can_invite() );
            if ( !g_entities->UpdateSpace( desired ).has_value() )
            {
                spdlog::error( "gcs_ffi: update_space failed for '{}'", updateSpace.space_id() );
                PostErrorNotice( "update_space failed for '" + updateSpace.space_id()
                                 + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_GENERIC;
            }
            // An autoJoinRooms toggle changes the derived set (D-04) — recompute
            // so RoomList gains/loses the space's rooms.
            ApplyDerivedJoins( lock );
            PostToDart( BuildSpaceTreeEvent() );
            PostToDart( BuildRoomListEvent() );
            return GCS_OK;
        }
        // === Phase 4: membership & invites (D-02/D-03/D-05/D-07/D-08) ===
        // Each arm below validates the command shape (V5) and delegates to the
        // Membership write guard — the D-08 permission matrix and the D-03/D-07
        // Super Admin invariants are C++-owned, never client-side. Every
        // mutator runs WITHOUT g_mutex (the kSendText unlocked-window rule):
        // the mutator pushes via the sink, which self-locks g_mutex, and its
        // member-record Put blocks in WaitForJob while the DagWorker heal
        // lambda waits on g_mutex — holding g_mutex across it is the 03-06 ABBA
        // deadlock. The raw pointer is safe across the window because the call
        // is counted in g_inFlight and gcs_shutdown drains that count (WR-02).
        case gcs::chat::GcsCommand::kInvite:
        {
            // D-05 (MEMB-01): mint a capability-token invite link for a scope.
            const std::string scopeId = command.invite().scope_id();
            if ( scopeId.empty() )
            {
                PostErrorNotice( "invite rejected: scope_id is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto mintResult = membership->MintInvite( scopeId );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !mintResult.has_value() )
            {
                PostErrorNotice( "invite failed for '" + scopeId
                                 + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_GENERIC;
            }
            PostToDart( BuildInviteLinkEvent( mintResult.value(), scopeId ) );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kRedeem:
        {
            // D-05: redeem an invite link — the redeemer unwraps the room keys
            // and writes their OWN wallet-keyed member record. Membership pushes
            // the redeemed scope's MemberList via the sink internally (the scope
            // id lives in the invite record, NOT the URL), so this arm only
            // re-pushes the SpaceTree (a join may surface a new space in the
            // rail) — it must never derive the scope id from the URL itself.
            const std::string inviteUrl = command.redeem().invite_url();
            if ( inviteUrl.empty() )
            {
                PostErrorNotice( "redeem rejected: invite_url is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto redeemResult = membership->RedeemInvite( inviteUrl );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !redeemResult.has_value() )
            {
                PostErrorNotice( "redeem failed: invite link wasn't accepted" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            PostToDart( BuildSpaceTreeEvent() );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kChangeRole:
        {
            // D-03/D-08 (MEMB-02/MEMB-03): full-state role change; the Super
            // Admin (creator) is never demotable — a Membership write guard,
            // never CRDT semantics.
            const gcs::chat::ChangeRoleCommand& changeRole = command.change_role();
            if ( changeRole.scope_id().empty() || changeRole.target().empty() )
            {
                PostErrorNotice( "change_role rejected: scope_id and target must be non-empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto changeResult = membership->ChangeRole( changeRole.scope_id(), changeRole.target(),
                                                              changeRole.role() );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !changeResult.has_value() )
            {
                PostErrorNotice( "change_role rejected: permission denied" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            PostToDart( BuildMemberListEvent( changeRole.scope_id() ) );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kRemoveMember:
        {
            // D-07 (MEMB-04): member removal — dormant (awaiting Super Admin
            // approval) when 2+ admins exist, else tombstoned.
            const gcs::chat::RemoveMemberCommand& removeMember = command.remove_member();
            if ( removeMember.scope_id().empty() || removeMember.target().empty() )
            {
                PostErrorNotice( "remove_member rejected: scope_id and target must be non-empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto removeResult = membership->RemoveMember( removeMember.scope_id(),
                                                                removeMember.target() );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !removeResult.has_value() )
            {
                PostErrorNotice( "remove_member rejected: permission denied" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            PostToDart( BuildMemberListEvent( removeMember.scope_id() ) );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kLeave:
        {
            // D-02: the caller explicitly leaves a scope — writes explicit_leave
            // on their own record (never a tombstone). The Super Admin cannot
            // leave (Membership guard rejects).
            const std::string scopeId = command.leave().scope_id();
            if ( scopeId.empty() )
            {
                PostErrorNotice( "leave rejected: scope_id is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto leaveResult = membership->Leave( scopeId );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !leaveResult.has_value() )
            {
                PostErrorNotice( "leave rejected: not permitted for '" + scopeId
                                 + "'" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            PostToDart( BuildMemberListEvent( scopeId ) );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kDeleteScope:
        {
            // D-07 (MEMB-04): scope deletion — dormant (the entity record is
            // rewritten, not tombstoned, until approved) when 2+ admins exist.
            const std::string scopeId = command.delete_scope().scope_id();
            if ( scopeId.empty() )
            {
                PostErrorNotice( "delete_scope rejected: scope_id is empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto deleteResult = membership->DeleteScope( scopeId );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !deleteResult.has_value() )
            {
                PostErrorNotice( "delete_scope rejected: permission denied" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            PostToDart( BuildSpaceTreeEvent() );
            PostToDart( BuildMemberListEvent( scopeId ) );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::kApprove:
        {
            // D-07 (MEMB-04): the Super Admin activates a dormant destructive op
            // by overwriting the same key's approved_by — single-signer approval
            // survives per-key LWW (never a cross-key join).
            const gcs::chat::ApproveCommand& approve = command.approve();
            if ( approve.scope_id().empty() || approve.target().empty() )
            {
                PostErrorNotice( "approve rejected: scope_id and target must be non-empty" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            gcs::Membership* membership = g_membership.get();
            g_inFlight += 1;
            lock.unlock();
            const auto approveResult = membership->Approve( approve.scope_id(), approve.target() );
            lock.lock();
            g_inFlight -= 1;
            g_idleCond.notify_all();
            if ( !approveResult.has_value() )
            {
                PostErrorNotice( "approve rejected: permission denied" ); // D-29: raw error string on the push port
                return GCS_ERROR_INVALID_ARGUMENT;
            }
            PostToDart( BuildMemberListEvent( approve.scope_id() ) );
            PostToDart( BuildSpaceTreeEvent() );
            return GCS_OK;
        }
        case gcs::chat::GcsCommand::PAYLOAD_NOT_SET:
        default:
        {
            PostErrorNotice( "GcsCommand payload not set" );
            return GCS_ERROR_INVALID_ARGUMENT;
        }
        }
    }

    GCS_FFI_API int gcs_subscribe( GcsSession* session, const char* topic, int64_t dartPort ) GCS_FFI_NOEXCEPT
    {
        std::lock_guard<std::mutex> lock( g_mutex );

        if ( g_session == nullptr || reinterpret_cast<gcs::CoreSession*>( session ) != g_session.get()
             || topic == nullptr || dartPort == 0 )
        {
            return GCS_ERROR_INVALID_ARGUMENT;
        }
        if ( !g_session->IsRunning() )
        {
            return GCS_ERROR_NOT_RUNNING;
        }

        g_dartPort = dartPort;

        // D-05/D-26 push-not-pull: SpaceTree (catalog) first, then RoomList
        // (joined membership), then Readiness(ready=true) — tree before
        // membership before readiness (D-02), so Dart can render the catalog
        // while not ready. Phase 1 delivers the single event stream to the
        // port regardless of the topic argument; topic-graded delivery is a
        // later-phase refinement.
        PostToDart( BuildSpaceTreeEvent() );
        PostToDart( BuildRoomListEvent() );
        // D-04: replay every member scope's roster after CRDT replay so Dart
        // renders roles without a per-scope pull. A space and a standalone room
        // are member scopes; a nested room's roster is its parent space's, so it
        // is never pushed here (standalone rooms are exactly the empty-parent
        // ones). BuildMemberListEvent runs under the held lock — MembersFor is
        // a converged local prefix scan that never pushes through the sink.
        for ( const gcs::chat::SpaceRecord& space : g_entities->Spaces() )
        {
            PostToDart( BuildMemberListEvent( space.id() ) );
        }
        for ( const gcs::chat::RoomRecord& room : g_entities->Rooms() )
        {
            if ( room.parent_space_id().empty() )
            {
                PostToDart( BuildMemberListEvent( room.id() ) );
            }
        }

        gcs::chat::GcsEvent readyEvent;
        readyEvent.mutable_readiness()->set_ready( true );
        PostToDart( readyEvent );
        return GCS_OK;
    }

    GCS_FFI_API void gcs_shutdown( GcsSession* session ) GCS_FFI_NOEXCEPT
    {
        // unique_lock (not lock_guard): the in-flight drain below waits on
        // g_idleCond, which releases g_mutex while waiting so the counted
        // operations can come back under the mutex and finish (WR-02).
        std::unique_lock<std::mutex> lock( g_mutex );

        if ( g_session != nullptr && reinterpret_cast<gcs::CoreSession*>( session ) == g_session.get() )
        {
            // CR-02: stop receive intake BEFORE draining and tearing down —
            // the gate is atomic so the pubsub and DagWorker bridge callbacks
            // observe it without ever parking on g_mutex, and nothing
            // re-funnels (or re-enqueues archive work) mid-teardown.
            g_receivingDisabled.store( true );
            // WR-02: wait until every operation running unlocked against the
            // session/messaging globals (send_text, live subscribes, receive
            // funnels) is back under the mutex BEFORE teardown destroys those
            // objects — this makes the unlocked raw-pointer windows safe
            // against a concurrent gcs_shutdown instead of assuming the Dart
            // isolate serializes commands against shutdown.
            g_idleCond.wait( lock, [] { return g_inFlight == 0; } );
            // Shared teardown body — also pairs the gcs_init boot: the
            // embedded node goes down only when this library booted it. The
            // lock is passed so the blocking teardown runs OFF g_mutex.
            TeardownSessionAndNode( &lock );
        }
    }

    GCS_FFI_API void gcs_use_test_secure_storage( void ) GCS_FFI_NOEXCEPT
    {
        // The embedded node boots inside THIS image, so the factory must be
        // set on THIS image's GeniusAccount static — see the IMAGE RULE in
        // gcs_storage/common/test_env.hpp. Test seam only (header docs).
        gcs_storage::test::UseInMemorySecureStorage();
    }
} // extern "C"
