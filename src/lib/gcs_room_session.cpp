/**
 * @file       gcs_room_session.cpp
 * @brief      Implementation of gcs::RoomSession — the joined-topic registry and
 *             its domain policies (CPLX-01/02/03).
 * @details    The registry mutex guards the in-memory vectors only (D-35).
 *             Registration through the injected registrar, every EntityStore or
 *             Membership call, and every sink invocation run with no service
 *             mutex held, so a slow registration or catalog scan can never block
 *             the adapter's sink path or invert the FFI/DagWorker lock order.
 *             Registration is always listen-then-broadcast (D-07), and a failed
 *             listen skips the broadcast.
 * @copyright  (c) 2026 GNUS.AI
 */

#include "gcs_room_session.hpp"

#include <algorithm>
#include <utility>

#include "gcs_entity_store.hpp"
#include "gcs_membership.hpp"

namespace gcs
{
    namespace
    {
        /**
         * @brief Bind a topic registrar to the injected session (production wiring).
         *
         * @param[in] session The session whose AddListenTopic/AddBroadcastTopic
         *                    are called; it outlives the returned registrar.
         * @return An enabled registrar forwarding to the session.
         */
        RoomSession::TopicRegistrar MakeSessionRegistrar( CoreSession &session )
        {
            RoomSession::TopicRegistrar registrar;
            registrar.listen    = [&session]( const std::string &topic ) { return session.AddListenTopic( topic ); };
            registrar.broadcast = [&session]( const std::string &topic ) { return session.AddBroadcastTopic( topic ); };
            registrar.enabled   = true;
            return registrar;
        }

        /**
         * @brief Resolve a room's effective membership scope (D-08/P5).
         *
         * Nested rooms use the parent space; standalone rooms are their own
         * scope. An empty result means the room is not in the catalog (a smoke
         * topic has no entity record).
         *
         * @param[in] rooms  Snapshot of the live room records.
         * @param[in] roomId Room id to resolve.
         * @return The effective scope id, or an empty string when not found.
         */
        std::string EffectiveScopeForRoom( const std::vector<chat::RoomRecord> &rooms, const std::string &roomId )
        {
            for ( const chat::RoomRecord &room : rooms )
            {
                if ( room.id() == roomId )
                {
                    return room.parent_space_id().empty() ? room.id() : room.parent_space_id();
                }
            }
            return {};
        }

        /**
         * @brief Whether a scope's rank gate denies the required minimum (D-08).
         *
         * The ONE gate expression: a failed roster scan denies (CR-01, 04.1-05 —
         * a read error must never fail open), a scope with no roster stays
         * ungated (the pre-membership legacy path), otherwise the local role
         * must be at least the minimum. Every denial routes through here so the
         * roster test and the rank comparison exist exactly once (T-4.1-06).
         * File-private and a free function so chat::Role never appears in the
         * public header.
         *
         * @param[in] membership The roster authority.
         * @param[in] scopeId    Space id or standalone room id.
         * @param[in] minimum    Minimum required role.
         * @return true when the roster scan fails (fail closed), or the scope
         *         has a roster and the local role is below the minimum.
         */
        bool Denied( const Membership &membership, const std::string &scopeId, chat::Role minimum )
        {
            const auto members = membership.MembersFor( scopeId );
            if ( !members.has_value() )
            {
                return true; // CR-01: a failed roster scan denies — never fail open
            }
            if ( members.value().member_size() == 0 )
            {
                return false; // pre-membership scope stays ungated
            }
            return !Membership::RoleAtLeast( membership.LocalRoleFor( scopeId ), minimum );
        }
    } // namespace

    bool RoomSession::IsTopicTooLong( std::string_view roomTopic )
    {
        return roomTopic.size() > kMaxTopicLength;
    }

    bool RoomSession::IsValidTopicShape( std::string_view roomTopic )
    {
        const std::string_view namespacePrefix{ kTopicNamespace };
        return roomTopic.size() > namespacePrefix.size() &&
               roomTopic.substr( 0, namespacePrefix.size() ) == namespacePrefix &&
               roomTopic.find( '/', namespacePrefix.size() ) == std::string_view::npos;
    }

    std::string RoomSession::RoomIdFromTopic( std::string_view roomTopic )
    {
        const std::string_view namespacePrefix{ kTopicNamespace };
        if ( roomTopic.size() <= namespacePrefix.size() ||
             roomTopic.substr( 0, namespacePrefix.size() ) != namespacePrefix )
        {
            return {};
        }
        return std::string{ roomTopic.substr( namespacePrefix.size() ) };
    }

