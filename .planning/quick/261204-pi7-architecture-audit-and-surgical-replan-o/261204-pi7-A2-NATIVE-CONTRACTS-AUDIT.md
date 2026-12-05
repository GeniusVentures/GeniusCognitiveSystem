# A2 — Native Contracts & FFI Boundary Audit

**Domain:** C-ABI surface, pushed-event wire inventory, D-30..D-40 reconciliation, adapter residue census
**Date:** 2026-12-04
**Executing agent:** GSD phase researcher (plan task 2 / A2), model GLM-5.3

## Pre-flight (verbatim)

```
$ git rev-parse HEAD
26077d069443afc78d04941a445cba78639ce3a6

$ git submodule status GNUS-NEO-SWARM src/app/scaffold
 b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3 GNUS-NEO-SWARM (heads/gsd/quick-remove-gqhsm)
 8ada743fbb61aecf727dbb78acc9cf29cbc54ff5 src/app/scaffold (v1.1-225-g8ada743)

$ git status --porcelain -- src/ test/ CMakeLists.txt cmake/ docs/ .github/ GNUS-NEO-SWARM gendoc.yml gendoc-template wrangler-ask.toml llms-meta.json .gitmodules .clang-format .clang-tidy
(no output — clean)

$ git submodule status | grep -c '^+'
0
```

HEAD matches the pin. Source paths clean, so working-tree reads equal the pin; line
numbers below are from pinned content (verified via `git show 26077d0:<path>` /
`git grep ... 26077d0` unless noted).

**Pins used:** GCS `26077d069443afc78d04941a445cba78639ce3a6` · develop `42c214099e472351573d0d9b13db3707b1f8bc7d` · baseline `c56bc17295f0acda97d4997c30818dcacb9d9f5c` · attribution rule: Phase-04.1 changes = develop-diff `42c2140..26077d0` (34 files, +3677/−410).

---

## 1. ABI Inventory — every export in `src/ffi/gcs_core.h` @26077d0

The C-ABI is deliberately minimal: 5 exports, one ffigen door (D-30). Header is 170 lines.

| # | Export | Args | Error domain | Notes (file:line @26077d0) |
|---|--------|------|--------------|---------------------------|
| 1 | `gcs_init` | `const uint8_t* configBytes, size_t configLength` | NULL on failure (invalid args, config parse failure, unsupported codec, init failure); success = opaque `GcsSession*` | Idempotent single-global session; second call returns existing handle and IGNORES new config (documented IN-05) — gcs_core.h:66-92 |
| 2 | `gcs_publish` | `GcsSession*, const char* topic, const uint8_t* payloadBytes, size_t payloadLength` | `int` = `GcsStatus`: GCS_OK / GCS_ERROR_GENERIC / GCS_ERROR_INVALID_ARGUMENT / GCS_ERROR_NOT_RUNNING | Command topic only (Phase 1); parse failure also pushes ErrorNotice — gcs_core.h:94-117 |
| 3 | `gcs_subscribe` | `GcsSession*, const char* topic, int64_t dartPort` | `int` = GcsStatus (INVALID_ARGUMENT on null/mismatch/zero port; NOT_RUNNING) | Registers the single NativePort; pushes boot sequence on registration (see §2) — gcs_core.h:119-137 |
| 4 | `gcs_shutdown` | `GcsSession*` (may be NULL) | void; idempotent, null/mismatch-tolerant no-op | Clears port, drains in-flight, tears down — gcs_core.h:139-149 |
| 5 | `gcs_use_test_secure_storage` | void | void | TEST-ONLY seam; per-image GeniusAccount static — gcs_core.h:151-164 |

Status enum: `GcsStatus` (gcs_core.h:56-63) — 5 values. **`GCS_ERROR_UNSUPPORTED_CODEC` is defined but never returned by any path** (documented as deliberate ABI headroom — gcs_core.h:71-74). See F-A2-07.

---

## 2. Wire Inventory — pushed event kinds, payload sources, ordering per arm @26077d0

