# A1 — Room & Membership Ownership Audit

**Domain:** Room/membership rule ownership — re-adjudication of CR-01, CR-02, WR-01..05 (+ IN-01..05 status) against pinned source; domain ownership map.
**Date:** 2026-12-04
**Executing agent:** Claude (gsd phase researcher, GSD quick-task executor) on glm-5.3
**Read-only posture:** held throughout — source inspected via `git show`/`git grep`/clean-tree reads only; no builds, no test runs, no writes outside this file.

## Pre-flight (verbatim)

```
$ git rev-parse HEAD
26077d069443afc78d04941a445cba78639ce3a6

$ git submodule status GNUS-NEO-SWARM src/app/scaffold
 b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3 GNUS-NEO-SWARM (heads/gsd/quick-remove-gqhsm)
 8ada743fbb61aecf727dbb78acc9cf29cbc54ff5 src/app/scaffold (v1.1-225-g8ada743)

$ git status --porcelain -- src/ test/ CMakeLists.txt cmake/ docs/ .github/ GNUS-NEO-SWARM gendoc.yml gendoc-template wrangler-ask.toml llms-meta.json .gitmodules .clang-format .clang-tidy
(no output — gate clean)

$ git submodule status | grep -c '^+'
0
```

HEAD equals the pinned GCS HEAD `26077d0` and all source pathspecs are clean, so
working-tree reads equal the pin; every line number below was read at that content.
Baseline comparisons use `git show c56bc17:<path>`; attribution uses
`git diff 42c2140..26077d0 -- src/ test/` (develop-diff stat re-confirmed:
17 files, +1798/−361, incl. `src/lib/gcs_room_session.cpp` new +368,
`src/ffi/gcs_core_ffi.cpp` +147/−328 net-of-context, `test/test_gcs_room_session.cpp` new +700).

## Pins used

| Pin | Value | Used for |
|---|---|---|
| GCS HEAD | `26077d069443afc78d04941a445cba78639ce3a6` | all current-state citations |
| origin/develop | `42c214099e472351573d0d9b13db3707b1f8bc7d` | develop-diff attribution base |
| Phase 04.1 behavior baseline | `c56bc17295f0acda97d4997c30818dcacb9d9f5c` | inherited-vs-new attribution |

Attribution vocabulary: **04.1 develop-diff** (introduced/reshaped by `42c2140..26077d0`),
**inherited-at-c56bc17** (byte-equivalent behavior present at baseline),
**pre-existing-unattributed** (present at baseline, not touched by the diff).

---

## Findings ledger

Verdicts: CONFIRMED (finding still holds at 26077d0 with fresh evidence) / REFUTED / CHANGED.
All seven CR/WR findings **CONFIRMED**; zero REFUTED; one (WR-04) re-sharpened with a
partial-improvement note. Line drift since the 2026-11-30 review: none — every cited
line number re-located at the identical offset.

### CR-01 — Permission gate fails open when the roster scan errors — **CONFIRMED** (severity: Blocker)

| Field | Value |
|---|---|
| Claim | `Denied()` treats a failed `MembersFor()` scan identically to an empty roster, so send/create/update denials silently vanish while the store scan is failing — a Guest-tier local identity can send text, create nested rooms, and update space config. |
| Evidence (current) | GCS@26077d0 `src/lib/gcs_room_session.cpp:81-89` — `const auto members = membership.MembersFor( scopeId ); if ( !members.has_value() \|\| members.value().member_size() == 0 ) { return false; }` — the `\|\|` conflates error with empty and returns *not denied*. `MembersFor` propagates the scan error: GCS@26077d0 `src/lib/gcs_membership.cpp:1054-1062` (`if ( !scanResult.has_value() ) { return scanResult.error(); }`). Denial consumers of the seam: `SendTextDenial` (`gcs_room_session.cpp:338`), `CreateRoomDenial` (`:352`), `UpdateSpaceDenial` (`:362`). |
| Fail-closed precedent | GCS@26077d0 `src/lib/gcs_membership.cpp:872-886` — `AdminCount` on the same `QueryKeyValues` seam: comment `:876-878` "Fail closed (CR-05): … a failed scan must abort the destructive op — reading it as zero admins would take the immediate-destructive branch"; failure returns `GcsDbError` at `:881-886`. Same seam, opposite posture, now both inside `src/lib`. |
| Attribution | **inherited-at-c56bc17** behavior + **04.1 develop-diff** code location. Baseline adapter `ScopeHasRoster`, GCS@c56bc17 `src/ffi/gcs_core_ffi.cpp:752-756`: `return members.has_value() && members.value().member_size() > 0;` — identical error↔empty conflation. The 04.1 diff moved the expression into the rule owner (`gcs_room_session.cpp` is new in the develop-diff, +368 lines) without changing its failure posture; `AdminCount`'s fail-closed standard already existed at baseline (GCS@c56bc17 `src/lib/gcs_membership.cpp:872`). |
| Smallest correction | In `Denied()` (gcs_room_session.cpp:84): split the conditions — `!members.has_value()` → deny (return `true`, mirroring AdminCount CR-05) or surface `GcsDbError` to the arm; keep `member_size() == 0` → ungated. Review's proposed diff is a 3-line change at `:84-87`. |
| Regression proof required | Lib-level: inject a Membership whose `MembersFor` errors; assert `SendTextDenial`/`CreateRoomDenial`/`UpdateSpaceDenial` deny (or the arm maps `GCS_ERROR_GENERIC`) — extends `test/test_gcs_room_session.cpp` (exists, 700 lines, 12 cases at 26077d0 per develop-diff stat). Wire-visible only if the error string changes — it need not (return the existing denial path). |
| Blocked integration | None wire-visible if fail-closed maps onto existing denial strings; if the owner chooses `GCS_ERROR_GENERIC` surfacing instead, the frozen-string set is touched → owner gate. |

