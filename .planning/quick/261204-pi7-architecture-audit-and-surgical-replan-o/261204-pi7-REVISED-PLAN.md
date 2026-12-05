# REVISED PLAN — Roadmap Reconciliation from Phases 4.1–4.4 (proposal; ends at the owner gate)

**Date:** 2026-12-04
**Author:** GSD quick-task executor (Task 6 / S), model glm-5.3
**Evidence base:** 261204-pi7-SYNTHESIS.md (consolidated ledger of 48 rows) assembling 261204-pi7-A1-ROOM-MEMBERSHIP-AUDIT.md, 261204-pi7-A2-NATIVE-CONTRACTS-AUDIT.md, 261204-pi7-A3-SWARM-SDK-AUDIT.md, 261204-pi7-A4-APPS-SCAFFOLD-AUDIT.md, 261204-pi7-A5-VERIFICATION-ENFORCEMENT-AUDIT.md. Every claim below traces to a SYNTHESIS ledger row; nothing new is asserted here.

**Pins:** GCS `26077d0` · develop `42c2140` · baseline `c56bc17` · swarm `b2cb9d6` · GDA `a131d66`.

## Phase 4.1 mapping (read this first)

> **Cross-reference:** Phase 4.1's verdict flows through the owner gate's **branch-strategy axis** (correct-in-place on `gsd/phase-04.1-room-session-service` vs preserve-and-replan — SYNTHESIS section 7, RECOMMENDATION: correct-in-place, owner decides), and its develop-diff is classified per change in SYNTHESIS section 4 as **RETAIN / REFACTOR / REHOME / DISCARD** (12 change groups: 10 RETAIN, 1 RETAIN+REFACTOR — the new service, whose `kTopicNamespace` becomes the single `"gcs/chat/"` home — 1 RETAIN-with-amendment — the planning docs; 0 DISCARD groups; embedded REHOME: canonical-payload tripwire to 4.4; the only DISCARD content is IN-01's dead store).

Consequence for this document: everything below is written in the **correct-in-place** frame (corrections scheduled against the landed 04.1 shape) because that is the recommendation — but no part of it executes until the owner rules at the four-axis gate (261204-pi7-OWNER-GATE.md, Task 8). If the owner rules preserve-and-replan instead, sections 2–4 remain valid as the requirement set any re-landed work must satisfy; only the delivery vehicle changes.

## Locked constraints (verbatim from the owner brief — govern every line below)

- Preserve: the decentralized peer architecture; generated native FFI; the existing C ABI, payload bytes, error strings, and event ordering in behavior-preserving work. Boss OpenAPI rule governs Boss only.
- Anything that would change those is **routed to the owner gate, not scheduled**. This document schedules nothing; it proposes phase content for the owner's ruling.

---

## 1. Roadmap Reconciliation — verdict per existing phase

| Phase | Verdict | Why (ledger rows) |
|---|---|---|
| 4.2 Storage & Prefix Single-Homing (CPLX-04/05) | **KEEP + RESHAPE** | Original scope stands (Approve-through-EntityStore; single `"gcs/chat/"` C++ definition = its SC3, now WR-04). Reshape: absorb the wire-safe corrections the audit confirmed (CR-01, WR-01..04, IN-01/02/04) so the phase that already touches these TUs carries the smallest fixes; CR-02's recompute lands here with its ordering delta owner-gated (details 2.1). |
| 4.3 Dart Predicate Single-Homing (CPLX-06) | **KEEP + RESHAPE** | Original scope stands and is now precisely censused: 7 rule families, 10 Dart homes (A4). Reshape: default route = single-home in Dart on pushed state (payload-preserving, per the roadmap's own route note); the capability-push alternative (additive proto fields) is an owner-gate payload option, not the default. D-03 divergence ruled before the affordance work (details 2.2). |
| 4.4 Enforcement Gate (CPLX-07/08) | **KEEP + RESHAPE (gate redefined)** | SC1–SC3 substantively already true (test_gcs_room_session, D-33). Reshape: the gate becomes the **MINIMUM REPRODUCIBLE BASELINE** (section 3) instead of the unsatisfiable "13/13 + flutter" text; SC4's builder export is flagged as the one public-contract change; test-count text corrected to 14; multinode scoped out until fixed (details 2.3). |
| NEW inserted phase (D-40(b): remaining codecs + kind namespace) | **OWNER-GATE OPTION ONLY — not proposed as settled** | Proposed only because a proven compatibility/security gate could demand it: D-38 would replace the proto oneof discriminator (wire churn). Presented at owner-gate axis 2 with its cost: one-change consumer migration, Dart dispatch rewrite, ffigen surface growth by the `gcs_event_kind_for` C accessor; GeniusTube PR #20 (GT D-44 family, DRAFT, cross-platform CI outstanding) is the worked precedent. Alternatives carried with equal weight: fold into 4.4, or descope D-37/D-38/D-40(b) with a recorded ruling (F-A2-01/03/04). |

No phase is merged or deleted. No new phase is scheduled by this document.

## 2. Reshaped phase content (proposals, each tied to ledger rows)

### 2.1 Phase 4.2 (reshape) — "Corrections + Single-Homing"

Behavior-preserving by construction except where explicitly owner-gated:

1. CR-01 fail-closed split in `Denied()` (`gcs_room_session.cpp:84`) — silent-deny variant is wire-safe and scheduled; `GCS_ERROR_GENERIC` surfacing variant is an owner-gate frozen-string question. Lib-level regression: MembersFor-error injection (extends `test_gcs_room_session.cpp`).
2. CR-02 recompute: `ApplyDerivedJoins` + RoomList push in kLeave/kDeleteScope arms (mirroring kUpdateSpace :1517-1520). The push ORDER is Dart-visible → owner-gate item inside this work; adapter-level proof gated on the Tier-2 instrument (section 3).
3. WR-04 single-homing (already SC3): `kTopicNamespace`/`TopicForRoomId` becomes the one C++ definition; EntityStore :487 and Membership :362-364 routed through it; byte-identity tripwire test added.
4. WR-01 phase-3 presence heal (or contract-text fix if the owner prefers documentation-only).
5. WR-02 teardown drain-result check; WR-03 `failInit` pairing lambda (proof blocked until Tier 2; code-review-level gate meanwhile).
6. Original CPLX-04 scope: `Membership::Approve` reads entity state through EntityStore functions; raw `gcs/entities/...` key building leaves `gcs_membership.cpp`.
7. Small sweeps in the same TUs: IN-01 dead store (delete — the diff's only DISCARD), IN-02 registrar route, IN-04 `NormalizeHexAddress` into `gcs_crypto`. IN-03 byte ceiling only if the owner confirms (behavior-affecting for malformed input).
8. Candidates presented, not scheduled: F-A2-02 D-39 include-path narrowing (behavior-preserving CMake; wrong-include scratch TU must fail); nested-room key-mint policy rehome from `gcs_core_ffi.cpp:1420-1436` beside `OnScopeCreated` (ownership-matrix row 8); F-A4-04 C++ half — one named `IsDormant(record)` helper in the membership owner; F-SWARM-03 comment-level linkage-rationale fix (`-Bsymbolic-functions` change itself owner-gated).

Sequencing note: CR-02 lands before any WR-05 receive-gating (owner-gated behavior change) so the projection the gate consults is trustworthy.

### 2.2 Phase 4.3 (reshape) — "Dart Single-Homing on Pushed State"

1. F-A4-01/03: capability predicates + MEMB-05 gate single-home in Dart on the pushed role/flag state (label-keyed comparisons deleted). Default route payload-preserving; the capability-push (additive proto fields stamped by C++) is the owner-gate alternative that would actually remove the rule from Dart — payload change, axis 2.
2. F-A4-04 Dart half: dormancy predicate — ONE decode-home replacing the three widget-local re-derivations.
3. F-A4-02 D-03 divergence ruled FIRST (hide-by-design vs mirror-authority), then one home; interim: document the divergence at the Dart site.
4. F-A4-06 verify-then-fix: confirm Flutter maxLength counting semantics before any cap change; then single authority or a tripwire on the literal 64.
5. F-A4-07 corpus test pinning Dart regex ↔ C++ redeem parse (low priority); F-A4-05 Dart half (topic-grammar consumption) per the 4.2 scope note — unchanged interpolated derivation unless the owner sanctions a pushed per-room topic field (payload change).
6. F-A4-11: scaffold-bump hook recorded (regenerate composites + analyze + test on any scaffold change).

### 2.3 Phase 4.4 (reshape) — "Enforcement Gate on the Reproducible Baseline"

1. SC1–SC3 stand as satisfied by `test_gcs_room_session` (D-33; 4.1-VERIFICATION already defers the formal target onto it) — confirmed, with executed evidence strengthened by F-A5-09.
2. SC4 unchanged in intent, flagged in kind: the builder export (`gcs_membership.cpp:271/:307/:331` out of the anonymous namespace, via `gcs_membership.hpp`) is a **public-contract widening** — proceed only with the owner's sanction (payload-adjacent, axis 2); then the prod-vs-helper tripwire closes coupling-audit row 6.
3. SC5 replaced by the MINIMUM REPRODUCIBLE BASELINE (section 3) — the gate asserts only what can actually run; the "13/13" count corrected to 14 (13 gtest binaries + the dart ctest leg; F-A5-04).
4. Gate-design constraints recorded: multinode pair scoped out until F-A5-05 is fixed (re-land PR #28 loopback + diagnose residual transport failure); Windows dart leg tracked, not gated (F-A5-08); any new ctest-registered gate automatically rides the existing OSX/Linux/Windows-Release CI lanes (F-A5-07); clang-tidy/coverage automation vs manual-only record is an owner decision (F-A5-06).
5. If the owner folds D-37's codec move here (instead of a new phase): the F-A2-01 regression proofs attach (payload-byte golden diff, event-order golden, ffigen regen byte-compare).

---

## 3. MINIMUM REPRODUCIBLE BASELINE (from A5 — the plan's gate)

Honest preconditions: local compile gates need the workspace repair (F-SWARM-04/F-A5-02); CI gates need a pushed ref and obey the no-blind-runs policy.

- **Tier 0 — git-level, zero dependencies (run always):**
  `git diff --stat c56bc17..HEAD -- src/ffi/gcs_core.h src/proto/ src/lib/` is empty; frozen error-string set diff vs `git show c56bc17:src/ffi/gcs_core_ffi.cpp` is 25/25 identical (method per 4.1-VERIFICATION.md:103).
- **Tier 1 — local, existing binaries (precondition: the F-A5-09 string-provenance check, or rebuild after repair):**
  `./build/OSX/Debug/gcs_test/test_gcs_room_session` 12/12; policy filters `test_gcs_entities --gtest_filter="*NamePolicy*"`, `test_gcs_messaging --gtest_filter="*TextPolicy*"`, `test_gcs_membership --gtest_filter="*RankPolicy*"`.
- **Tier 2 — full regression (workspace repair OR a CI run of the ref; blocks adapter-touching merges):**
  `ninja -C build/OSX/Debug && ctest --test-dir build/OSX/Debug --output-on-failure` at **14/14 expected** (13 gtest binaries + `test_gcs_ffi_dart`), explicitly including `test_gcs_ffi` 21/21 with the two never-executed delegation tests (`:759`, `:781`), plus `test_gcs_ffi_sdk` and `test_gcs_ffi_coldboot`; CI equivalent: Release Build CI ctest lanes green on the ref (workflows download their own deps — immune to F-A5-02).
- **Scope exclusions recorded:** multinode pair gated separately until F-A5-05 resolves; Windows dart leg tracked, not gated.

Tier 2 is the instrument that converts F-A5-01 (zero executed adapter evidence) into proof; it is a precondition for any merge/PR of Phase 04.1 work regardless of the branch-strategy ruling.

---

## 4. Recovery Classification — durable-identity vs fresh-snapshot (every restart/persistence finding)

| Finding | Class | Consequence |
|---|---|---|
| CR-07 (recorded-deferred in Phase 4 ROADMAP): room keys live in a process-local store — a second process, or a restart without the invite material, cannot decrypt room key material | **Durable-identity gap** | Identity/key material must survive restart for rooms to remain usable; no Phase 4 requirement depended on it, which is why it was deferrable — but every later phase that assumes persistent room access (5 moderation history, 6 bot participation) inherits this gap. Owner-gate risk-disposition row. |
| CR-02 stale derived-join projection after leave/delete | **Fresh-snapshot-recoverable** | Durable records (leave, tombstones) are correct; the in-memory registry is recomputed at the next `gcs_init` (:1134). Only the live session window is wrong — restart self-heals, which is exactly why the defect escaped the lib suite (Test 8 covers manual refresh only). |
| WR-01 registry/projection desync under concurrent refresh | **Fresh-snapshot-recoverable** | Memory-only inconsistency; recomputed at init. The heal (option a) removes the window rather than relying on restart. |
| WR-02 exit-path teardown ignores the bounded-drain result | **Fresh-snapshot (process exit)** | The hazard is use-after-free DURING teardown, not state loss; the next boot is a fresh snapshot by design. The fix restores the abandon-on-timeout contract so exit cannot corrupt in-flight work; no durable state is at risk either way. |
| WR-03 unpaired `GeniusSDKShutdown` on 2 of 3 init-failure paths | **Fresh-snapshot with repair** | A failed init must leave a CLEAN fresh state for re-init; today an orphaned booted node (threads, wallet, libp2p port) survives with `g_sdkBootedHere` desync, so a re-init can take the reuse-if-externally-booted path over a half-dead node. The `failInit` pairing restores deterministic fresh-snapshot semantics on every failure path. |
| WR-05 receive funnels ungated (evicted/left rooms still decrypted, pushed, archived) | **Fresh-snapshot does NOT repair the durable half** | The gating miss is per-message (memory), but the heal funnel ARCHIVES unjoined rooms — durable history records that should not exist keep accumulating; a restart does not clean them. The fix stops new writes; any cleanup of already-archived unjoined-room history is a separate owner-gate question. |

---

## 5. Dependency Notes for Later Phases

- **Phase 5 (Moderation):** tombstone-based delete/kick/ban depends on the derived-join projection being trustworthy at the moment authority changes — CR-02's recompute-after-mutating-op is a hard prerequisite (a kicked user must not remain joined-and-sending, the exact failure CR-02 describes for leave). Kick/ban interact with eviction (ownership row 6) and with WR-05's receive gating (a banned rejoiner must stop receiving); sequence moderation after the reshaped 4.2 corrections. CR-07's durable-identity gap bounds moderation history visibility across restarts.
- **Phase 6 (GCS Bot):** the bot is a participant that joins rooms — it consumes the same RoomSession join predicate and D-07 listen-then-broadcast ordering (ownership rows 1, 6); `autoAnswer` policy reads room state through the entity owner. Bot message flow rides the same receive funnels WR-05 gates, and capability-first Expert Model routing assumes membership/role facts are authoritative — i.e., the 4.3 single-homing direction (C++ authority, Dart displays) extended to the bot's consumers. Sequence after 4.2; can overlap 4.3.
- **Phase 7 (Discovery):** the lobby publishes space existence on a topic — the topic grammar must have its single home first (reshaped 4.2 SC3/WR-04) so the lobby prefix lands in one place; join-from-lobby exercises the derived-join recompute path (auto-join on join), so CR-02's fix is again a prerequisite. Public/private visibility is a pushed-state display decision — keep the classification in the C++ owner per the Dart-predicate doctrine (4.3 pattern).

---

## 6. What This Document Does NOT Do

- It schedules no implementation, edits no ROADMAP/STATE text, and dispatches no phase. Task 8 (OWNER-GATE) is the terminal deliverable; downstream work exists only after the owner rules on all four axes (risk disposition · payload changes · storage ownership · branch strategy).
- It preserves, by construction, the decentralized peer architecture, the generated native FFI, the existing C ABI, payload bytes, error strings, and event ordering in every behavior-preserving item; the only wire-visible items anywhere above (CR-02 RoomList push ordering; D-38 kind namespace; capability-push proto fields; SC4 builder export as contract widening; WR-05 receive behavior) are explicitly routed to the owner gate rather than scheduled.

---

## Verify (post-write, executed)

```
$ grep -cE "4\.2|4\.3|4\.4" REVISED-PLAN.md          -> present (all three)
$ grep -c "durable-identity\|fresh-snapshot"          -> recovery classification present
$ grep -c "MINIMUM REPRODUCIBLE BASELINE"             -> >= 1 (section 3)
$ read-only gate                                       -> clean / 0
```

*Proposed 2026-12-04 against pinned refs GCS 26077d0 / develop 42c2140 / baseline c56bc17 / swarm b2cb9d6 / GDA a131d66. This file and SYNTHESIS.md are Task 6's only writes. The plan ends at the owner gate.*
