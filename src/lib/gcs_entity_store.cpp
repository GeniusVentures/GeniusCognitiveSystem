/**
 * @file       gcs_entity_store.cpp
 * @brief      Implementation of gcs::EntityStore — the C++-owned catalog of
 * spaces and rooms persisted as CRDT records in GlobalDB (D-01/D-02/D-03/D-04).
 * @details    EntityStore writes one serialized record proto per entity key
 * (gcs/entities/spaces/<id>, gcs/entities/rooms/<id>) and maintains the
 * gcs/index/manifest id list via a read-union-write convention (append-only
 * membership — GlobalDB has no enumeration, so the manifest is the index).
 * All storage access goes through the CoreSession Put/Get pass-throughs; the
 * store owns no I/O of its own. Deletion is tombstone-based (D-03): readers
 * skip tombstoned records, no Phase 2 write ever sets the tombstone fields.
 * @copyright  (c) 2026 GNUS.AI
 */

#include "gcs_entity_store.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <random>
#include <string_view>
#include <utility>

namespace gcs {
namespace
{
    // CRDT key prefix for space records — one serialized SpaceRecord per key.
    constexpr const char *kSpacesKeyPrefix = "gcs/entities/spaces/";
    // CRDT key prefix for room records — one serialized RoomRecord per key.
    constexpr const char *kRoomsKeyPrefix = "gcs/entities/rooms/";
    // CRDT key holding the serialized EntityManifest (the catalog index —
    // GlobalDB offers no enumeration/prefix query, D-02).
    constexpr const char *kManifestKey = "gcs/index/manifest";
    // Opaque-id prefixes (D-01) — self-describing in keys and logs.
    constexpr const char *kSpaceIdPrefix = "space-";
    constexpr const char *kRoomIdPrefix  = "room-";
    // Room chat topic prefix — the Phase 1 gcs/chat/<...> convention (D-01).
    constexpr const char *kRoomTopicPrefix = "gcs/chat/";

    /**
     * @brief Wall-clock milliseconds since the epoch.
     *
     * Same stamp as the FFI message stamp (gcs_core_ffi.cpp NextMessageId).
     *
     * @return Millisecond count.
     */
    int64_t NowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch() )
            .count();
    }

    /**
     * @brief Counts Unicode code points in a UTF-8 string.
     *
     * A code point begins at every byte that is not a 0b10xxxxxx continuation
     * byte, so the count of non-continuation bytes equals the code-point
     * count. Mirrors the Dart dialog's character-based name cap: counting raw
     * bytes instead would shrink the effective limit for every non-ASCII name
     * (a CJK character is three UTF-8 bytes) and reject names the client
     * already accepted (WR-05).
     *
     * @param[in] text The UTF-8 string to count.
     * @return The number of Unicode code points in text.
     */
    std::size_t Utf8CodePointCount( std::string_view text )
    {
        return static_cast<std::size_t>(
            std::count_if( text.begin(), text.end(),
                           []( unsigned char byte ) { return ( byte & 0xC0 ) != 0x80; } ) );
    }

    /**
     * @brief Appends an entity id to the manifest (read-union-write, D-02).
     *
     * Reads the manifest key; a failed Get means the key is absent (empty
     * manifest — GcsGlobalDb::Get conflates missing with failed) and
     * unparseable bytes are treated the same: the union write heals the key on
     * the Put back. Idempotent — an id already listed is not appended twice.
     *
     * @param[in] session   Session to read/write through.
     * @param[in] isSpaceId true for the space_id list, false for room_id.
     * @param[in] id        Entity id to append.
     * @return outcome::success on a persisted manifest; propagated Error from
     *         the manifest Put otherwise.
     */
    outcome::result<void> AppendToManifest( CoreSession &session, bool isSpaceId,
                                            const std::string &id )
    {
        gcs::chat::EntityManifest manifest;
        auto                     getResult = session.Get( kManifestKey );
        if ( getResult.has_value() )
        {
            if ( !manifest.ParseFromString( getResult.value() ) )
            {
                spdlog::debug( "gcs_entity_store: manifest bytes unparseable — "
                               "treating as empty (appending '{}')",
                               id );
                manifest.Clear();
            }
        }
        else
        {
            spdlog::debug( "gcs_entity_store: manifest key absent — starting an "
                           "empty manifest (appending '{}')",
                           id );
        }
        const auto &ids = isSpaceId ? manifest.space_id() : manifest.room_id();
        if ( std::find( ids.begin(), ids.end(), id ) == ids.end() )
        {
            if ( isSpaceId )
            {
                manifest.add_space_id( id );
            }
            else
            {
                manifest.add_room_id( id );
            }
        }
        return session.Put( kManifestKey, manifest.SerializeAsString() );
    }
} // namespace