### CR-02 — `leave`/`delete_scope` never recompute derived joins — **CONFIRMED** (severity: Blocker)

| Field | Value |
|---|---|
| Claim | `ApplyDerivedJoins` runs only from `gcs_init`, `kCreateRoom`, `kUpdateSpace`; the `kLeave` and `kDeleteScope` arms write the leave/tombstone but never recompute the joined-room projection, so a member who leaves a space stays joined to (and can still write into) its auto-joined rooms. |
| Evidence (current) — call-site census | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp` — `ApplyDerivedJoins` defined `:693-709`; invoked at exactly three sites: `:1134` (inside `gcs_init`, after the entity load per comment `:995`), `:1468` (inside `kCreateRoom`, case at `:1379`), `:1517` (inside `kUpdateSpace`, case at `:1473`). `grep -n "ApplyDerivedJoins"` over the file returns no other call sites. |
| Evidence — kLeave arm | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:1639-1665` — `membership->Leave( scopeId )` at `:1653` (under in-flight accounting `:1651-1656`), then `PostToDart( BuildMemberListEvent( scopeId ) )` at `:1663`, `return GCS_OK` at `:1664`. **No `ApplyDerivedJoins`, no `BuildRoomListEvent`.** |
| Evidence — kDeleteScope arm | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:1666-1691` — `membership->DeleteScope( scopeId )` at `:1679`, then SpaceTree+MemberList pushes at `:1688-1689`. **No recompute, no RoomList push.** |
| Evidence — consequence chain | (1) Stale projection: registry mutated only by `RefreshDerivedJoins` (GCS@26077d0 `src/lib/gcs_room_session.cpp:228-323`). (2) Receive path ungated: see WR-05. (3) Send still succeeds: `kSendText` checks `g_roomSession->IsJoined(...)` at GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:1279` (passes — registry stale) and `SendTextDenial` at `:1294` → `LocalRoleFor` (GCS@26077d0 `src/lib/gcs_membership.cpp:1109-1117`) returns the stored role without consulting `explicit_leave`; the leave term is read **only** by `HasExplicitLeave` (`gcs_membership.cpp:1119-1127`), whose sole consumer is `RefreshDerivedJoins` at `src/lib/gcs_room_session.cpp:249`. Delete-twist: `SendTextDenial` returns `nullopt` when the room has no live entity record (GCS@26077d0 `src/lib/gcs_room_session.cpp:332-337`), and `Rooms()` filters deleted rooms (GCS@26077d0 `src/lib/gcs_entity_store.cpp:431-443`) — sends into a deleted scope's still-joined rooms become ungated. |
| Attribution | **inherited-at-c56bc17**. Baseline `RefreshDerivedJoins( lock )` call sites: GCS@c56bc17 `src/ffi/gcs_core_ffi.cpp:1290` (init), `:1650` (kCreateRoom, case `:1561`), `:1698` (kUpdateSpace, case `:1655`) — none in `kLeave` (case `:1820`) or `kDeleteScope` (case `:1847`). 04.1 preserved the exact call-site set verbatim (same three arms) while renaming the helper into `ApplyDerivedJoins` delegating to the new service. |
| Smallest correction | Two 1-line insertions + one push per arm, exactly as the review drafted: after a successful `Leave`/`DeleteScope` and before the pushes, `ApplyDerivedJoins( lock );` and add `PostToDart( BuildRoomListEvent() );` — mirrors the `kUpdateSpace` shape at `:1517-1520`. |
| Regression proof required | Adapter-level: kLeave on a space with autoJoinRooms → assert a RoomList event excluding the derived rooms follows, and a subsequent `send_text` to those rooms returns `GCS_ERROR_INVALID_ARGUMENT` (not-joined). **Cannot run today** — the rewired adapter binary has zero executed runtime evidence (4.1-VERIFICATION why_human; A5 adjudicates the baseline). Lib-level proxy exists: `RefreshDerivedJoins` eviction covered by `test/test_gcs_room_session.cpp` Test 8 (manual-refresh shape only — that is precisely the reachability gap). |
| Blocked integration | RoomList push ORDER after kLeave/kDeleteScope is a Dart-visible event-sequence change → owner gate before shipping (the review's insertion places RoomList after MemberList; `kUpdateSpace` pushes SpaceTree→RoomList after the recompute at `:1517-1520` — match that precedent). |

### WR-01 — `RefreshDerivedJoins` snapshot/commit not self-serializing — **CONFIRMED** (severity: Warning)

| Field | Value |
|---|---|
| Claim | The three-phase recompute (snapshot `m_derivedTopics` → compute/register unlocked → commit under `m_topicsMutex`) is sound only because production callers hold the FFI's `g_mutex`; the class presents itself as internally synchronized, and concurrent refreshes (or a `JoinTopic` racing a refresh) can desync `m_derivedTopics` from `m_joinedTopics` or mis-report `result.registered`. |
| Evidence (current) | GCS@26077d0 `src/lib/gcs_room_session.cpp:228-323` — phase 1 snapshot `:233-237`, unlocked compute/register `:243-276`, phase-3 commit `:279-321` (survivor walk `:282-301` keyed on `wasDerived`/`registeredNew`; eviction `:307-319`). Mutex contract: `src/lib/gcs_room_session.hpp:289-297` — "`m_topicsMutex` guards `m_joinedTopics`, `m_derivedTopics`, and `m_explicitTopics` only". The misleading contract claim: GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:85-86` — "Guarded by `g_mutex` for installation and eviction only; **the service serializes its own registry**." Phase-3 does not re-add a surviving derived topic missing from `m_joinedTopics` (the `registeredNew`-gated add at `:293-299` is the only projection write for survivors). |
| Attribution | **04.1 develop-diff** (new code shape). At baseline the recompute was adapter-local and unconditionally under `g_mutex` (GCS@c56bc17 `src/ffi/gcs_core_ffi.cpp:799`, doc `:792-794` "Callers hold `g_mutex` via lock"), so the self-serialization ambiguity did not exist; the class version introduced it. |
| Smallest correction | Either (a) heal inside phase 3: for each surviving topic also ensure presence in `m_joinedTopics` (review's 4-line patch), or (b) fix the contract text at `gcs_room_session.hpp` (RefreshDerivedJoins doc, `:220-231`) + the FFI comment `:85-86` to state external serialization is required. (a) is behavior-preserving for all serialized callers and closes the race; (b) is documentation-only. |
| Regression proof required | Lib-level concurrency test (two threads refreshing with interleaved registrar fakes) — new territory; at minimum a serialized-equivalence test asserting projection == derived ∪ explicit after refresh. |
| Blocked integration | None (internal consistency; no wire change). |

### WR-02 — Exit-path teardown ignores the bounded-drain result — **CONFIRMED** (severity: Warning)

| Field | Value |
|---|---|
| Claim | The atexit path's `wait_for` return value is discarded; on drain timeout with in-flight operations running on raw pointers into the globals, teardown evicts and destroys them anyway — use-after-free at process exit, contradicting the function's own abandon-on-lock-failure reasoning. |
| Evidence (current) | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:267-268` — `g_idleCond.wait_for( exitLock, kExitTeardownDrainTimeout, [] { return g_inFlight == 0; } );` (result discarded); the P1 abandon-reasoning it contradicts sits at `:252-257`; eviction/destruction proceeds at `:283-344` regardless. |
| Attribution | **inherited-at-c56bc17** — identical discarded `wait_for` at GCS@c56bc17 `src/ffi/gcs_core_ffi.cpp:336-337`. The 04.1 diff touched this file heavily (+147/−328) but not this posture. |
| Smallest correction | Check the `wait_for` return; on `false`, `spdlog::error(...)` and `return` (mirroring `:261-265`) — the review's exact patch. |
| Regression proof required | Process-level (atexit with a stuck in-flight op) — not practically automatable without harness hooks; a code-review-level gate + the existing teardown tests suffice. Manual-only, justified: exit-path timing injection is not exposed by any seam. |
| Blocked integration | None. |

### WR-03 — Two of three `gcs_init` failure paths do not pair `GeniusSDKShutdown` — **CONFIRMED** (severity: Warning)

| Field | Value |
|---|---|
| Claim | Only the `Initialize()`-failure path pairs the embedded boot (`g_sdkBootedHere = false; GeniusSDKShutdown();`); the no-smoke-topic and membership-topic-registration failure paths call `session->Shutdown()` and return `nullptr` leaving the booted node (threads, wallet, libp2p port) running with no owning session, and `g_sdkBootedHere` out of sync until process exit. |
| Evidence (current) | Paired path: GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:789-804` (pairing at `:798-802`). Unpaired path 1 (no smoke topic): `:822-827` — `session->Shutdown(); return nullptr;` at `:825-826`. Unpaired path 2 (membership topic registration failed): `:841-848` — inline `AddListenTopic`/`AddBroadcastTopic` at `:841-842`, `Shutdown(); return nullptr;` at `:846-847`. |
| Attribution | **inherited-at-c56bc17** — baseline smoke-fail path GCS@c56bc17 `src/ffi/gcs_core_ffi.cpp:1002-1003` and membership-topic-fail path `:1022-1023` show the identical unpaired `Shutdown(); return nullptr;` (baseline membership block at `:1017`). |
| Smallest correction | The review's `failInit` lambda extracting the pairing, called from all three paths (~10 lines, one site). |
| Regression proof required | Adapter-level init-failure injection — blocked by the same unexecuted-adapter-binary gap as CR-02's proof (A5). |
| Blocked integration | None wire-visible; recovery classification (durable-identity vs fresh-snapshot for a re-init after failed init) is a REVISED-PLAN input, not this artifact's call. |

### WR-04 — The `"gcs/chat/"` namespace fact has three homes in `src/lib` — **CONFIRMED** (severity: Warning; net-state sharpened)

| Field | Value |
|---|---|
| Claim | RoomSession is declared the ONE owner of the topic grammar, yet `EntityStore::DerivedJoinedTopics` and `Membership::RoomTopicFor` still build room topics from private copies of the literal; a namespace change needs three coordinated edits and the byte-identity of the three builders is enforced nowhere. |
| Evidence (current) | Three literal homes, all in `src/lib`: GCS@26077d0 `src/lib/gcs_room_session.hpp:54` (`kTopicNamespace = "gcs/chat/"`), `src/lib/gcs_entity_store.cpp:42` (`kRoomTopicPrefix`, consumed at `:487` inside `DerivedJoinedTopics` `:445-490`), `src/lib/gcs_membership.cpp:47` (`kRoomTopicPrefix`, consumed at `:362-364` in `RoomTopicFor`). Zero occurrences of the literal remain in the FFI (`grep '"gcs/chat/' src/ffi/gcs_core_ffi.cpp` → no hits) — 04.1 removed the adapter's copy (prior: coupling-audit lib-table row 8 counted `gcs_core_ffi.cpp:76` as the third home). No cross-module test binds the three builders' outputs. |
| Attribution | **Split**: the two lib side-homes are **inherited-at-c56bc17** (GCS@c56bc17 `src/lib/gcs_entity_store.cpp:42` + use `:487`; `src/lib/gcs_membership.cpp:47` + use `:364`); the **third home is 04.1 develop-diff** — `gcs_room_session.hpp:54` is new code that minted a fresh constant instead of routing the two existing homes through one owner. Net: still ×3 (was ×3 incl. FFI; now ×3 all-lib). Partial improvement (adapter copy deleted), new duplication added. |
| Smallest correction | Route `EntityStore::DerivedJoinedTopics` (`:487`) and `Membership::RoomTopicFor` (`:362-364`) through `RoomSession::TopicForRoomId` (header-only, `src/lib/gcs_room_session.hpp:166`), or hoist one shared `gcs_topic.hpp`; delete the two private constants. |
| Regression proof required | Byte-identity: existing tests already pin `RoomTopicFor`/`DerivedJoinedTopics` outputs implicitly; add one tripwire asserting `EntityStore::DerivedJoinedTopics()` output == `TopicForRoomId(id)` per derived room (lib-level, fast). |
| Blocked integration | None (pure refactor; behavior-preserving by construction). |

### WR-05 — Receive funnels do not check joined state — **CONFIRMED** (severity: Warning)

| Field | Value |
|---|---|
| Claim | Both receive funnels deliver unconditionally: the gossipsub live callback and the CRDT heal callback gate only on the teardown flag, so evicted/left rooms keep being decrypted, pushed to Dart, and archived; `CoreSession` exposes no unsubscribe, so registration is sticky forever. |
| Evidence (current) | Live funnel GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:635-660` — callback checks only `g_receivingDisabled` at `:637-640`, then `messaging->OnLiveMessage( topic, data )` at `:654`; no `IsJoined` consult anywhere in the lambda. Heal funnel `:893-924` — `RegisterNewElementCallback` at `:893`, teardown gate at `:897-900`, `messaging->OnMessageArrived( key, value )` at `:914`; no joined check. Structural root: `CoreSession` exposes only `AddBroadcastTopic`/`AddListenTopic` (GCS@26077d0 `src/lib/gcs_core.hpp:114,122` — no unsubscribe API; deeper pin confirmation is A3's scope). |
| Attribution | **inherited-at-c56bc17** — baseline funnels with the same no-joined-check shape at GCS@c56bc17 `src/ffi/gcs_core_ffi.cpp:719` (`OnLiveMessage`) and `:1090` (`OnMessageArrived`); baseline even documented the stickiness as "harmless pre-messaging — Pitfall 4" (c56bc17 `:790-792`). 04.1 did not touch the funnels' gating. |
| Smallest correction | Review's patch: in the live callback, under `g_mutex`, read `g_roomSession.get()` and early-return when `!roomSession->IsJoined( topic )` (delegation to the owner's predicate — not adapter-owned logic). The heal funnel needs the equivalent keyed on the record's room topic (or an injected predicate inside `Messaging::ApplyMessage`, keeping the FFI mechanical). |
| Regression proof required | Adapter-level (fake callback invocation post-eviction) — partially blocked by the unexecuted-adapter gap (A5); a lib-level predicate-injection variant is testable today. |
| Blocked integration | Behavioral change on the receive path (messages that WERE delivered stop arriving after eviction/leave) → owner gate; interacts with CR-02's fix ordering (recompute first, then this gate is meaningful). |

### IN-01..IN-05 — one-line status rows

| ID | Status at 26077d0 | Evidence | Attribution |
|---|---|---|---|
| IN-01 (dead store `initialSmokeTopics`) | **CONFIRMED** — declared empty, never read, reassigned | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:811` declare, `:817` `= std::move( smoke.joined )` | **04.1 develop-diff** — identifier absent at c56bc17 (grep: zero hits; baseline pushed smoke topics directly into `g_roomTopics`, c56bc17 `:987`) |
| IN-02 (FFI re-states D-07 listen-then-broadcast for the membership topic) | **CONFIRMED** — inline `AddListenTopic`/`AddBroadcastTopic` pair, no registrar route | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:841-842` (topic constant owned at `src/lib/gcs_membership.hpp:150`) | **inherited-at-c56bc17** — same inline pair at c56bc17 `src/ffi/gcs_core_ffi.cpp:1017` |
| IN-03 (name cap has no byte ceiling; malformed UTF-8 undercounts) | **CONFIRMED** — non-continuation-byte count only; code-point bound only | GCS@26077d0 `src/lib/gcs_entity_store.cpp:71-76` (`Utf8CodePointCount`), `:134-137` (`IsNameTooLong`), cap `src/lib/gcs_entity_store.hpp:226` (`kMaxEntityNameLength = 64`) | **inherited-at-c56bc17** — identical `:71`/`:134-136` in baseline entity store |
| IN-04 (`"0x"` hex-prefix strip ×3 sites) | **CONFIRMED** — FFI lambda + two Membership verifiers | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:1086-1090` vs `src/lib/gcs_membership.cpp:480-484` and `:508-512` | **inherited-at-c56bc17** — FFI `:1262`, membership `:481`/`:509` |
| IN-05 (`g_tearingDown` never cleared on exit path; abandoned path latches `g_receivingDisabled`) | **CONFIRMED** — store runs only inside `if ( lock != nullptr )` | GCS@26077d0 `src/ffi/gcs_core_ffi.cpp:346-350` | **inherited-at-c56bc17** — same guarded-only store at c56bc17 `:415` |

---

## Domain ownership map (room/membership rules at 26077d0)

Prior: `.planning/notes/whole-project-coupling-audit.md` lib-table rows 4/5/8 and adapter-table rows 4/5.
Dart homes are A4's scope — noted and deferred here, per the task brief.

| Rule | Owning module @file:line (26077d0) | Second homes (flagged) | Notes vs coupling-audit prior |
|---|---|---|---|
| Composed join predicate (D-02): derived(room) = positive-terms ∧ ¬explicit-leave | `RoomSession::RefreshDerivedJoins` — `src/lib/gcs_room_session.cpp:228-254` (composition `:243-254`) | Positive half `EntityStore::DerivedJoinedTopics` `src/lib/gcs_entity_store.cpp:445-490` (deliberate co-owner per D-02 split); leave half `Membership::HasExplicitLeave` `src/lib/gcs_membership.cpp:1119-1127` | **Healed by 04.1**: prior row 4 said the composition "exists only in the adapter" (`gcs_core_ffi.cpp:801-830` then); it now lives in the lib owner. Reachability gap remains (CR-02). |
| Explicit-leave term (read + write) | `Membership::HasExplicitLeave` `src/lib/gcs_membership.cpp:1119-1127` (read); `Membership::Leave` `src/lib/gcs_membership.cpp:1929` (write) | Sole consumer is `RefreshDerivedJoins` `src/lib/gcs_room_session.cpp:249` — single-use seam, but see CR-02: `LocalRoleFor` (`:1109-1117`) and the send gate never consult it | Same owner as prior; the unreachability is newly owned territory (04.1). |
| RoleAtLeast / rank gates (D-08 matrix) | `Membership::RoleAtLeast` `src/lib/gcs_membership.cpp:404-407` + `PrivilegeRank` `:96-113`; single gate expression `Denied` `src/lib/gcs_room_session.cpp:81-89`; denial wrappers `:325-367` | None in C++ — adapter's `RoleAtLeast` deleted (grep `src/ffi/gcs_core_ffi.cpp` → 0 hits; baseline had it at c56bc17 `:773`) | Prior row 5's internal Membership mirror (write `:1892-1903` vs verifier `:658-785` dormancy/rank logic) persists — 04.1 did not touch it; flagged for the synthesis, not this domain's fix. |
| Roster / scope resolution | `Membership::MembersFor` `src/lib/gcs_membership.cpp:1054-1107` (roster); `Membership::ResolveScope` `:410` (scope info); `RoomSession` file-local `EffectiveScopeForRoom` `src/lib/gcs_room_session.cpp:54-64` (nested-room → parent-space rule) | "Nested room's scope = parent space" is expressed twice inside the domain: `EffectiveScopeForRoom` `:54-64` and the parent-space arms of `DerivedJoinedJoins` `src/lib/gcs_entity_store.cpp:466-485` — same knowledge, two encodings (minor; both lib-side) | Membership remains single owner of roster semantics (prior row 5 held). |
| Send-requires-joined | `RoomSession::IsJoined` `src/lib/gcs_room_session.cpp:221-226` + `SendTextDenial` `:325-343` (Member+ via `Denied`) | FFI consult sites are mechanical (`src/ffi/gcs_core_ffi.cpp:1279`, `:1294` — maps denial to frozen string only). No second rule home; the defect is reachability (CR-02) and the receive path (WR-05), not duplication | New rule home created by 04.1 (was adapter-implicit at baseline). |
| Eviction (derived drop; explicit outranks) | `RoomSession::RefreshDerivedJoins` phase-3 — `src/lib/gcs_room_session.cpp:303-319` (explicit-survives check `:313-315`) | None (baseline adapter version deleted; c56bc17 `:865-880`) | Moved from adapter globals (`g_derivedTopics`/`g_explicitTopics`, c56bc17 `:115-117`) into the owner — real consolidation. |
| Topic grammar + length/name/message caps | Grammar: `RoomSession::IsTopicTooLong`/`IsValidTopicShape`/`RoomIdFromTopic`/`TopicForRoomId` `src/lib/gcs_room_session.cpp:92-119`, `kMaxTopicLength` `src/lib/gcs_room_session.hpp:63`. Name cap: `EntityStore::IsNameTooLong` `src/lib/gcs_entity_store.cpp:134-137`, `kMaxEntityNameLength` `src/lib/gcs_entity_store.hpp:226`. Message cap: `Messaging::IsMessageTextTooLong` `src/lib/gcs_messaging.cpp:87-89`, `kMaxMessageTextLength` `src/lib/gcs_messaging.hpp:100` | **WR-04**: `"gcs/chat/"` literal ×3 (`gcs_room_session.hpp:54`, `gcs_entity_store.cpp:42`→`:487`, `gcs_membership.cpp:47`→`:362-364`). Dart (defer to A4): `'gcs/chat/$id'` in `rail_cubit.dart:43` / `room_rail.dart:41-47`, `kMaxNameLength=64` in `space_room_dialog.dart:59,387` (coupling-audit app-table row 4) | Prior adapter-table row 4 said grammar/caps were adapter-only — **healed into lib owners by 04.1**; prior row 8's ×3 count regrettably preserved (FFI copy swapped for a new lib copy). |
| Room-key minting policy (when/what to mint) | Mechanism: `crypto::MintRoomKey`/`StoreRoomKey`/`DeriveRoomKey`/`WrapRoomKey` `src/lib/gcs_crypto.hpp:103,116,158,218`. Standalone-room policy: `Membership::OnScopeCreated` `src/lib/gcs_membership.cpp:2316-2344` (mint+store+wrap). Invite-key policy: `src/lib/gcs_membership.cpp:1295` | **Flagged**: nested-room policy branch lives in the ADAPTER — `src/ffi/gcs_core_ffi.cpp:1420-1436` (mint at `:1433`, store at `:1436`, decision comment `:1420-1432`) | Unchanged from prior adapter-table row 5 ("adapter decides"); 04.1 did not rehome this policy. Candidate smallest correction: move the nested-room branch beside `OnScopeCreated`. |

---

## Coverage table

| Brief question (Task 1 action) | Answer | Evidence pointer |
|---|---|---|
| CR-01 re-examined against `AdminCount` fail-closed precedent on the same `MembersFor` seam? | Yes — CONFIRMED; precedent cited at `gcs_membership.cpp:872-886`, conflation at `gcs_room_session.cpp:81-89` | Ledger CR-01 |
| CR-02: every `ApplyDerivedJoins`/`RefreshDerivedJoins` call site enumerated; kLeave/kDeleteScope recompute tested? | Yes — 3 production call sites (`:1134`, `:1468`, `:1517`); neither arm recomputes (`:1639-1665`, `:1666-1691`) | Ledger CR-02 |
| WR-05: both receive funnels checked for a joined gate? | Yes — live `:635-660` and heal `:893-924`; only teardown gates | Ledger WR-05 |
| WR-01/02/03/04 re-located with current code + fresh evidence? | Yes — all CONFIRMED at identical line offsets | Ledger WR-01..WR-04 |
| IN-01..IN-05 one-line status rows? | Yes — all CONFIRMED with attribution | IN table |
| Attribution verdict per finding vs `c56bc17` baseline and develop-diff? | Yes — every row carries it (2 inherited-Blockers, 1 develop-diff Warning, mixed WR-04, IN split 1 new / 4 inherited) | Ledger rows |
| Ownership map: 8 rule families → owner + second homes, Dart noted-and-deferred? | Yes — 8 rows, Dart deferred to A4 | Ownership map |
| Zero writes outside artifact; read-only gate clean? | Yes — gate re-run post-write (see below) | Verify section |

**UNANSWERED:** none for this domain. (Cross-domain items deliberately deferred: CoreSession unsubscribe semantics at the swarm pin → A3; Dart rule-home census → A4; test-baseline executability → A5.)

---

## Synthesis-ready block

```yaml
domain: A1-ROOM-MEMBERSHIP
findings:
  CR-01: {verdict: CONFIRMED, severity: Blocker, attribution: inherited-at-c56bc17+moved-by-04.1,
          owner: src/lib/gcs_room_session.cpp:81-89, correction: split-error-from-empty-in-Denied,
          regression: lib-level MembersFor-error injection, wire_safe_if: existing-denial-strings-reused}
  CR-02: {verdict: CONFIRMED, severity: Blocker, attribution: inherited-at-c56bc17,
          owner: src/ffi/gcs_core_ffi.cpp:1639-1691 (arms) + gcs_room_session.cpp:228-323 (rule),
          correction: ApplyDerivedJoins+RoomList-push-in-kLeave/kDeleteScope,
          regression: adapter-level (BLOCKED-today, see A5), event_order_owner_gate: true}
  WR-01: {verdict: CONFIRMED, severity: Warning, attribution: 04.1-develop-diff,
          owner: src/lib/gcs_room_session.cpp:228-323, correction: phase3-heal-or-contract-fix,
          regression: lib-level concurrency test}
  WR-02: {verdict: CONFIRMED, severity: Warning, attribution: inherited-at-c56bc17,
          owner: src/ffi/gcs_core_ffi.cpp:267-268, correction: check-wait_for-return-abandon,
          regression: manual-only (exit-path)}
  WR-03: {verdict: CONFIRMED, severity: Warning, attribution: inherited-at-c56bc17,
          owner: src/ffi/gcs_core_ffi.cpp:822-827+841-848, correction: failInit-lambda-pairing,
          regression: adapter-level (BLOCKED-today)}
  WR-04: {verdict: CONFIRMED, severity: Warning, attribution: mixed (2 inherited homes + 1 new 04.1 home),
          owner: src/lib/gcs_room_session.hpp:54 declared-owner, correction: route-entity/membership-through-TopicForRoomId,
          regression: byte-identity tripwire test}
  WR-05: {verdict: CONFIRMED, severity: Warning, attribution: inherited-at-c56bc17,
          owner: src/ffi/gcs_core_ffi.cpp:635-660+893-924, correction: IsJoined-gate-in-funnels,
          regression: adapter-level-or-predicate-injection, behavior_owner_gate: true}
  IN-01: CONFIRMED / 04.1-new / one-line-fix
  IN-02: CONFIRMED / inherited / registrar-route
  IN-03: CONFIRMED / inherited / add-byte-bound
  IN-04: CONFIRMED / inherited / NormalizeHexAddress-in-gcs_crypto
  IN-05: CONFIRMED / inherited / clear-or-document
ownership_deltas_vs_coupling_audit:
  healed_by_04.1: [D-02-composition-into-lib, grammar-and-caps-into-lib, adapter-RoleAtLeast/Utf8CodePointCount/registry-globals-removed]
  regressed_by_04.1: [third "gcs/chat/" home recreated in lib (WR-04)]
  untouched: [nested-room key-mint policy in adapter, Membership internal dormancy mirror]
dispositions:
  CR-01: fix-in-new-plan (smallest, lib-only, wire-safe variant exists)
  CR-02: fix-in-new-plan (event-order delta → owner gate for push sequence)
  WR-01: fix-in-new-plan (option a)
  WR-02: fix-in-new-plan
  WR-03: fix-in-new-plan
  WR-04: fix-in-new-plan (pairs with Phase 4.2 storage-ownership axis)
  WR-05: owner-gate (receive-path behavior change; schedule after CR-02)
votes_develop_diff_this_domain:
  new_service_gcs_room_session: RETAIN (with CR-01/WR-01 corrections scheduled)
  ffi_delegation_rewrite_gcs_core_ffi: RETAIN (with CR-02/WR-02/WR-03/WR-05/IN corrections scheduled)
  adapter_rule_removal_RoleAtLeast_Utf8CodePointCount_globals: RETAIN (verified real, not cosmetic)
  kTopicNamespace_new_literal: REFACTOR (becomes the one home; other two routed through it)
open_questions_for_owner_gate:
  - CR-01 error posture: silent-deny vs GCS_ERROR_GENERIC surfacing (frozen-string impact)
  - CR-02 RoomList push ordering after kLeave/kDeleteScope (Dart-visible sequence)
  - WR-05 receive-gating: FFI-check vs Messaging-predicate-injection; sequencing vs CR-02
```

## Verify (post-write, executed)

```
$ grep -c "26077d0" <this artifact>   → ≥ 3 (contains 42c2140 and c56bc17 as well)
$ grep -cE "(cpp|hpp|h|dart|proto|txt)(:[0-9]+)" <this artifact> → ≥ 10
$ grep -c "CR-01\|CR-02\|WR-0[1-5]" <this artifact> → ≥ 7
$ git status --porcelain -- src/ test/ CMakeLists.txt cmake/ docs/ .github/ GNUS-NEO-SWARM gendoc.yml gendoc-template wrangler-ask.toml llms-meta.json .gitmodules .clang-format .clang-tidy → empty
$ git submodule status | grep -c '^+' → 0
```

Measured 2026-12-04 post-write: `grep -c '26077d0'` = 28; `42c2140` present (5); `c56bc17` present (25); `grep -cE '(cpp|hpp|h|dart|proto|txt)(:[0-9]+)'` = 40; `grep -c 'CR-01\|CR-02\|WR-0[1-5]'` = 42; read-only gate exit 0 with empty output; `git submodule status | grep -c '^+'` = 0. All thresholds met.

---

*Executed 2026-12-04 against pinned refs GCS 26077d0 / develop 42c2140 / baseline c56bc17. Read-only held: this file is the task's only write.*
