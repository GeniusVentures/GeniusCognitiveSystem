/**
 * @file       gcs_entity_store.hpp
 * @brief      GCS entity store — the C++-owned catalog of spaces and rooms
 * persisted as CRDT records in GlobalDB (Phase 2, D-01/D-02/D-03/D-04).
 * @details    EntityStore composes over CoreSession's Put/Get pass-throughs:
 * per-entity record keys (gcs/entities/spaces/<id>, gcs/entities/rooms/<id>)
 * each hold one serialized entity record, and a manifest key
 * (gcs/index/manifest) lists the known entity ids (GlobalDB offers no
 * enumeration, so the manifest is the catalog index — D-02). Entity ids are
 * opaque and C++-minted (D-01); deletion is tombstone-based (the deleted flag,
 * never key removal — D-03) and readers skip tombstoned records; joined rooms
 * are derived state recomputed over the catalog (D-04) — never emitted ops.
 * @copyright  (c) 2026 GNUS.AI
 */

#ifndef GCS_ENTITY_STORE_HPP
#define GCS_ENTITY_STORE_HPP

#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "gcs_core.hpp"                 // CoreSession Put/Get pass-throughs
#include "gcs_storage/common/error.hpp" // sgns::gcs::Error (no NotFound code — Pitfall 2)
#include "proto/gcs_chat.pb.h"          // SpaceRecord / RoomRecord / EntityManifest

namespace gcs {

// The wire record protos live in gcs::chat (proto package); the store's public
// signatures use them unqualified.
using chat::SpaceRecord;
using chat::RoomRecord;

/**
 * @brief Catalog of spaces and rooms persisted as CRDT entity records.
 *
 * The constructor stores the session reference only (deferred registration
 * idiom — no I/O). Mutators read-union-write the manifest first, then write
 * the record key — a failed record write degrades to a manifest id that
 * LoadFromStore skips gracefully, never unreachable orphan record bytes.
 * Call LoadFromStore() after session Initialize() to replay the
 * persisted catalog into memory (missing manifest = empty catalog, never an
 * error). Copy and move are deleted: the store borrows the session by
 * reference for its whole lifetime.
 */
class EntityStore {
public:
  /**
   * @brief Construct the store over a live session, storing the reference only.
   *
   * Performs no I/O and no fallible work (deferred registration idiom).
   *
   * @param[in] session      The owning session; must outlive this store.
   * @param[in] localAddress Local wallet address stamped into `creator` on every
   *                         new space and room (the D-03 authority; rooms
   *                         unconditionally per D-02a, 2026-11-03); empty = the
   *                         legacy pre-membership path (and the D-02a creator
   *                         term never matches an empty identity).
   */
  explicit EntityStore(CoreSession &session, std::string localAddress = {});

  EntityStore(const EntityStore &) = delete;
  EntityStore &operator=(const EntityStore &) = delete;

  /**
   * @brief Replay the persisted catalog into memory (startup, D-02).
   *
   * Reads the manifest, then Gets each listed record (N+1 reads). A missing
   * manifest key means an empty catalog (GcsGlobalDb::Get conflates missing
   * with failed — success is returned, never an error). A record whose Get
   * fails or whose bytes fail to parse is skipped with a warning — hostile or
   * corrupt bytes never abort startup (T-02-01). Tombstoned records are KEPT
   * in memory so IsValidParentSpace() returns false for them.
   *
   * @return outcome::success once the catalog is loaded (an absent or
   *         unparseable manifest is an empty catalog, never an error).
   */
  outcome::result<void> LoadFromStore();