    std::string RoomSession::TopicForRoomId( std::string_view roomId )
    {
        return std::string{ kTopicNamespace } + std::string{ roomId };
    }

    RoomSession::SmokeJoinResult RoomSession::RegisterSmokeTopics( CoreSession &session )
    {
        SmokeJoinResult result;
        for ( const char *smokeTopic : { kSmokeTopicA, kSmokeTopicB } )
        {
            const std::string topic{ smokeTopic };
            // Listen first, then broadcast (D-07). A failed listen must skip the
            // broadcast for that topic; only a topic registered BOTH ways joins.
            if ( !session.AddListenTopic( topic ).has_value() )
            {
                result.failed.push_back( topic );
                continue;
            }
            if ( !session.AddBroadcastTopic( topic ).has_value() )
            {
                result.failed.push_back( topic );
                continue;
            }
            result.joined.push_back( topic );
        }
        return result;
    }

    RoomSession::RoomSession( CoreSession             &session,
                              EntityStore             &entities,
                              Membership              &membership,
                              std::vector<std::string> initiallyJoinedTopics,
                              Sink                     sink,
                              TopicRegistrar           registrar ) :
        m_entities( entities ),
        m_membership( membership ),
        m_sink( std::move( sink ) ),
        m_registrar( registrar.enabled ? std::move( registrar ) : MakeSessionRegistrar( session ) ),
        m_joinedTopics( std::move( initiallyJoinedTopics ) )
    {
    }

    RoomSession::JoinOutcome RoomSession::JoinTopic( const std::string &roomTopic )
    {
        // Phase (a): grammar validation with no lock held. A rejected topic
        // registers nothing and never enters the registry (T-4.1-04).
        if ( IsTopicTooLong( roomTopic ) )
        {
            return JoinOutcome::kInvalidTooLong;
        }
        if ( !IsValidTopicShape( roomTopic ) )
        {
            return JoinOutcome::kInvalidShape;
        }

        // Phase (b): register listen-then-broadcast with NO registry mutex held
        // (D-35). The callables are immutable after construction, so a copy is
        // safe. A failed listen skips the broadcast (D-07 short-circuit), and a
        // failure of either mutates no registry state.
        const TopicRegistrar registrar = m_registrar;
        if ( !registrar.listen || !registrar.listen( roomTopic ).has_value() )
        {
            return JoinOutcome::kRegistrationFailed;
        }
        if ( !registrar.broadcast || !registrar.broadcast( roomTopic ).has_value() )
        {
            return JoinOutcome::kRegistrationFailed;
        }

        // Phase (c): commit the registry under the mutex only. Dedup preserves a
        // single projection entry; explicit provenance is recorded separately so
        // derived eviction can never revoke it (WR-03).
        bool            alreadyJoined = false;
        RegisteredRooms rooms;
        {
            const std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
            alreadyJoined = std::find( m_joinedTopics.begin(), m_joinedTopics.end(), roomTopic ) !=
                            m_joinedTopics.end();
            if ( !alreadyJoined )
            {
                m_joinedTopics.push_back( roomTopic );
            }
            if ( std::find( m_explicitTopics.begin(), m_explicitTopics.end(), roomTopic ) == m_explicitTopics.end() )
            {
                m_explicitTopics.push_back( roomTopic );
            }
            rooms.topics = m_joinedTopics;
        }

        // Phase (d): notify outside the lock so the adapter may take g_mutex
        // inside the sink. A re-join refreshes the projection but is reported as
        // kAlreadyJoined so the caller suppresses the live subscribe (IN-05).
        if ( m_sink )
        {
            m_sink( rooms );
        }
        return alreadyJoined ? JoinOutcome::kAlreadyJoined : JoinOutcome::kJoined;
    }

    std::vector<std::string> RoomSession::JoinedTopics() const
    {
        const std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
        return m_joinedTopics;
    }

    bool RoomSession::IsJoined( std::string_view roomTopic ) const
    {
        const std::string                 topic{ roomTopic };
        const std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
        return std::find( m_joinedTopics.begin(), m_joinedTopics.end(), topic ) != m_joinedTopics.end();
    }