EntityStore::EntityStore( CoreSession &session, std::string localAddress )
    : m_session( session ), m_localAddress( std::move( localAddress ) )
{
}

bool EntityStore::IsNameTooLong( std::string_view name )
{
    return Utf8CodePointCount( name ) > kMaxEntityNameLength;
}

std::string EntityStore::NextEntityId( const char *prefix )
{
    static const std::string seed = [] {
        const int64_t      nowMs        = NowMs();
        std::random_device randomDevice;
        return std::to_string( nowMs ) + "-" + std::to_string( randomDevice() );
    }();
    static std::atomic<uint64_t> sequence{ 0 };
    return std::string( prefix ) + seed + "-" + std::to_string( sequence.fetch_add( 1 ) );
}

outcome::result<void> EntityStore::LoadFromStore()
{
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_spaces.clear();
        m_rooms.clear();
    }

    auto manifestBytes = m_session.Get( kManifestKey );
    if ( !manifestBytes.has_value() )
    {
        // Missing manifest key = empty catalog (GcsGlobalDb::Get conflates
        // missing with failed — never an error on first launch, Pitfall 2).
        spdlog::debug( "gcs_entity_store: manifest key absent — empty catalog" );
        return outcome::success();
    }
    gcs::chat::EntityManifest manifest;
    if ( !manifest.ParseFromString( manifestBytes.value() ) )
    {
        spdlog::warn( "gcs_entity_store: manifest bytes unparseable — treating "
                      "as an empty catalog" );
        return outcome::success();
    }

    for ( const std::string &spaceId : manifest.space_id() )
    {
        auto recordBytes = m_session.Get( std::string( kSpacesKeyPrefix ) + spaceId );
        if ( !recordBytes.has_value() )
        {
            spdlog::warn( "gcs_entity_store: skipping space '{}' — record read "
                          "failed",
                          spaceId );
            continue;
        }
        gcs::chat::SpaceRecord record;
        if ( !record.ParseFromString( recordBytes.value() ) )
        {
            spdlog::warn( "gcs_entity_store: skipping space '{}' — record bytes "
                          "unparseable",
                          spaceId );
            continue;
        }
        // Tombstoned records stay in the map (hidden by Spaces()) so
        // IsValidParentSpace() keeps returning false for them (D-03).
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_spaces.emplace( record.id(), record );
    }

    for ( const std::string &roomId : manifest.room_id() )
    {
        auto recordBytes = m_session.Get( std::string( kRoomsKeyPrefix ) + roomId );
        if ( !recordBytes.has_value() )
        {
            spdlog::warn( "gcs_entity_store: skipping room '{}' — record read "
                          "failed",
                          roomId );
            continue;
        }
        gcs::chat::RoomRecord record;
        if ( !record.ParseFromString( recordBytes.value() ) )
        {
            spdlog::warn( "gcs_entity_store: skipping room '{}' — record bytes "
                          "unparseable",
                          roomId );
            continue;
        }
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_rooms.emplace( record.id(), record );
    }
    return outcome::success();
}

outcome::result<SpaceRecord> EntityStore::CreateSpace( const std::string &name,
                                                       bool               isPublic,
                                                       bool               autoJoinRooms,
                                                       bool               membersCanInvite )
{
    SpaceRecord record;
    const std::string id = NextEntityId( kSpaceIdPrefix );
    const int64_t      nowMs = NowMs();
    record.set_id( id );
    record.set_name( name );
    record.set_is_public( isPublic );
    record.set_auto_join_rooms( autoJoinRooms );
    record.set_creator( m_localAddress );              // D-03 Super Admin identity
    record.set_members_can_invite( membersCanInvite ); // MEMB-05 invite gate
    record.set_created_at_ms( nowMs );
    record.set_updated_at_ms( nowMs );
    record.set_deleted( false );          // D-03: tombstone fields present from
    record.set_deleted_at_ms( 0 );        // creation, set by no Phase 2 command

    // Manifest first, then the record (WR-02): a failed record Put leaves a
    // manifest id LoadFromStore skips gracefully ("record read failed"),
    // never unreachable orphan record bytes the manifest-less order left
    // behind (GlobalDB has no enumeration, so the manifest is the only index).
    // AppendToManifest is intentionally outside m_catalogMutex: entity
    // creation is already serialized by the FFI's g_mutex.
    auto manifestResult = AppendToManifest( m_session, true, id );
    if ( !manifestResult.has_value() )
    {
        return manifestResult.error();
    }
    auto putResult = m_session.Put( std::string( kSpacesKeyPrefix ) + id,
                                    record.SerializeAsString() );
    if ( !putResult.has_value() )
    {
        return putResult.error();
    }
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_spaces.emplace( id, record );
    }
    return record;
}