  /**
   * @brief Create a space: mint an opaque id, persist the record + manifest.
   *
   * C++ stamps id, timestamps, and the tombstone fields (D-01/D-27 — the
   * authority fields never come from Dart).
   *
   * @param[in] name             Display name (mutable metadata, not identity).
   * @param[in] isPublic         Public/private display flag.
   * @param[in] autoJoinRooms    D-04 derived-join source of truth.
   * @param[in] membersCanInvite MEMB-05 invite gate; false = members cannot
   *                             invite (default matches the "if enabled" wording).
   * @return outcome::success with the stored SpaceRecord; propagated Error on
   *         a failed record/manifest write.
   */
  outcome::result<SpaceRecord> CreateSpace(const std::string &name,
                                           bool isPublic, bool autoJoinRooms,
                                           bool membersCanInvite = false);

  /**
   * @brief Create a room: mint an opaque id, persist the record + manifest.
   *
   * An empty parentSpaceId creates a standalone room (D-01 unified room
   * model). A non-empty parentSpaceId must reference a known, non-tombstoned
   * space — otherwise the call is rejected without writing anything.
   *
   * Every room stamps `creator` from the injected address (D-02a, 2026-11-03):
   * the creator derives a join to their own room regardless of the parent's
   * autoJoinRooms flag. Rooms created before D-02a carry an empty creator and
   * never match the creator term in DerivedJoinedTopics().
   *
   * @param[in] name             Display name (mutable metadata, not identity).
   * @param[in] parentSpaceId    Parent space id; empty = standalone.
   * @param[in] membersCanInvite MEMB-05 creation-time invite gate; false by
   *                             default.
   * @return outcome::success with the stored RoomRecord; Error on an unknown
   *         parent or a failed record/manifest write.
   */
  outcome::result<RoomRecord> CreateRoom(const std::string &name,
                                         const std::string &parentSpaceId,
                                         bool membersCanInvite = false);

  /**
   * @brief Overwrite a space record with the full desired state (CORE-03).
   *
   * Per-key last-writer-wins replaces the whole value, so the desired record
   * is a full state, never a patch. The immutable fields (id, created_at_ms,
   * tombstone state) are preserved from the stored record; updated_at_ms is
   * re-stamped.
   *
   * @param[in] desired Full desired space state (id must exist and be alive).
   * @return outcome::success with the stored record; Error if the id is
   *         unknown or tombstoned, or the write failed.
   */
  outcome::result<SpaceRecord> UpdateSpace(const SpaceRecord &desired);

  /**
   * @brief Persist a caller-amended space record and publish it to the catalog.
   *
   * A full-state write of a record the caller already read and amended: the
   * record is stored exactly as supplied — created_at_ms, creator, the
   * tombstone fields, and updated_at_ms are NOT re-stamped or preserved from
   * the catalog (unlike UpdateSpace). The session is authoritative and the
   * catalog must mirror what was just written; an id absent from the catalog
   * is inserted (it covers a record a concurrent LoadFromStore has not yet
   * replayed). A tombstoned record is accepted and KEPT in the map so
   * IsValidParentSpace() and DerivedJoinedTopics() keep excluding it.
   *
   * The blocking CoreSession Put happens OUTSIDE m_catalogMutex
   * (T-04-14-01 lock-order): holding the catalog lock across a Put would
   * invert the established FFI/DagWorker lock order. This mutator is the only
   * sanctioned path for destructive entity-state writes
   * (Membership::DeleteScope / Membership::Approve).
   *
   * @param[in] record Full space state already amended by the caller.
   * @return outcome::success once the record is persisted and catalogued;
   *         the propagated Error when the write fails (the catalog is
   *         unchanged).
   */
  outcome::result<void> ApplySpaceState(const SpaceRecord &record);

  /**
   * @brief Persist a caller-amended room record and publish it to the catalog.
   *
   * Room twin of ApplySpaceState(): full-state persist of a caller-amended
   * record, catalog published on success, and the blocking Put never held
   * under m_catalogMutex (T-04-14-01 lock-order). A tombstoned record is
   * accepted and kept in the map so Rooms() and DerivedJoinedTopics() keep
   * excluding it. This mutator is the only sanctioned path for destructive
   * room-state writes (Membership::DeleteScope / Membership::Approve).
   *
   * @param[in] record Full room state already amended by the caller.
   * @return outcome::success once the record is persisted and catalogued;
   *         the propagated Error when the write fails (the catalog is
   *         unchanged).
   */
  outcome::result<void> ApplyRoomState(const RoomRecord &record);