    RoomSession::DerivedJoinResult RoomSession::RefreshDerivedJoins()
    {
        // Phase 1: snapshot the derived registry under the mutex only. The joined
        // and explicit sets are re-read under the phase-3 lock, so only the
        // derived snapshot is needed here.
        std::vector<std::string> derivedSnapshot;
        {
            const std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
            derivedSnapshot = m_derivedTopics;
        }

        // Phase 2: compute the surviving derived set and register new topics with
        // NO service mutex held (D-35). EntityStore owns the positive terms; this
        // filter owns only the leave term, keyed on the room's EFFECTIVE scope
        // (T-4.1-05).
        const std::vector<chat::RoomRecord> rooms         = m_entities.Rooms();
        const std::vector<std::string>      derivedTopics = m_entities.DerivedJoinedTopics();
        std::vector<std::string>            surviving;
        for ( const std::string &topic : derivedTopics )
        {
            const std::string effectiveScope = EffectiveScopeForRoom( rooms, RoomIdFromTopic( topic ) );
            if ( !effectiveScope.empty() && m_membership.HasExplicitLeave( effectiveScope ) )
            {
                continue; // explicitly left — not a derived join (D-02)
            }
            surviving.push_back( topic );
        }

        const TopicRegistrar     registrar = m_registrar;
        DerivedJoinResult        result;
        std::vector<std::string> registeredNow;
        for ( const std::string &topic : surviving )
        {
            if ( std::find( derivedSnapshot.begin(), derivedSnapshot.end(), topic ) != derivedSnapshot.end() )
            {
                continue; // already derived and registered
            }
            if ( !registrar.listen || !registrar.listen( topic ).has_value() )
            {
                result.failed.push_back( topic );
                continue;
            }
            if ( !registrar.broadcast || !registrar.broadcast( topic ).has_value() )
            {
                result.failed.push_back( topic );
                continue;
            }
            registeredNow.push_back( topic );
        }

        // Phase 3: commit under the mutex only.
        {
            const std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
            std::vector<std::string>          stillDerived;
            for ( const std::string &topic : surviving )
            {
                const bool wasDerived    = std::find( derivedSnapshot.begin(), derivedSnapshot.end(), topic ) !=
                                           derivedSnapshot.end();
                const bool registeredNew = std::find( registeredNow.begin(), registeredNow.end(), topic ) !=
                                           registeredNow.end();
                if ( !wasDerived && !registeredNew )
                {
                    continue; // registration failed — retried on the next refresh
                }
                stillDerived.push_back( topic );
                if ( registeredNew )
                {
                    if ( std::find( m_joinedTopics.begin(), m_joinedTopics.end(), topic ) == m_joinedTopics.end() )
                    {
                        m_joinedTopics.push_back( topic );
                    }
                    result.registered.push_back( topic );
                }
            }

            // Evict only topics that were derived in the phase-1 snapshot and are
            // no longer surviving. Re-read the CURRENT explicit set inside the
            // lock: an explicit join outranks derivation and is never revoked
            // (WR-03). Smoke topics and explicit-only joins are never touched.
            for ( const std::string &topic : derivedSnapshot )
            {
                if ( std::find( surviving.begin(), surviving.end(), topic ) != surviving.end() )
                {
                    continue;
                }
                if ( std::find( m_explicitTopics.begin(), m_explicitTopics.end(), topic ) != m_explicitTopics.end() )
                {
                    continue;
                }
                m_joinedTopics.erase( std::remove( m_joinedTopics.begin(), m_joinedTopics.end(), topic ),
                                      m_joinedTopics.end() );
            }
            m_derivedTopics = std::move( stillDerived );
        }
        return result;
    }

    std::optional<std::string> RoomSession::SendTextDenial( std::string_view roomTopic ) const
    {
        const std::string roomId = RoomIdFromTopic( roomTopic );
        if ( roomId.empty() )
        {
            return std::nullopt;
        }
        const std::vector<chat::RoomRecord> rooms          = m_entities.Rooms();
        const std::string                   effectiveScope = EffectiveScopeForRoom( rooms, roomId );
        if ( effectiveScope.empty() )
        {
            return std::nullopt; // no entity record (smoke topic) — legacy path ungated
        }
        if ( Denied( m_membership, effectiveScope, chat::ROLE_MEMBER ) )
        {
            return effectiveScope;
        }
        return std::nullopt;
    }

    std::optional<std::string> RoomSession::CreateRoomDenial( std::string_view parentSpaceId ) const
    {
        if ( parentSpaceId.empty() )
        {
            return std::nullopt; // standalone rooms are ungated
        }
        const std::string scopeId{ parentSpaceId };
        if ( Denied( m_membership, scopeId, chat::ROLE_ADMIN ) )
        {
            return scopeId;
        }
        return std::nullopt;
    }

    std::optional<std::string> RoomSession::UpdateSpaceDenial( std::string_view spaceId ) const
    {
        const std::string scopeId{ spaceId };
        if ( Denied( m_membership, scopeId, chat::ROLE_ADMIN ) )
        {
            return scopeId;
        }
        return std::nullopt;
    }
} // namespace gcs