outcome::result<RoomRecord> EntityStore::CreateRoom( const std::string &name,
                                                     const std::string &parentSpaceId,
                                                     bool               membersCanInvite )
{
    if ( !parentSpaceId.empty() && !IsValidParentSpace( parentSpaceId ) )
    {
        spdlog::warn( "gcs_entity_store: create_room rejected — parent space "
                      "'{}' not found or deleted",
                      parentSpaceId );
        // The Error domain carries no NotFound code (Pitfall 2 — none added
        // this phase); GcsDbError doubles as the generic store rejection.
        return outcome::failure( sgns::gcs::Error::GcsDbError );
    }

    RoomRecord record;
    const std::string id = NextEntityId( kRoomIdPrefix );
    const int64_t      nowMs = NowMs();
    record.set_id( id );
    record.set_name( name );
    record.set_parent_space_id( parentSpaceId );       // empty = standalone (D-01)
    record.set_members_can_invite( membersCanInvite ); // MEMB-05 invite gate
    // D-02a (user decision 2026-11-03): every room records its creator — a
    // standalone room is its own Super Admin scope (P2), and a nested room's
    // creator derives a join to their own room regardless of the parent's
    // autoJoinRooms flag. Rooms created before D-02a carry an empty creator
    // and never match the creator term.
    record.set_creator( m_localAddress );
    record.set_created_at_ms( nowMs );
    record.set_updated_at_ms( nowMs );
    record.set_deleted( false );          // D-03: tombstone fields present from
    record.set_deleted_at_ms( 0 );        // creation, set by no Phase 2 command

    // Manifest first, then the record (WR-02 — same rationale as CreateSpace:
    // a failed record Put degrades to a skipped manifest id on reload, never
    // an unreachable orphan record). AppendToManifest is intentionally
    // outside m_catalogMutex (already serialized by the FFI's g_mutex).
    auto manifestResult = AppendToManifest( m_session, false, id );
    if ( !manifestResult.has_value() )
    {
        return manifestResult.error();
    }
    auto putResult = m_session.Put( std::string( kRoomsKeyPrefix ) + id,
                                    record.SerializeAsString() );
    if ( !putResult.has_value() )
    {
        return putResult.error();
    }
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_rooms.emplace( id, record );
    }
    return record;
}

outcome::result<SpaceRecord> EntityStore::UpdateSpace( const SpaceRecord &desired )
{
    // Phase 1: copy the immutable authority fields out under the catalog lock.
    // Only scalars/values leave the locked scope — no iterator survives into
    // the unlocked Put below.
    bool        found             = false;
    int64_t     createdAtMs       = 0;
    bool        storedDeleted     = false;
    int64_t     storedDeletedAtMs = 0;
    std::string storedCreator;
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        const auto                  existingIt = m_spaces.find( desired.id() );
        if ( existingIt != m_spaces.end() && !existingIt->second.deleted() )
        {
            found             = true;
            createdAtMs       = existingIt->second.created_at_ms();
            storedDeleted     = existingIt->second.deleted();
            storedDeletedAtMs = existingIt->second.deleted_at_ms();
            storedCreator     = existingIt->second.creator();
        }
    }
    if ( !found )
    {
        spdlog::warn( "gcs_entity_store: update_space rejected — space '{}' not "
                      "found or deleted",
                      desired.id() );
        return outcome::failure( sgns::gcs::Error::GcsDbError );
    }

    // Full-state rewrite (per-key LWW replaces the whole value) — but the
    // immutable authority fields stay stamped by C++: the caller's desired
    // record may carry only id/name/is_public/auto_join_rooms, so created_at_ms,
    // the tombstone state, and the creator (D-03 — a client command can never
    // blank or overwrite the Super Admin) are preserved from the stored record.
    // members_can_invite is NOT preserved — it is desired state, applied as-is.
    SpaceRecord updated = desired;
    updated.set_created_at_ms( createdAtMs );
    updated.set_deleted( storedDeleted );
    updated.set_deleted_at_ms( storedDeletedAtMs );
    updated.set_creator( storedCreator );
    updated.set_updated_at_ms( NowMs() );

    // Phase 2: the blocking Put stays outside the catalog lock (T-04-08-02 —
    // holding it here would invert the FFI/DagWorker lock order).
    auto putResult = m_session.Put( std::string( kSpacesKeyPrefix ) + updated.id(),
                                    updated.SerializeAsString() );
    if ( !putResult.has_value() )
    {
        return putResult.error();
    }
    // Phase 3: publish the stored state to the in-memory catalog.
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_spaces[updated.id()] = updated;
    }
    return updated;
}