  /**
   * @brief All non-tombstoned spaces in id order.
   *
   * @return Id-sorted SpaceRecord list (std::map order).
   */
  std::vector<SpaceRecord> Spaces() const;

  /**
   * @brief All non-tombstoned rooms in id order.
   *
   * @return Id-sorted RoomRecord list (std::map order).
   */
  std::vector<RoomRecord> Rooms() const;

  /**
   * @brief Derived joined-room topics (D-04 — pure recomputation).
   *
   * joined(room) = (room.creator == self || parentSpace.autoJoinRooms) — the
   * D-02a creator term (2026-11-03) applies to standalone rooms (their only
   * join arm) and to nested rooms regardless of the parent's autoJoinRooms.
   * A nested room whose parent is missing or tombstoned is never derived,
   * not even for its creator (deletion beats D-02a). An empty local identity
   * never matches the creator term. Never emits ops; retroactive by
   * construction (re-evaluated on every call).
   *
   * @return Topic strings in id-sorted room order.
   */
  std::vector<std::string> DerivedJoinedTopics() const;

  /**
   * @brief Whether the id references a known, non-tombstoned space.
   *
   * @param[in] id Candidate parent space id.
   * @return true if the space exists and is not deleted.
   */
  bool IsValidParentSpace(const std::string &id) const;

  /**
   * @brief Maximum entity display-name length in Unicode code points (WR-05).
   *
   * The cap counts code points, not bytes, matching the Dart dialog's
   * character-based name limit so a non-ASCII name keeps the same effective
   * cap on both sides of the boundary. Counting raw UTF-8 bytes would shrink
   * the limit (a CJK character is three bytes) and reject names the client
   * accepted.
   */
  static constexpr std::size_t kMaxEntityNameLength = 64;

  /**
   * @brief Whether a display name exceeds the code-point name cap (WR-05).
   *
   * The ONE name-length predicate: adapters and callers delegate here rather
   * than recounting UTF-8 bytes independently.
   *
   * @param[in] name Candidate display name (UTF-8).
   * @return true when the name carries more than kMaxEntityNameLength code
   *         points.
   */
  static bool IsNameTooLong(std::string_view name);

private:
  /**
   * @brief Builds the next process-unique entity id (D-01 authority stamp).
   *
   * The CRDT store persists across process launches while a bare per-process
   * counter restarts at zero every launch — ids stamped as prefix + counter
   * alone revisit a prior session's key space and silently overwrite its
   * records under last-writer-wins (CR-01). The id therefore carries a
   * per-process seed — wall-clock milliseconds plus a std::random_device
   * token — followed by the in-process counter.
   *
   * @param[in] prefix Id prefix ("space-" / "room-").
   * @return prefix + "<wallclock-ms>-<random-token>-<seq>".
   */
  static std::string NextEntityId(const char *prefix);

  CoreSession &m_session; ///< Borrowed session (Put/Get pass-throughs)

  std::string m_localAddress; ///< Wallet address stamped into `creator` (D-03)

  /**
   * @brief Guards m_spaces and m_rooms only (catalog synchronization).
   *
   * NEVER held across a CoreSession Put/Get: the FFI holds g_mutex across
   * entity Puts and the CRDT DagWorker heal lambda takes g_mutex, so nesting a
   * store call under this mutex would invert the established lock order.
   * `mutable` because the read accessors are const.
   */
  mutable std::mutex m_catalogMutex;

  std::map<std::string, SpaceRecord>
      m_spaces; ///< Known spaces by id (tombstoned records kept)
  std::map<std::string, RoomRecord>
      m_rooms; ///< Known rooms by id (tombstoned records kept)
};

} // namespace gcs

#endif // GCS_ENTITY_STORE_HPP