Proto discriminator today: `GcsEvent.oneof payload` with 8 arms — `message=1, room_list=2, readiness=3, error=4, space_tree=5, message_history=6, member_list=7, invite_link=8` (src/proto/gcs_chat.proto, `message GcsEvent` block). This oneof is exactly what D-38 would replace.

### 2.1 Builder sites (all in `src/ffi/gcs_core_ffi.cpp` — the D-37 residue)

| Event kind | Builder | Line | Payload source module | Domain rule content in adapter? |
|-----------|---------|------|----------------------|-------------------------------|
| RoomList | `BuildRoomListEvent()` | :481-490 | `g_roomSession->JoinedTopics()` (src/lib/gcs_room_session) | No — reads typed projection; sink fires from inside `JoinTopic` |
| SpaceTree | `BuildSpaceTreeEvent()` | :501-514 | `g_entities->Spaces()/Rooms()` (src/lib/gcs_entity_store) | No — flat copy |
| MemberList | `BuildMemberListEvent(scopeId)` | :531-547 | `g_membership->MembersFor(scopeId)` (src/lib/gcs_membership) | No — verbatim move; fallback stamps scope_id only |
| InviteLink | `BuildInviteLinkEvent(url, scopeId)` | :561-568 | `Membership::MintInvite` result + scope id from command | No — fields copied |
| MessageHistory | `PushMessageHistory(roomTopic)` | :583-594 | `g_messaging->QueryHistory(roomTopic)` (src/lib/gcs_messaging) | No — verbatim; failed scan logged only |
| ErrorNotice | `PostErrorNotice(message)` | :601-606 | **Adapter-composed strings** — 41 call sites (grep `PostErrorNotice(` = 43 minus def/comment) | **Yes (frozen)** — the string text embeds domain context (topic grammar, caps, permission denials) but is byte-frozen by D-32 |
| Readiness | inline `readyEvent.mutable_readiness()->set_ready(true)` | :1769-1772 | none (constant) | No |
| (envelope) | `PostToDart(event)` | :453-471 | serializes + Dart_CObject post | No |

Per D-37's amended ruling, ALL pb↔domain translation was to move into per-domain codec TUs beside lib modules. **Zero codec TUs exist** (git ls-tree 26077d0 src/lib/ → 6 modules + gcs_storage only). The adapter remains the translation owner — the exact posture D-37 was ruled to end.

### 2.2 Push ordering per command arm (gcs_publish dispatch, case labels at :1183-1692)

| Arm | Push sequence (order as written) | Lines |
|-----|----------------------------------|-------|
| Parse failure | ErrorNotice("GcsCommand parse failed") | :1177 |
| `kJoinTopic` | RoomList **pushed from inside `JoinTopic` via the installed sink** (after registry commit, service lock released) → MessageHistory batch → (new joins only) live subscribe armed after the batch (Pitfall 3 dedupe) | :1183-1257; sink install :1126-1131; `PushMessageHistory` :1241; `SubscribeLive` :1249 |
| `kSendText` | No push on success (message arrives via Messaging sink on DagWorker/live funnels); ErrorNotices on all rejections incl. `SendTextDenial` mapping | :1258-1322 |
| `kCreateSpace` | SpaceTree | :1376 |
| `kCreateRoom` | MemberList(roomId) → ApplyDerivedJoins (recompute; may push MessageHistory batches + live-subscribe ErrorNotices per newly derived topic) → SpaceTree → RoomList | :1463, :1468, :1469-1470 |
| `kUpdateSpace` | ApplyDerivedJoins → SpaceTree → RoomList | :1517-1519 |
| `kInvite` | InviteLink | :1554 |
| `kRedeem` | SpaceTree | :1583 |
| `kChangeRole` | MemberList | :1610 |
| `kRemoveMember` | MemberList | :1636 |
| `kLeave` | MemberList **only — no ApplyDerivedJoins, no RoomList recompute** (CR-02 gap; full re-adjudication in A1) | :1663 |
| `kDeleteScope` | SpaceTree → MemberList **only — no derived recompute, no RoomList** (CR-02 gap; A1) | :1688-1689 |
| `kApprove` | MemberList → SpaceTree | :1715-1716 |
| Payload not set | ErrorNotice("GcsCommand payload not set") | :1722 |