outcome::result<void> EntityStore::ApplySpaceState( const SpaceRecord &record )
{
    // Phase 1: the blocking Put stays outside the catalog lock (T-04-14-01 —
    // holding it here would invert the FFI/DagWorker lock order). Full-state
    // write of the caller's amended record — no immutable preservation and no
    // timestamp restamp: the session is authoritative.
    auto putResult = m_session.Put( std::string( kSpacesKeyPrefix ) + record.id(),
                                    record.SerializeAsString() );
    if ( !putResult.has_value() )
    {
        return putResult.error();
    }
    // Phase 2: publish the exact stored state. Assignment (not emplace) inserts
    // when absent and replaces when present; tombstoned records stay in the map
    // so IsValidParentSpace()/DerivedJoinedTopics() keep excluding them.
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_spaces[record.id()] = record;
    }
    return outcome::success();
}

outcome::result<void> EntityStore::ApplyRoomState( const RoomRecord &record )
{
    // Room twin of ApplySpaceState(): Put outside the catalog lock
    // (T-04-14-01), then publish the exact stored state under it.
    auto putResult = m_session.Put( std::string( kRoomsKeyPrefix ) + record.id(),
                                    record.SerializeAsString() );
    if ( !putResult.has_value() )
    {
        return putResult.error();
    }
    {
        std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
        m_rooms[record.id()] = record;
    }
    return outcome::success();
}

std::vector<SpaceRecord> EntityStore::Spaces() const
{
    std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
    std::vector<SpaceRecord>    spaces;
    for ( const auto &entry : m_spaces )
    {
        if ( !entry.second.deleted() )
        {
            spaces.push_back( entry.second );
        }
    }
    return spaces;
}

std::vector<RoomRecord> EntityStore::Rooms() const
{
    std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
    std::vector<RoomRecord>     rooms;
    for ( const auto &entry : m_rooms )
    {
        if ( !entry.second.deleted() )
        {
            rooms.push_back( entry.second );
        }
    }
    return rooms;
}

std::vector<std::string> EntityStore::DerivedJoinedTopics() const
{
    // Lock once and iterate m_rooms directly: calling the now-locking Rooms()
    // here would recursively acquire m_catalogMutex (non-recursive) and
    // deadlock. The room-level deleted() skip is re-applied below because the
    // filtering Rooms() call is gone.
    std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
    std::vector<std::string>    topics;
    for ( const auto &entry : m_rooms )
    {
        if ( entry.second.deleted() )
        {
            continue; // tombstoned room — Rooms() supplied this skip before
        }
        const RoomRecord &room = entry.second;
        // D-02a creator term (user decision 2026-11-03): a room's creator is
        // joined to their own room regardless of the parent's autoJoinRooms.
        // Empty identities never match — a legacy room (creator never stamped)
        // or an unconfigured store derives nothing from this arm.
        const bool ownRoom =
            !m_localAddress.empty() && room.creator() == m_localAddress;
        if ( room.parent_space_id().empty() )
        {
            // Standalone rooms join via the creator term only (D-04/D-02a).
            if ( !ownRoom )
            {
                continue;
            }
        }
        else
        {
            const auto parentIt = m_spaces.find( room.parent_space_id() );
            if ( parentIt == m_spaces.end() || parentIt->second.deleted() )
            {
                continue; // orphaned or tombstoned parent — never derived, not
                          // even for the creator (deletion beats D-02a)
            }
            if ( !ownRoom && !parentIt->second.auto_join_rooms() )
            {
                continue; // auto-join disabled and not the creator
            }
        }
        topics.push_back( std::string( kRoomTopicPrefix ) + room.id() );
    }
    return topics;
}

bool EntityStore::IsValidParentSpace( const std::string &id ) const
{
    std::lock_guard<std::mutex> catalogLock( m_catalogMutex );
    const auto                  it = m_spaces.find( id );
    return it != m_spaces.end() && !it->second.deleted();
}

} // namespace gcs
