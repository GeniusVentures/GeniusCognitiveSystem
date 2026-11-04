/**
 * @file       gcs_room_session.hpp
 * @brief      GCS room-session service — the ONE owner of joined-room state and
 *             its rules (CPLX-01/02/03).
 * @details    RoomSession owns the joined-topic registry (dedup, re-join,
 *             explicit-vs-derived provenance, derived eviction) and the domain
 *             policies that govern it: the composed join predicate's leave term,
 *             the topic grammar/length rules, and the send/create/update
 *             permission denials. It composes over EntityStore (positive join
 *             terms), Membership (leave term and rank authority), and
 *             CoreSession (topic registration) instead of re-deriving any of
 *             their rules.
 *
 *             Boundary discipline (D-30/D-31): this header includes no FFI
 *             header and exposes no FFI event/payload type. Session state leaves
 *             through a constructor-injected, domain-typed Sink; the FFI adapter
 *             owns translation and push ordering.
 * @copyright  (c) 2026 GNUS.AI
 */

#ifndef GCS_ROOM_SESSION_HPP
#define GCS_ROOM_SESSION_HPP

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "gcs_core.hpp"

namespace gcs
{
    // The entity catalog and membership roster are borrowed by reference; their
    // full definitions are needed only by the implementation (forward
    // declarations keep this header light).
    class EntityStore;
    class Membership;

    /**
     * @brief The joined-topic registry and its domain policies (CPLX-01/02/03).
     *
     * The constructor stores its dependencies and the initial registry only
     * (deferred registration idiom — no I/O). Copy and move are deleted: the
     * service borrows its dependencies by reference for its whole lifetime.
     */
    class RoomSession
    {
    public:
        /// Namespace every GCS-minted room topic lives under.
        static constexpr const char *kTopicNamespace = "gcs/chat/";

        /**
         * @brief Maximum topic-string length in bytes (IN-08 hardening).
         *
         * Topics are ASCII by construction (the namespace plus a C++-minted
         * entity id), so a byte cap is exact. Sized so the longest minted
         * derived topic always fits with headroom.
         */
        static constexpr std::size_t kMaxTopicLength = 128;

        /// Pre-joined smoke topic A (D-26 — a non-empty pushed room list).
        static constexpr const char *kSmokeTopicA = "gcs/chat/smoke-test";

        /// Pre-joined smoke topic B (D-26 requires at least two).
        static constexpr const char *kSmokeTopicB = "gcs/chat/smoke-test-2";

        /// Snapshot of the joined-topic projection handed to the sink.
        struct RegisteredRooms
        {
            std::vector<std::string> topics; ///< Full joined-topic projection
        };

        /**
         * @brief Domain-typed registry-change sink (D-31).
         *
         * Invoked once per successful JoinTopic, AFTER the registry mutation and
         * with no service lock held, so the adapter may take its own g_mutex
         * inside it. An empty sink is a no-op.
         */
        using Sink = std::function<void( const RegisteredRooms & )>;

        /**
         * @brief Injected topic-registration seam.
         *
         * An enabled=false default binds the callables to the injected
         * CoreSession (production wiring, done by the constructor), while tests
         * inject an enabled fake to observe ordering and failure. The service
         * copies the callables at construction and invokes them with NO registry
         * mutex held.
         */
        struct TopicRegistrar
        {
            std::function<outcome::result<void>( const std::string & )> listen;    ///< Listen registration
            std::function<outcome::result<void>( const std::string & )> broadcast; ///< Broadcast registration
            bool enabled; ///< false = bind to the injected CoreSession

            /// Default-constructs a disabled, empty seam (binds to the injected session).
            TopicRegistrar() : enabled( false )
            {
            }
        };

        /// Typed result of a JoinTopic call (the adapter maps it to its frozen error strings).
        enum class JoinOutcome : std::uint8_t
        {
            kJoined,            ///< Newly joined and registered
            kAlreadyJoined,     ///< Re-join: refreshed, live subscribe suppressed
            kInvalidTooLong,    ///< Topic exceeds kMaxTopicLength
            kInvalidShape,      ///< Topic is not "gcs/chat/<single-segment-id>"
            kRegistrationFailed ///< Listen/broadcast registration failed
        };

        /// Result of RegisterSmokeTopics — joined and failed topic lists.
        struct SmokeJoinResult
        {
            std::vector<std::string> joined; ///< Topics registered both ways
            std::vector<std::string> failed; ///< Topics that failed registration
        };

        /// Result of RefreshDerivedJoins — newly registered topics and failures.
        struct DerivedJoinResult
        {
            std::vector<std::string> registered; ///< Newly derived topics registered
            std::vector<std::string> failed;     ///< Derived topics that failed registration
        };

        /**
         * @brief Whether a topic exceeds the byte length cap.
         *
         * @param[in] roomTopic Candidate room topic (ASCII by construction).
         * @return true when the topic carries more than kMaxTopicLength bytes.
         */
        static bool IsTopicTooLong( std::string_view roomTopic );

        /**
         * @brief Whether a topic fits "gcs/chat/<single-segment-id>" (WR-03).
         *
         * An extra '/' would make the archive-key grammar ambiguous (one topic a
         * slash-prefix of another), so only the minted shape is accepted.
         *
         * @param[in] roomTopic Candidate room topic.
         * @return true when the namespace prefix is followed by a non-empty id
         *         with no further '/'.
         */
        static bool IsValidTopicShape( std::string_view roomTopic );

        /**
         * @brief The room id carried by a topic (the suffix after the namespace).
         *
         * @param[in] roomTopic Candidate room topic.
         * @return The id suffix, or an empty string when the topic is not under
         *         kTopicNamespace.
         */
        static std::string RoomIdFromTopic( std::string_view roomTopic );