`ApplyDerivedJoins` (def :693-699) calls `g_roomSession->RefreshDerivedJoins()` which **never invokes the sink** (D-36 honored — gcs_room_session.hpp:227), so the adapter's recompute-then-push order is preserved.

### 2.3 Non-command push paths

- **gcs_subscribe boot** :1750-1773: SpaceTree → RoomList → MemberList×(each space + each standalone room, i.e. empty `parent_space_id`) → Readiness(ready=true). (D-02/D-04/D-05/D-26.)
- **gcs_init** :1126-1135: installs RoomSession with smoke topics + sink, runs ApplyDerivedJoins (:1134), returns handle — no direct event pushes.
- **Live receive funnel** :636-660: GossipSub strand → teardown gate check → `Messaging::OnLiveMessage` outside g_mutex (message events then flow via Messaging's own EventSink, installed :1108-1113, which self-locks g_mutex around PostToDart).
- **CRDT heal funnels** :893-924 (messages, `kMessagesKeyCallbackPattern`) and the member-arrival registration immediately after (~:926+): DagWorker thread → gate check → `OnMessageArrived`/`OnMemberArrived` outside the lock.

---

## 3. Freeze Proof (D-32 / planner anchor 1 — CONFIRMED)

```
$ git diff --stat c56bc17..26077d0 -- src/ffi/gcs_core.h src/proto/
(empty — exit 0, no output)
```

Blob-identity cross-check: `src/proto/CMakeLists.txt` = `7ca723300547fca2ec2f64e79f3c53a30cdfa786` and `src/proto/gcs_chat.proto` = `2e6d9df9ab83e4b93fd624b31325a652b2595085` at BOTH c56bc17 and 26077d0 (`git ls-tree`). gcs_core.h likewise untouched.

Spot-check of 5 error strings, present exactly once each at BOTH pins (git grep -c -F):
1. `"join_topic rejected: room_topic is empty"` — c56bc17 ✓ / 26077d0 ✓
2. `"send_text rejected: room '"` — ✓ / ✓
3. `"create_room rejected: name exceeds maximum length"` — ✓ / ✓
4. `"approve rejected: permission denied"` — ✓ / ✓
5. `"GcsCommand parse failed"` — ✓ / ✓

Extra: the one string the develop-diff renders as an added line, `"send_text rejected: member permission required in scope '"` (:1297), is a moved hunk — byte-identical text exists at c56bc17 and 42c2140 (git grep -F both pins). The error-string surface is frozen.

---

## 4. D-Reconciliation Table (D-30..D-40, D-40 sub-parts separately)

Three states: **implemented** / **descoped-with-recorded-ruling** / **silently-dropped**.

| ID | Ruling essence (source: 4.1-CONTEXT.md) | State | Citation |
|----|----------------------------------------|-------|----------|
| D-30 | App and lib never include FFI headers; ffigen door = `gcs_core.h` only; enforcement = compiler-level linkage (D-33) | **implemented — holds** | Include-audit: `git grep -E '#include\s+"[^"]*ffi[^"]*"' 26077d0 -- src/lib src/app` → no matches (exit 1). `src/app/ffigen.yaml` entry-points AND include-directories = `../ffi/gcs_core.h` only. Caveat: holds by convention + test linkage, NOT by include-path fence (that is D-39, unlanded) — a lib TU could still textually resolve `"ffi/gcs_core.h"` via gcs_core's PUBLIC include dir |
| D-31 | Constructor-injected domain-typed seam; no Dart/wire/pb types in src/lib (translation clause superseded by D-37) | **implemented (surviving clause)** | `Sink = std::function<void(const RegisteredRooms&)>`, `RegisteredRooms{vector<string> topics}` — gcs_room_session.hpp:72-75, :84; sink installed at gcs_core_ffi.cpp:1126-1131; service header includes no FFI/pb header (hpp:14-17, includes :24-33). The SUPERSEDED translation clause (adapter owns translation) is what actually operates — see D-37 |
| D-32 | ABI + payload byte freeze inside 04.1's own plans | **implemented — held** | §3 above: empty diff, identical blob hashes, 5/5 frozen strings |
| D-33 | Service unit tests link `gcs_core` WITHOUT `gcs_ffi` | **implemented** | test/CMakeLists.txt:134 — `gcs_test(test_gcs_room_session ... "gcs_core;gcs_storage;neoswarm_common")`; precedent rows :113, :129 |
| D-34 | Remediate first, gate last; service move lands on its own (fence part amended → D-39) | **implemented (original clause)** | The move landed alone across 04.1-02/03/04 (develop-diff: src/lib/gcs_room_session.* new, 673 lines; FFI −328/+147). Phase 4.4 formal targets remain scheduled — ROADMAP.md:294 (`### Phase 4.4: Enforcement Gate (INSERTED)`) |
| D-35 | Lock discipline: no lib-held lock spans a Put/Get/sink | **implemented** | gcs_room_session.hpp:289-297 — `m_topicsMutex` "NEVER held across a registrar call, EntityStore/Membership call, or the sink"; gcs_room_session.cpp:191 (scoped commit) vs :210 (`m_sink(rooms)` outside that scope) |
| D-36 | Recompute-then-push (RefreshDerivedJoins → SpaceTree → RoomList) preserved; service computes, FFI pushes | **implemented** | gcs_room_session.hpp:227 (sink NOT invoked in RefreshDerivedJoins); boot :1134→:1750-1751 ordering; create_room :1468→:1469-1470; update_space :1517→:1518-1519 |
| D-37 | Per-domain codec TUs beside lib modules own ALL pb↔domain translation; `src/ffi` = pure ABI (arg validation, routing, PostToDart only); RoomSession's codec lands with 04.1-04 | **silently-dropped** | No codec TU exists: `git ls-tree -r --name-only 26077d0 -- src/lib/` = 6 domain modules + gcs_storage, zero `*codec*`. Adapter still builds every pb event (:481-606) and composes every error string. **04.1-04-PLAN.md and 04.1-04-SUMMARY.md contain ZERO mentions of codec/fence/kind/D-37..D-40** (grep -ciE → 0, exit 1) although D-40(a) defines 04.1-04 as "handoff + RoomSession codec + lib→FFI fence" (4.1-CONTEXT.md:133-135). Descoping-ruling search: 4.1-DISCUSSION-LOG.md records the ADOPTION (:24-29) and ends with unchanged deferred ideas (:129-136) — no ruling dropping it found |
| D-38 | Fnv1a(name) 64-bit kinds replace the proto oneof; `gcs_event_kind_for` C accessor; domain-prefixed names; lands in the new inserted phase | **silently-dropped** (never executed) | `git grep -nE "Fnv1a\|fnv1a\|gcs_event_kind_for\|kind_manager\|KindManager" 26077d0 -- src/` → empty (exit 1). Proto oneof intact (gcs_chat.proto `GcsEvent` block, arms 1-8). Ruled in 4.1-CONTEXT.md:104-121; DISCUSSION-LOG :36-49 records owner adoption + override; no descoping ruling found |
| D-39 | Narrow gcs_core PUBLIC include path so lib TUs physically cannot see src/ffi; give gcs_proto an INTERFACE include dir; audit gcs_storage PUBLIC blocks | **silently-dropped** | src/CMakeLists.txt:13-15 — `target_include_directories(gcs_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})` = the src/ ROOT: a gcs_core TU compiling `#include "ffi/gcs_core.h"` resolves. The only develop-diff change to this file adds `lib/gcs_room_session.cpp` to the sources list — include paths untouched. gcs_storage PUBLIC = `src/lib` + `src/lib/gcs_storage` + SuperGenius dir (src/lib/gcs_storage/CMakeLists.txt:11-14, :39-42) — cannot see ffi, but that is pre-existing shape, not a D-39 audit. gcs_proto gets a PUBLIC generated-dir via `add_proto_library` (build/cmake/functions.cmake:126-128) — pre-existing, not the D-39 pass. No D-39 mentions in 04.1-04-PLAN/SUMMARY (grep exit 1) |
| D-40(a) | 04.1-04 replan = room-session handoff + RoomSession codec + lib→FFI fence, behavior-preserving | **partially silently-dropped** — handoff implemented; codec and fence dropped | Handoff: implemented (§6 residue; 04.1-04-SUMMARY "provides" block — adapter owns no joined-room state). Codec+fence: absent per D-37/D-39 rows. 04.1-04-PLAN.md objective scopes itself to delegation only — zero codec/fence content — with no recorded ruling narrowing D-40(a) |
| D-40(b) | NEW inserted phase between 4.1 and 4.2 = remaining codecs + kind-namespace replacement; "ROADMAP insertion happens at replan time" | **silently-dropped** (phase never inserted) | ROADMAP.md phase headers: 4.1 (:240) → 4.2 (:262) → 4.3 (:278) → 4.4 (:294) — nothing inserted. STATE.md:6 and :220 still say "Next: REPLAN 04.1-04 (handoff + RoomSession codec + fence...), then insert the new codecs+kinds phase into ROADMAP and plan it" — intent recorded, execution never happened, and the replan it pointed at has already run without that scope |

**Descoping-ruling search protocol (per task brief):** for every row classified silently-dropped I ran the mandated search — `grep -nE "D-37|D-38|D-39|D-40|codec|Fnv1a|kind namespace|fence"` over 4.1-DISCUSSION-LOG.md (matches exist only as the ORIGINAL adoption rulings, :10-127) and `grep -lE "D-37|D-38|D-39|codec TU|Fnv1a"` over `04.1-0*-SUMMARY.md` (no files match, exit 1). The log's closing sections ("Process learning", "Deferred Ideas" :129-136) contain no ruling that defers or drops D-37..D-40. Conclusion: the drops are omissions, not recorded rulings.

---

## 5. Adapter Residue Census & SOLID Tripwire

### 5.1 File-scope mutables in `gcs_core_ffi.cpp`

| Commit | Declared globals (namespace scope, non-const) | Count | Delta |
|--------|---------------------------------------------|-------|-------|
| c56bc17 (baseline; matches the 2026-11-03 coupling-audit layout `:103-145`) | g_mutex:103, g_session:104, g_entities:105, g_messaging:106, g_membership:107, g_inviteAccount:114, **g_roomTopics:115, g_derivedTopics:116, g_explicitTopics:117**, g_sdkBootedHere:119, g_exitHookRegistered:122, g_dartPort:124, g_apiDlInitialized:127, g_inFlight:135, g_idleCond:136, g_receivingDisabled:141, g_tearingDown:145 | 17 (+1 macro-defined `Dart_PostCObject_DL` from vendored dart_api_dl.h = **18**, matching coupling-audit row 8) | — |
| 26077d0 (pin) | g_mutex:76, g_session:77, g_entities:78, g_messaging:79, g_membership:80, **g_roomSession:87 (NEW)**, g_inviteAccount:94, g_sdkBootedHere:95, g_exitHookRegistered:98, g_dartPort:100, g_apiDlInitialized:103, g_inFlight:111, g_idleCond:112, g_receivingDisabled:117, g_tearingDown:121 | 15 (+`Dart_PostCObject_DL` = 16) | **−3 registry vectors, +1 owning-service pointer** |

Verdict: the joined-room DOMAIN state fully exited the adapter (the three registry vectors are gone; the replacement global is a pointer to the lib service). The remaining residue is session lifecycle/plumbing (component pointers, SDK-boot pairing flags, port, teardown atomics, in-flight drain) — the coupling audit's own mitigation notes (enumerated mutation sites, explicit teardown order, drain) still apply and are visible at :76-121, :1786-1803. This is the residue D-37's codec move would further shrink (pb translation), not a domain-rule residue.

### 5.2 SOLID tripwire greps on the develop-diff `42c2140..26077d0`

- **src/ffi added lines, domain literals** (`"gcs/`, role names, `RoleAtLeast`, `kMax`, `128`, `4096`, rank arithmetic): only COMMENT lines match — no new domain string literals, no new numeric limits, no rule arithmetic. The single non-comment added string (`"send_text rejected: member permission required in scope '"`) is a moved frozen hunk (§3).
- **src/app: zero files in the develop-diff** — the Dart-untouched gate held vacuously; no Dart tripwire surface changed.
- **src/CMakeLists.txt:** one line added (the new TU) — no include-path changes.

Tripwire verdict: **clean**. Phase 04.1's develop-diff added no domain knowledge to the adapter; it removed it.

---

## 6. Findings Ledger

| ID | Severity | Claim | Evidence (repo@SHA file:line) | Attribution | Smallest correction | Regression proof required | Blocked integration |
|----|----------|-------|------------------------------|-------------|---------------------|---------------------------|---------------------|
| F-A2-01 | Warning | D-37 (rev-2 codec shape) silently dropped: the FFI adapter still owns ALL pb↔domain translation (7 builder sites, 41 error-string compositions); the "adapter as fifth domain" posture the 2026-11-03 audit flagged persists on the push path | GCS@26077d0 src/ffi/gcs_core_ffi.cpp:481-606 (builders), :601-606 + 41 PostErrorNotice sites; no codec TU in git ls-tree 26077d0 src/lib/; 04.1-04-PLAN.md + 04.1-04-SUMMARY.md zero codec/D-37 mentions (grep exit 1); ruling at 4.1-CONTEXT.md:92-103 | Silently-dropped-in-04.1-develop-diff-process (the translation-in-adapter architecture itself is inherited-at-c56bc17) | Owner re-ratifies or descopes D-37 with a recorded ruling; if ratified, schedule the codec move (fold into the D-40(b) phase or 4.4) — NOT a behavior change (payloads frozen) | When implemented: payload-byte golden diff (before/after), event-order golden, ffigen regen byte-compare | Phase 4.2/4.4 planning currently proceeds on stale assumptions about where translation lives |
| F-A2-02 | Warning | D-39 (lib→FFI compiler fence) silently dropped: gcs_core's PUBLIC include path is the src/ root, so a lib TU can still physically `#include "ffi/gcs_core.h"`; D-30 holds only by convention + test linkage | GCS@26077d0 src/CMakeLists.txt:13-15; develop-diff of that file = +1 source line only; src/ffi/CMakeLists.txt PUBLIC exposes src/ root to test consumers | Silently-dropped-in-04.1-develop-diff-process | Narrow gcs_core PUBLIC includes to `${CMAKE_CURRENT_SOURCE_DIR}/lib` (+ storage/proto as needed) and fix lib include spellings; verify no lib TU references ffi | Build must succeed with the narrowed path on all 5 platforms; a deliberately-wrong include in a scratch TU fails to compile | Blocks nothing behaviorally; weakens the D-30 guarantee the roadmap text assumes |
| F-A2-03 | Warning | D-40(b) (new inserted phase: remaining codecs + kind-namespace replacement) never inserted into ROADMAP; STATE.md still records it as "Next" while the replan it gated on has already executed without its scope | GCS@26077d0 (worktree pins) .planning/workstreams/app/ROADMAP.md:240-294 (4.1→4.2 direct); STATE.md:6,:220; 4.1-CONTEXT.md:136-139 | Silently-dropped-in-04.1-develop-diff-process | Owner decision at the gate: insert the phase (as ruled), fold into 4.4, or descope with a recorded ruling — this is decision-axis 2 of the owner gate | n/a (planning) | D-38 has no scheduled home; payload-change sanction question is unresolved |
| F-A2-04 | Info | D-38 unadopted in code (as expected — it was ruled for the unlanded phase): proto oneof remains THE discriminator; zero Fnv1a/kind-manager/`gcs_event_kind_for` anywhere in src/ | GCS@26077d0 src/proto/gcs_chat.proto (`GcsEvent` oneof, arms 1-8); git grep 26077d0 src/ → exit 1; ruling 4.1-CONTEXT.md:104-121 | Ruled-never-executed | Route to owner gate (payload-changes axis) with wire-churn cost: every consumer migrates in one change; Dart dispatch rewrite; ffigen surface grows by the C accessor | If adopted: kind-value golden table, oneof↔kind equivalence tests, unknown-kind degradation test | GeniusTube family pattern transplant pending; cross-repo consistency question |
| F-A2-05 | Info | Header doc drift (frozen header): gcs_core.h:124-126 says subscribe "immediately pushes the current RoomList and a Readiness event" — code actually pushes SpaceTree → RoomList → per-scope MemberLists → Readiness | GCS@26077d0 src/ffi/gcs_core.h:124-126 vs src/ffi/gcs_core_ffi.cpp:1750-1773 | Inherited-at-c56bc17 (doc predates 04.1; freeze kept it) | Comment-only header edit next time the freeze is legitimately opened (D-32 policy question — not worth an exception on its own) | n/a | none |
| F-A2-06 | Info | Adapter residue improved, not eliminated: 18 → 15 declared file-scope mutables (−3 registry vectors, +1 service pointer); remainder is lifecycle/plumbing with the audit's mitigations intact | GCS@c56bc17 gcs_core_ffi.cpp:103-145 vs GCS@26077d0 :76-121; coupling-audit row 8 (.planning/notes/whole-project-coupling-audit.md) | 04.1 develop-diff (improvement) | None required now; codec move (F-A2-01) is the next shrink | n/a | none |
| F-A2-07 | Info | `GCS_ERROR_UNSUPPORTED_CODEC` is defined but unreachable — documented deliberate ABI headroom | GCS@26077d0 src/ffi/gcs_core.h:62, :71-74 | Inherited-at-c56bc17 | None (by design) | n/a | none |
| F-A2-08 | Info (cross-ref A1) | Wire-observable consequence of CR-02: kLeave pushes MemberList only (:1663) and kDeleteScope pushes SpaceTree+MemberList (:1688-1689) with NO derived-join recompute and NO RoomList push — the pushed RoomList can go stale after leave/delete | GCS@26077d0 src/ffi/gcs_core_ffi.cpp:1663, :1688-1689; ApplyDerivedJoins call sites are only :1134, :1468, :1517 | Inherited-at-c56bc17 (arms pre-date 04.1; 04.1 preserved the omission) | See A1's CR-02 re-adjudication (owns the correction) | See A1 | A1 ledger row |

---

## 7. Coverage Table (brief questions → answers)

| Brief question | Answer | Pointer |
|----------------|--------|---------|
| (a) ABI inventory: every export, args, error domain | Done — 5 exports + 5-value GcsStatus | §1 |
| (b) Wire inventory: every pushed kind, payload source, per-arm ordering | Done — 8 kinds, 13 command arms + 4 non-command paths | §2 |
| (c) Freeze proof: diff empty + 5 frozen strings vs c56bc17 | Done — empty diff, identical blobs, 5/5 strings + 1 moved hunk verified | §3 |
| D-30..D-40 each classified (a/b separately), with citation | Done — 11 rows + sub-parts | §4 |
| Include-audit: src/lib and src/app include nothing from src/ffi | Done — zero matches; caveat: fence is conventional, not physical | §4 D-30 row; F-A2-02 |
| Codec TU / Fnv1a / kind-manager existence (anchors 2-3) | CONFIRMED absent — no codec TU; zero Fnv1a/gcs_event_kind_for | §4 D-37/D-38 rows |
| D-39 fence: public include-path shape | CONFIRMED absent — gcs_core PUBLIC = src/ root | §4 D-39 row; F-A2-02 |
| D-40(b) inserted phase in ROADMAP/STATE (anchor 4) | CONFIRMED absent from ROADMAP; STATE records intent only | §4 D-40(b) row; F-A2-03 |
| Silently-dropped search in DISCUSSION-LOG + 04.1-0N summaries | Done — no descoping ruling exists for D-37..D-40 | §4 closing paragraph |
| Adapter residue census vs the audit's 18 | Done — 15 declared (16 with Dart_PostCObject_DL); registry domain state fully exited | §5.1 |
| SOLID tripwire greps on the develop-diff | Done — clean; no new domain literals/arithmetic in src/ffi; src/app untouched | §5.2 |
| Synthesis-ready block with ABI/wire rollup | Done | §8 |

---

## 8. Synthesis-Ready Block

### Suggested dispositions (propose, never ratify)
- F-A2-01/F-A2-03 → owner-gate axis 2 (payload changes / D-38 sanction) + axis 1 (risk disposition): re-ratify or record descoping of D-37/D-38/D-40(b).
- F-A2-02 → smallest-correction CMake task, schedulable into any behavior-preserving phase (4.2 or the replan tail).
- F-A2-05, F-A2-07 → record only. F-A2-08 → owned by A1/CR-02. F-A2-06 → evidence FOR retaining the 04.1 extraction.

### RETAIN/REFACTOR/REHOME/DISCARD votes (this domain's develop-diff changes)
| Change group | Vote | Rationale |
|--------------|------|-----------|
| src/lib/gcs_room_session.hpp/.cpp (new, 673 lines) | **RETAIN** | Single owner of joined-room rules; D-31/D-35 discipline verified; lib-only tests exist |
| src/ffi/gcs_core_ffi.cpp rewrite (−328/+147) | **RETAIN** | Registry globals and rule computation removed; tripwire clean; frozen strings/order preserved |
| src/CMakeLists.txt (+1 TU line) | **RETAIN** | Minimal; but D-39's include narrowing remains to be done (REFACTOR follow-up) |
| test/test_gcs_room_session.cpp (700 lines, 12 cases) + test/CMakeLists.txt:134 | **RETAIN** | Implements D-33 linkage exactly |
| lib deltas (entity_store/membership/messaging hpp/cpp, +105) | **RETAIN** | Owner-side helpers the service composes over (A1 verifies no duplication) |
| Planning docs (REQUIREMENTS/ROADMAP/STATE/phase docs) | **RETAIN with amendment** | STATE.md:6 "Next" note is now stale — must be reconciled with the D-37..40 drop at the owner gate |

### ABI/wire inventory rollup rows (for SYNTHESIS §3)
- C-ABI: 5 exports @ gcs_core.h:92-164 (26077d0); GcsStatus 5 values; 1 value unreachable by design; header byte-frozen since c56bc17.
- Wire: 8 event kinds; builders ALL adapter-side @ gcs_core_ffi.cpp:481-606; payload sources = RoomSession/EntityStore/Membership/Messaging; per-arm ordering table in §2.2; kLeave/kDeleteScope lack recompute+RoomList (CR-02 tie-in).
- Freeze: held — empty diff c56bc17..26077d0 on header+proto; 5/5+1 string spot-checks byte-identical.

### Open questions for the owner gate
1. Does the owner re-ratify D-37/D-38/D-40(b) (insert the phase as ruled), fold them into 4.4, or descope with a recorded ruling? (Axes 1+2; F-A2-01/03/04.)
2. Is the D-39 include-path narrowing sanctioned as a standalone behavior-preserving correction? (F-A2-02.)

---

## Metadata

Read-only gate re-checked after artifact write: clean (see SUMMARY/verification). No source, test, build, CI, or submodule state touched; no builds or test runs performed (static audit).
