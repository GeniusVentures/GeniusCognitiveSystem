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
        m_session( session ),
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
            std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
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
        std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
        return m_joinedTopics;
    }

    bool RoomSession::IsJoined( std::string_view roomTopic ) const
    {
        const std::string           topic{ roomTopic };
        std::lock_guard<std::mutex> topicsLock( m_topicsMutex );
        return std::find( m_joinedTopics.begin(), m_joinedTopics.end(), topic ) != m_joinedTopics.end();
    }
} // namespace gcs