        /**
         * @brief The room topic for an id (the namespace plus the id).
         *
         * @param[in] roomId Room id.
         * @return kTopicNamespace + roomId.
         */
        static std::string TopicForRoomId( std::string_view roomId );

        /**
         * @brief Register the smoke topics listen-then-broadcast (D-07).
         *
         * A failed listen skips the broadcast for that topic; only a topic that
         * registered both ways enters the joined list. No logging here — the
         * adapter keeps the frozen diagnostic text.
         *
         * @param[in] session Session whose AddListenTopic/AddBroadcastTopic are used.
         * @return Joined and failed topic lists.
         */
        static SmokeJoinResult RegisterSmokeTopics( CoreSession &session );

        /**
         * @brief Construct the service, storing dependencies and the initial registry only.
         *
         * Performs no I/O and no fallible work (deferred registration idiom).
         *
         * @param[in] session                The owning session; must outlive this service.
         * @param[in] entities               The entity catalog (positive join terms).
         * @param[in] membership             The membership roster (leave term, rank authority).
         * @param[in] initiallyJoinedTopics  Topics already registered by the caller.
         * @param[in] sink                   Domain-typed registry-change sink (optional).
         * @param[in] registrar              Topic-registration seam (default = the session).
         */
        RoomSession( CoreSession             &session,
                     EntityStore             &entities,
                     Membership              &membership,
                     std::vector<std::string> initiallyJoinedTopics = {},
                     Sink                     sink                  = {},
                     TopicRegistrar           registrar             = {} );

        /// Default destructor — the registry mutex and vectors clean themselves up.
        ~RoomSession() = default;

        RoomSession( const RoomSession & )            = delete;
        RoomSession &operator=( const RoomSession & ) = delete;
        RoomSession( RoomSession && )                 = delete;
        RoomSession &operator=( RoomSession && )      = delete;

        /**
         * @brief Join a room topic: validate, register listen-then-broadcast, record.
         *
         * Registration runs on EVERY call, including re-joins (the session
         * registration is idempotent; only the live subscribe is suppressed by
         * kAlreadyJoined). A rejected or unregistered topic never enters the
         * registry and never reaches the sink.
         *
         * @param[in] roomTopic Candidate room topic.
         * @return The typed join outcome.
         */
        JoinOutcome JoinTopic( const std::string &roomTopic );

        /**
         * @brief Recompute the derived-join projection over the catalog (D-04).
         *
         * Positive terms come from EntityStore::DerivedJoinedTopics(); this
         * method owns only the leave term, keyed on each room's effective scope.
         * Newly derived topics register listen-then-broadcast; a topic that left
         * the derived set is evicted unless explicitly joined. The sink is NOT
         * invoked here (D-36 — the adapter keeps its push sequence).
         *
         * @return Newly registered topics and registration failures.
         */
        DerivedJoinResult RefreshDerivedJoins();

        /**
         * @brief Snapshot of the joined-topic projection.
         *
         * @return The joined topics, copied under the registry lock.
         */
        std::vector<std::string> JoinedTopics() const;

        /**
         * @brief Whether a topic is in the joined projection.
         *
         * @param[in] roomTopic Candidate room topic.
         * @return true when the topic is joined.
         */
        bool IsJoined( std::string_view roomTopic ) const;

        /**
         * @brief The send permission denial for a room topic, when denied.
         *
         * Requires Member+ once the room's effective scope has a roster; a topic
         * with no entity record (a smoke topic) and a pre-membership scope stay
         * ungated.
         *
         * @param[in] roomTopic Room topic being written to.
         * @return The denial scope id when denied; std::nullopt when allowed.
         */
        std::optional<std::string> SendTextDenial( std::string_view roomTopic ) const;

        /**
         * @brief The nested-room creation denial, when denied.
         *
         * Standalone rooms (an empty parent) are ungated; a nested room requires
         * Admin+ in the parent space once that space has a roster.
         *
         * @param[in] parentSpaceId Parent space id (empty = standalone).
         * @return The denial scope id when denied; std::nullopt when allowed.
         */
        std::optional<std::string> CreateRoomDenial( std::string_view parentSpaceId ) const;

        /**
         * @brief The space update denial, when denied.
         *
         * Requires Admin+ in the space once it has a roster.
         *
         * @param[in] spaceId Space id being updated.
         * @return The denial scope id when denied; std::nullopt when allowed.
         */
        std::optional<std::string> UpdateSpaceDenial( std::string_view spaceId ) const;

    private:
        // The session reference is captured by the registrar callables at
        // construction, so the service keeps no separate session member.
        EntityStore   &m_entities;   ///< Borrowed catalog (positive join terms, room lookup)
        Membership    &m_membership; ///< Borrowed roster (leave term, rank authority)
        Sink           m_sink;       ///< Domain-typed registry-change sink (may be empty)
        TopicRegistrar m_registrar;  ///< Copied registration seam (immutable after construction)

        /**
         * @brief Guards m_joinedTopics, m_derivedTopics, and m_explicitTopics only.
         *
         * NEVER held across a registrar call, EntityStore/Membership call, or the
         * sink (D-35): a slow registration or catalog scan must not block the
         * adapter's sink path or invert the FFI/DagWorker lock order. `mutable`
         * because the read accessors are const.
         */
        mutable std::mutex m_topicsMutex;

        std::vector<std::string> m_joinedTopics;   ///< Joined-topic projection (ordered)
        std::vector<std::string> m_derivedTopics;  ///< Auto-join-derived subset
        std::vector<std::string> m_explicitTopics; ///< Explicitly joined subset (survives eviction)
    };
} // namespace gcs

#endif // GCS_ROOM_SESSION_HPP
