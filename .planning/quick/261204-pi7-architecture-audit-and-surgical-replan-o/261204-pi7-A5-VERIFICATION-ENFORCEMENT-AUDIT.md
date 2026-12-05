# A5 — Verification & Enforcement Inventory: the Real Test Baseline and the Enforcement Gaps

**Domain:** Verification & enforcement (test targets/linkage, executed-evidence adjudication, enforcement-gate census)
**Date:** 2026-12-04
**Executing agent/model:** Claude (GSD phase researcher instance, glm-5.3)
**Repo:** GeniusVentures/GeniusCognitiveSystem @ `26077d069443afc78d04941a445cba78639ce3a6` (branch `gsd/phase-04.1-room-session-service`)

## Pre-flight (verbatim)

```
$ git rev-parse HEAD
26077d069443afc78d04941a445cba78639ce3a6
$ git submodule status GNUS-NEO-SWARM src/app/scaffold
 b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3 GNUS-NEO-SWARM (heads/gsd/quick-remove-gqhsm)
 8ada743fbb61aecf727dbb78acc9cf29cbc54ff5 src/app/scaffold (v1.1-225-g8ada743)
$ git status --porcelain -- src/ test/ CMakeLists.txt cmake/ docs/ .github/ GNUS-NEO-SWARM gendoc.yml gendoc-template wrangler-ask.toml llms-meta.json .gitmodules .clang-format .clang-tidy
(empty — clean)
$ git submodule status | grep -c '^+'
0
$ git rev-parse origin/develop
42c214099e472351573d0d9b13db3707b1f8bc7d
```

Read-only gate: **PASS** (re-run after artifact write; see Footer). No builds, configures, or test executions were performed by this audit — every runtime claim below is attributed to its recorded executor or to static string/mtimes evidence gathered read-only.

**Pins used:** GCS `26077d0` · develop `42c2140` · baseline `c56bc17` · binary-build-era commits `d9f93f5` (04.1-02, Nov 3 16:28), `22798f1` (Nov 3 16:40), `bf72577` (04.1-03 test pinning, Nov 4 12:36) · swarm `b2cb9d6` · unmerged fix `2f439c3` (PR #28).

---

## Part 1 — Test-Target Inventory (test/CMakeLists.txt at 26077d0)

13 `gcs_test()` registrations (test/CMakeLists.txt:101,106,109,113,117,120,124,129,134,138,142,152,173). Test tree is wired only when `BUILD_TESTS=ON` (default **FALSE**) via `cmake/CommonBuildParameters.cmake:596,623-627` into binary dir `gcs_test`.

| # | Target (test/CMakeLists.txt) | Linked libs | Lane | What it actually proves | Producer-consumer vs shadow path |
|---|---|---|---|---|---|
| 1 | `test_gcs_storage` (:101) | gcs_storage; neoswarm_common; sgns::crdt_globaldb | lib | GcsGlobalDb lifecycle direct (D-25 move) | real component |
| 2 | `test_gcs_global_db_sdk` (:106) | same + OWN_MAIN | lib | SDK handler-clobber regression; skips when node can't boot | real, env-gated |
| 3 | `test_gcs_core_smoke` (:109) | gcs_core;gcs_storage;neoswarm_common | lib | CoreSession lifecycle + topic Put/Get over injected port-0 pubsub | real seam (injected) |
| 4 | `test_gcs_entities` (:113) | gcs_core;gcs_storage;neoswarm_common | lib | EntityStore CRUD/derived-join/tombstone/restart | real seam |
| 5 | `test_gcs_crypto` (:117) | gcs_core;gcs_storage;neoswarm_common | lib | stateless OpenSSL adapter units | real, no fixture |
| 6 | `test_gcs_messaging` (:120) | gcs_core;gcs_storage;neoswarm_common | lib | send/receive/history/dedupe + both-path opacity | real seam |
| 7 | `test_gcs_messaging_multinode` (:124) | gcs_core;gcs_storage;neoswarm_common | lib | cross-node delivery over REAL GossipSub, 2 nodes/1 process | real transport — CI-fragile (F-A5-05) |
| 8 | `test_gcs_membership` (:129) | gcs_core;gcs_storage;neoswarm_common | lib | roster, 5-tier matrix, invite mint/redeem, D-03, D-07 | real seam, **signs via helper mirror** (F-A5-03) |
| 9 | `test_gcs_room_session` (:134) | gcs_core;gcs_storage;neoswarm_common — **no gcs_ffi (D-33, comment :130-133)** | lib | 12 cases over injected registrar: registry, derived joins/leave/eviction, 3 denials | real CoreSession/EntityStore/Membership (4.1-VERIFICATION.md:83) |
| 10 | `test_gcs_membership_multinode` (:138) | gcs_core;gcs_storage;neoswarm_common | lib | remote roster convergence over REAL GossipSub | real transport — CI-fragile (F-A5-05) |
| 11 | `test_gcs_ffi` (:142) | gcs_ffi;gcs_proto + OWN_MAIN | **ffi** | C-ABI smoke: config failure classes, arg validation; 21 TEST_F incl. the two 04.1 delegation cases (:759 `JoinTopicRejectsExtraSlashAndOverlongTopics`, :781 `SendTextRejectsUnjoinedRoom`) — **never executed** (F-A5-01) | production dylib |
| 12 | `test_gcs_ffi_sdk` (:152) | gcs_ffi;gcs_storage;... + OWN_MAIN, MSVC /FORCE:MULTIPLE (:164-166) | **ffi** | CR-01 persistence regression, 2 sessions 1 db_path | production dylib |
| 13 | `test_gcs_ffi_coldboot` (:173) | gcs_ffi;gcs_storage;... + OWN_MAIN | **ffi** | lone-app cold boot (2026-09-19 UAT bug) | production dylib |

Plus one non-gtest ctest registration per desktop platform: `test_gcs_ffi_dart` (cmake/OSX/tests.cmake:14-20; identical in cmake/Linux/ and cmake/Windows/) — runs `flutter test test/gcs_native_port_smoke_test.dart` with `GCS_FFI_LIBRARY=$<TARGET_FILE:gcs_ffi>`, gated on `BUILD_TESTS AND FRONTEND_TESTS_ENABLED AND TARGET gcs_ffi`. So a ctest-platform workspace enumerates **12 (develop) / 13 (this branch) gtest binaries + 1 dart leg**; the last configured local tree (build/OSX/Debug/gcs_test/CTestTestfile.cmake, Nov 3 16:38) enumerates exactly the 13 gtest binaries.

**Linkage verdict (D-33):** 10 targets are lib/storage-only; exactly 3 link `gcs_ffi` (:142,:152,:173). `gcs_core` itself is 6 lib TUs with `target_include_directories(gcs_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})` = all of `src/` on the public include path (src/CMakeLists.txt:4-15) — see F-A5-03 note for the fence implication. `gcs_ffi` = SHARED, links `gcs_core gcs_proto` PRIVATE (src/ffi/CMakeLists.txt:2-19).

**Shadow-path census (coupling-audit row 6 re-check):** production canonical builders are anonymous-namespace in `src/lib/gcs_membership.cpp` (`InviteIssuerPayload` :271, `MemberIssuerPayload` :307, `MemberLeavePayload` :331; anon namespace :40-336) and are **not exported in gcs_membership.hpp** — unreachable from any test. Mirrors: `test/test_gcs_member_helpers.hpp:20-25` ("Mirrors `MemberIssuerPayload` and `MemberLeavePayload` … This is the ONE test-side implementation (invariant 11)") and `test/test_gcs_invite_helpers.hpp:16-22`. Consumers: test_gcs_membership.cpp (4 builder refs), test_gcs_membership_multinode.cpp (3). `grep -rn "gcs::MemberIssuerPayload\|gcs::InviteIssuerPayload\|gcs::MemberLeavePayload\|Membership::Build" test/` → **empty: no tripwire test compares prod builders to helpers** (Phase 4.4 SC4 unmet today, as designed — it is 4.4 scope). Qualification of the coupling audit's "drift is undetectable" (.planning/notes/whole-project-coupling-audit.md row 6): an *implicit* positive control exists — test_gcs_membership.cpp:470-475 (`SignedSeedIsAdmitted`: "The helper signs the SAME canonical payload production verifies, so this case fails if they drift") — which catches helper↔prod-verifier format drift, but NOT a prod mint-path divergence that keeps helper-signed fixtures valid; a byte-level pin still requires exporting the builders (4.4 SC4's own precondition: "The production builders are reachable from the lib-only target without the FFI").

---

## Part 2 — Named Test Baseline Adjudication

**The claim under test:** ROADMAP 4.1 SC5 — "`ctest --test-dir build/OSX/Debug` passes 13/13 (plus the new lib-only room-session suite) and the Flutter suite passes" (.planning/workstreams/app/ROADMAP.md:251; cf. :305 for 4.4's phrasing).

### 2.1 What IS reproducible today (evidence I saw or re-derived read-only)

| Baseline element | Evidence | Strength |
|---|---|---|
| `test_gcs_room_session` 12/12 from on-disk binary | Binary `build/OSX/Debug/gcs_test/test_gcs_room_session` dated Nov 3 16:41; run recorded `[PASSED] 12 tests`, exit 0, 2026-11-30 by the verifier (4.1-VERIFICATION.md:43,:99). **Binary↔HEAD identity re-proven by this audit without execution:** `git diff d9f93f5..26077d0 -- src/lib/` is empty (lib unchanged since the binary's build era) and `grep -a` finds all of HEAD's case names embedded in the binary — including the two denial cases committed *after* the binary's mtime (`PremembershipScopeIsUngated`, `SendTextDenialNeedsMemberAndIgnoresUnknownTopics`, added by `bf72577` Nov 4 12:36, present in binary with 19 string hits each; full 12-name source list at test_gcs_room_session.cpp:315-669). The Nov-4 commit content was finalized in the Nov 3 16:40 worktree (file mtime) before the 16:41 link — 4.1-VERIFICATION.md:108's citation covered only `src/lib`; this closes its gap. | HIGH — fresh static corroboration of a recorded green run |
| ABI/proto/lib freeze vs behavior baseline | `git diff --stat c56bc17..26077d0 -- src/ffi/gcs_core.h src/proto/ src/lib/` → empty (re-run by this audit; planner anchor 1 confirmed) | HIGH — re-derived first-hand |
| Frozen error-string set 25/25 vs c56bc17 | Verifier-recorded (4.1-VERIFICATION.md:103); method is git-only and re-derivable read-only | MEDIUM — recorded, not re-run here |
| Plan-01 policy spot-tests (entities/messaging/membership filters) | Verifier-executed 2026-11-30, binaries Nov 3, sources unchanged since (last-touch commits 22798f1 Nov 3 16:40 / earlier) (4.1-VERIFICATION.md:100-102) | MEDIUM — recorded; binary/source lineage checks out |
| Flutter suite | Executor-recorded 81 passed / 1 skipped, 2026-11-30 (04.1-04-SUMMARY.md:107,:137); flutter 3.41.9 + dart 3.11.5 on PATH; codegen present (`src/app/lib/generated/chat/` populated). **Weak for the adapter half:** the native-port test self-skips without `GCS_FFI_LIBRARY` (4.1-VERIFICATION.md:15-16) | MEDIUM — recorded; runnable in principle; not re-executed (read-only audit) |
| develop tree full CI matrix | Run 47462194272 (Release Build CI, develop push 42c2140, 2026-12-05T01:34Z): **all 14 legs success**, incl. Linux/OSX/Win-Release ctest legs (read-only `gh run view` — inventory only, nothing triggered) | HIGH for develop — but develop **lacks all 4.1 code** (12 test targets at `git show 42c2140:test/CMakeLists.txt`) |

### 2.2 What is NOT reproducible today (and why)

| Missing evidence | Root cause (verified read-only) |
|---|---|
| Any compile of the Nov 30 adapter (`gcs_core_ffi.cpp`, `test_gcs_ffi.cpp`, both mtime Nov 30 15:08) | Workspace configure blocker, re-confirmed: `../thirdparty/build/OSX/Debug/{protobuf,ipfs-pubsub,ipfs-lite-cpp,cares,libssh2,wallet-core,shaderc}` contain only `src/`+`tmp/` stamps; `rocksdb` has `lib/` but no `include/`; MNN and GTest trees intact; `GeniusAccount.hpp` (included at src/ffi/gcs_core_ffi.cpp:32) exists in **no** install tree nor in the GNUS-NEO-SWARM checkout (`find` both, empty); old SuperGenius install layout absent from `../SuperGenius/build/OSX/Debug/`. Matches 4.1-VERIFICATION.md:10,:141-145 and 04.1-04-SUMMARY.md:99 (breakage date 2026-11-09). |
| `test_gcs_ffi` with the two delegation tests; `test_gcs_ffi_sdk`; `test_gcs_ffi_coldboot`; dart native-port leg against the new dylib | On-disk `test_gcs_ffi` binary and `libgcs_ffi.dylib` both dated **Nov 3 16:31** — 27 days stale vs the Nov 30 sources. **And no CI run has ever built this branch:** `gh run list` (read-only) shows zero runs for `gsd/phase-04.1-room-session-service`; no open PR carries it (`gh pr list`: #26/#24 open on other branches, #28 closed). Zero executed runtime evidence for the rewired adapter, anywhere. |
| Full local `ctest` ensemble (13 binaries + dart leg) | Same configure blocker (a `ninja` rebuild is required to refresh stale binaries) |
| clang-tidy gate | No `clang-tidy` binary on PATH (re-probed; matches 04.1-04-SUMMARY.md:119), no compile DB without configure |
| Multinode suites in CI | Known-failing lane even with the unmerged fix — see F-A5-05 |

### 2.3 Adjudication (plain statement)

ROADMAP SC5's C++ half is **not satisfiable on this machine today** and was never satisfied for the final Nov 30 tree by any instrument, local or CI. The honestly reproducible baseline is: the lib-boundary half (executed 12/12 room-session + policy tests from binaries this audit provenance-checked against HEAD, plus git-level freeze proofs), and — separately — a fully green 14-leg CI matrix that exercised only the pre-4.1 develop tree. The adapter half (three ffi-linked suites, 21+ cases incl. the two new delegation tests, and the dart native leg) has **zero executed runtime evidence**. The flutter half is recorded-green but structurally blind to the changed code (self-skipping native test).

**Owner actions that repair it (in rising cost):** (a) route the build through CI — the workflow downloads its own prebuilt thirdparty/SuperGenius/GeniusSDK releases (.github/workflows/cmake.yml:389-674) and is therefore immune to the local thirdparty breakage; requires pushing the branch / opening a PR (subject to the project's no-blind-runs and code-review-before-PR rules); or (b) rebuild the local thirdparty OSX/Debug installs + SuperGenius export layout per 4.1-VERIFICATION.md:143, then `ninja -C build/OSX/Debug && ctest --test-dir build/OSX/Debug --output-on-failure`.

---

## Part 3 — Enforcement Census (what gates exist, what is missing)

### 3.1 Local tooling (probed 2026-12-04)

| Tool | State | Note |
|---|---|---|
| clang-format | **present** (23.1.5) + `.clang-format` at root (Oct 2) | manual discipline only — no automation anywhere |
| clang-tidy | **ABSENT** (not on PATH); **no root `.clang-tidy`** — the only `.clang-tidy` in the tree is inside GNUS-NEO-SWARM/ | CLAUDE.md's "Required `.clang-tidy` checks" is currently unenforceable (no config, no binary, no lane) |
| cmake 4.4.5 / ninja 1.13.2 / ctest 4.4.5 | present | configure still blocked by deps, not tools |
| flutter 3.41.9 / dart 3.11.5 | present | matches CI pin (cmake.yml:800) |
| gcovr / lcov | **ABSENT** | the "≥80% coverage" directive (global CLAUDE.md) has no local instrument; no CI coverage lane either |

### 3.2 CI workflows (inventory only — nothing triggered, rerun, or cancelled)

| Workflow | Trigger | What it builds/tests | Covers a lib-only target? | Covers a payload tripwire? |
|---|---|---|---|---|
| `.github/workflows/cmake.yml` (Release Build CI, 1017 lines) | push/PR → develop/main (paths-ignore `.github/**`, docs, `.planning/**`, llms-meta; :3-24) + dispatch | 14-leg matrix (Android/iOS/OSX/Linux×2 ABI/Windows × Debug/Release) on **self-hosted runners only** (:115-140, no hosted fallback); downloads prebuilt thirdparty/zkLLVM/SuperGenius/GeniusSDK releases; `BUILD_TESTS=ON` on OSX(:829)/Linux(:848)/Windows(:853) only — Android/iOS cross-compiles have no tests (D-08); ctest: Linux under dbus keyring wrapper (:871-884), OSX plain (:886-889), **Windows Release only** (:934-937) | **Yes, automatically** — any target registered in test/CMakeLists.txt joins the same ctest invocation on all three lanes | Only as a ctest-registered test; no dedicated lane |
| `.github/workflows/deploy.yaml` (72 lines) | push → main + dispatch | Docs deploy to Cloudflare Pages + custom-domain verification | No (no code build) | No |
| `.github/workflows/oss-scanner-build.yml` (42 lines) | PR touching `.oss-scanner/**` or itself + dispatch | Docker scanner build; **offline `ctest -R "^test_gcs_crypto$"` inside the image** (:35-42) — the only workflow-embedded gcs test gate, narrowly triggered | No | No |

Notable lane facts: a TEMP diagnostics step for the failing Windows dart leg exists (cmake.yml:891-932, "remove once test_gcs_ffi_dart passes") — the dart ctest leg is a known-failing lane on Windows Release; docs/planning-only pushes skip the matrix entirely (docs-gate :142-239), so this audit's eventual docs commit will not consume runners. **No workflow and no hook runs clang-format, clang-tidy, or coverage** (grep over `.github/workflows/` empty; no `.pre-commit-config.yaml`, no hooks path).

### 3.3 Phase 4.4 scope vs today (ROADMAP.md:294-307)

| 4.4 Success Criterion | State at 26077d0 |
|---|---|
| SC1 lib-only target linking gcs_core without gcs_ffi, registered in ctest | **Already true** — `test_gcs_room_session` (test/CMakeLists.txt:134, D-33); 4.1-VERIFICATION.md:22-23 records the deferral of the *formal* 4.4 target onto this existing suite |
| SC2 lifecycle driven through lib alone | Substantially true (12 cases, real CoreSession/EntityStore/Membership) — pending SC5-style executed confirmation of the final tree |
| SC3 room-session tests run in the lib-only target, not only FFI-level | True as built |
| SC4 canonical-payload tripwire comparing prod builders vs helper mirrors | **Not started** — no tripwire exists (Part 1); prod builders still anonymous-namespace (gcs_membership.cpp:271,:307,:331), i.e. unreachable, which SC4's own text says must change |
| SC5 full regression green (13/13 pre-existing + new lib-only target) + flutter | **Not executable today** (Part 2); also the count is off by one — see F-A5-04 |

---

## Findings Ledger

| ID | Severity | Claim | Evidence (repo@SHA file:line) | Attribution | Smallest correction | Regression proof required | Blocked integration |
|---|---|---|---|---|---|---|---|
| F-A5-01 | **Warning** | The Nov 30 rewired adapter has zero executed runtime evidence anywhere: local binaries predate it by 27 days and the branch has never been CI-built | GCS@26077d0: binaries `build/OSX/Debug/gcs_test/test_gcs_ffi`, `libgcs_ffi.dylib` mtime Nov 3 16:31 vs `src/ffi/gcs_core_ffi.cpp`, `test/test_gcs_ffi.cpp` mtime Nov 30 15:08; develop-diff `git diff 42c2140..26077d0 -- test/` shows test_gcs_ffi.cpp +47; `gh run list` / `gh pr list` (read-only, 2026-12-04): no run or PR for the branch; corroborates 4.1-VERIFICATION.md:47,:70,:84 | 04.1 develop-diff (rewiring) × environment (no instrument) | Build+run `test_gcs_ffi` (CI route is cheapest — workflows are dep-self-sufficient) | `test_gcs_ffi` 21/21 incl. `JoinTopicRejectsExtraSlashAndOverlongTopics` (:759) and `SendTextRejectsUnjoinedRoom` (:781); `test_gcs_ffi_sdk`, `test_gcs_ffi_coldboot`; dart leg with `GCS_FFI_LIBRARY` set | SC5 closure; CPLX-01/02/03 elevation to suite-verified; any 4.2+ work that assumes the adapter contract |
| F-A5-02 | **Warning** | Workspace configure blocker independently re-verified read-only: named thirdparty install trees are stamp-only; GeniusAccount.hpp unresolvable | `../thirdparty/build/OSX/Debug/{protobuf,ipfs-pubsub,ipfs-lite-cpp,cares,libssh2,wallet-core,shaderc}` = `src/`+`tmp/` only; `rocksdb` = `lib` w/o `include`; `find ../thirdparty/build -name GeniusAccount.hpp` empty; `find GNUS-NEO-SWARM` empty; src/ffi/gcs_core_ffi.cpp:32 `#include "account/GeniusAccount.hpp"`; matches 4.1-VERIFICATION.md:10 and 04.1-04-SUMMARY.md:99 (broken since 2026-11-09) | Environment (pre-existing, not 04.1) | Owner repairs installs or the gate routes through CI (Part 2.3) | `ninja -C build/OSX/Debug` configures+builds | All local compile/test gates |
| F-A5-03 | **Warning** | No canonical-payload tripwire exists; prod builders unreachable from tests, so 4.4 SC4 requires an export (a public-contract change) | GCS@26077d0 src/lib/gcs_membership.cpp:271,:307,:331 (anon ns :40-336, absent from gcs_membership.hpp); test/test_gcs_member_helpers.hpp:20-25; test/test_gcs_invite_helpers.hpp:16-22; tripwire grep over test/ empty; positive control test_gcs_membership.cpp:470-475; coupling-audit row 6 (.planning/notes/whole-project-coupling-audit.md, mirror row + recommendation "tripwire test comparing prod canonical payloads vs the test-helper mirrors") | Mirror pattern inherited; helper consolidation is 04.1 develop-diff (`22798f1`) | Export builders via gcs_membership.hpp + one comparison test (4.4 SC4 as written) | New tripwire fails when either side alone changes | Phase 4.4 SC4; wire-format pin for any D-38-class change |
| F-A5-04 | Info | ROADMAP SC5 test-count arithmetic is off by one against every pin: "13/13 pre-existing plus the new lib-only target" — actual: 12 pre-existing at develop, 13 total at HEAD (room_session included), +1 dart ctest leg on desktop platforms = 14 expected on this branch | GCS@42c2140 test/CMakeLists.txt (12 `gcs_test(`); GCS@26077d0 (13); cmake/OSX/tests.cmake:14-20 (dart leg); CI log run 45738001734 OSX Debug shows "12/13" on a develop-based tree; ROADMAP.md:251,:305 | Planning-doc wording (phase insertion, pre-execution) | Correct ROADMAP counts when reshaping 4.4 (REVISED-PLAN scope) | None (doc fix) | A future gate that asserts "14 tests" from the current text would mis-count |
| F-A5-05 | **Warning** | Multinode suites are a known CI-failing lane and the fix is closed-unmerged: HEAD still binds 0.0.0.0; even the fix branch failed 7 legs with transport errors | GCS@26077d0 test/test_gcs_messaging_multinode.cpp:58 and test/test_gcs_membership_multinode.cpp:57 (`kListenIp = "0.0.0.0"`); PR #28 (`fix/multinode-listen-loopback`, commit 2f439c3) CLOSED not merged; run 45738001734 failure legs incl. OSX Debug ctest `test_gcs_messaging_multinode` FAILED (`LiveDeliveryAndHistoryConvergeAcrossNodes`, `AtRestOpacityBothSides`; GossipPubSub "Failed to get addresses from peer repository" / "Address monitoring timer error") | Inherited tests (Oct 2) × runner environment | Re-land the loopback fix AND diagnose the residual transport failure before gating on multinode in CI | Multinode green on ≥1 CI lane | Any full-matrix gate; 4.4 SC5 as written |
| F-A5-06 | **Warning** | The CLAUDE.md verification gates for clang-tidy (and coverage) have no enforcement mechanism: no root config, no local binary, no CI lane, no hook | Root tree has `.clang-format` only; `.clang-tidy` only at GNUS-NEO-SWARM/.clang-tidy; clang-tidy/gcovr/lcov not on PATH (re-probed); grep `.github/workflows/` for clang-format\|clang-tidy empty; 04.1-04-SUMMARY.md:119 | Pre-existing gap (repo-wide) | Add a tidy config + lane, or record the gate as manual-only — owner decision (gate-scope, not this audit's voice) | Lane green on a docs-plus-config change | "Verification is a gate, not a promise" (CLAUDE.md) for tidy/coverage |
| F-A5-07 | Info | CI inventory: cmake.yml gates builds+ctest on 3 of 5 platforms (Windows Debug has no ctest; Android/iOS none); deploy.yaml gates docs only; oss-scanner-build.yml gates one offline crypto test on a narrow path trigger | GCS@26077d0 .github/workflows/cmake.yml:829,:848,:853,:871-889,:934-937; deploy.yaml:3-16; oss-scanner-build.yml:3-9,:35-42; develop@42c2140 full-matrix success run 47462194272 (all 14 legs, read-only view) | Inherited infrastructure | None (inventory); revised plan should say which lane a gate rides | n/a | Phase 4.4 gate design |
| F-A5-08 | Info | The dart ctest leg (`test_gcs_ffi_dart`) is registered on all three desktop lanes and is the only instrument that runs the flutter native-port test against the built dylib; it is a known-failing lane on Windows Release (TEMP diagnostics step in CI) | GCS@26077d0 cmake/{OSX,Linux,Windows}/tests.cmake:14-20; .github/workflows/cmake.yml:891-932; src/app/test/gcs_native_port_smoke_test.dart exists; codegen present src/app/lib/generated/chat/ | Inherited (01-05 Task 4) + CI-diagnostics addition | Resolve or scope the Windows dart leg when reshaping 4.4 | Dart leg green on ≥1 lane | Flutter-side adapter evidence (stronger than the self-skipping local run) |
| F-A5-09 | Info | Verifier binary-validity claim corroborated and strengthened: the executed 12/12 room-session binary provably contains HEAD's full 12-case suite (incl. denial tests committed Nov 4 after the binary's mtime — content predates commit) | Binary string evidence (grep -a, all 12 names incl. `bf72577`'s cases, 7-19 hits each); `git diff d9f93f5..26077d0 -- src/lib/` empty; file lineage: src/lib/gcs_room_session.cpp last touched d9f93f5 (Nov 3 16:28), suite last touched bf72577 (Nov 4 12:36), binary mtime Nov 3 16:41 | Evidence-quality finding on 04.1's verification record | None — record stands | None | None |

---

## Coverage Table (brief → answered)

| Assigned question | Answer | Pointer |
|---|---|---|
| Every registered test target + linked libraries (gcs_ffi vs lib-only, D-33) | 13 targets; 3 ffi-linked (:142,:152,:173); 10 lib-only incl. test_gcs_room_session (:134, D-33) | Part 1 table |
| What each suite proves; producer-consumer vs shadow path | Per-target column; shadow = canonical-payload helper mirrors only; no tripwire; positive-control qualification | Part 1 + F-A5-03 |
| Confirm no tripwire test compares prod builders to helpers | Confirmed — grep empty; builders anon-namespace/unreachable | F-A5-03 |
| Adjudicate ROADMAP SC5 ("ctest 13/13 + flutter green") vs 4.1-VERIFICATION reality | SC5 not satisfiable today; reproducible half vs non-reproducible half named with evidence; owner repair paths stated | Part 2 |
| Re-verify configure blocker cheaply, read-only (no configure attempt) | Done: install trees stamp-only, GeniusAccount.hpp absent everywhere, SuperGenius layout gone | Part 2.2 / F-A5-02 |
| Which baseline IS reproducible (12/12 lib suite, 25/25 strings) and which is NOT | Named, with provenance checks I re-derived (binary↔HEAD string proof; freeze diffs re-run) | Part 2.1/2.2, F-A5-09 |
| Enforcement census: clang-format/clang-tidy per CLAUDE.md; the three CI workflows — what each builds/tests; would a lib-only target or payload tripwire be covered | Tools probed; all three workflows read in full; lib-only target auto-covered by ctest lanes; tripwire covered only if ctest-registered; no lint/coverage automation exists | Part 3, F-A5-06/F-A5-07 |
| What is missing vs Phase 4.4 scope today | SC1-SC3 substantively present; SC4 not started (needs builder export); SC5 blocked by baseline + off-by-one count + multinode lane | Part 3.3, F-A5-04/F-A5-05 |
| CI policy: inventory only, nothing triggered | Honored — all gh usage was `run list` / `run view` / `pr list` (read-only) | Part 3.2 |
| Mark stale binaries, disabled lanes, missing tools, device-only checks accurately | Stale: test_gcs_ffi + dylib (Nov 3) vs sources (Nov 30); test_gcs_storage/global_db_sdk (Oct 18). Disabled/absent lanes: Windows Debug ctest, Android/iOS tests, tidy, coverage, dart-leg-on-Windows failing. Missing tools: clang-tidy, gcovr, lcov. Device-only/self-skipping: flutter native-port test without GCS_FFI_LIBRARY | Parts 1-3 |

---

## Synthesis-Ready Block

### Suggested dispositions (for SYNTHESIS.md)

- **F-A5-01** → feeds SC5's "unverified adapter half" row and the branch-strategy axis (the single largest evidence hole on the branch).
- **F-A5-02** → infrastructure pre-condition row; recommend the revised plan NOT gate on local-workspace repair where CI can substitute.
- **F-A5-03** → Phase 4.4 reshape input: SC4 is the one 4.4 criterion requiring a public-contract change (builder export) — flag for owner gate as a payload-adjacent decision.
- **F-A5-04/F-A5-08** → 4.4 text corrections (test-count, dart-lane scoping).
- **F-A5-05** → gate-design constraint: multinode excluded or fixed-first in any CI-based regression gate.
- **F-A5-06** → enforcement-gap row (owner decides: add lane or record manual-only).

### RETAIN/REFACTOR/REHOME/DISCARD — 04.1 develop-diff changes in this domain (42c2140..26077d0, test/ +7 files +872/−33)

| Change | Vote | Rationale |
|---|---|---|
| test/CMakeLists.txt +5 (test_gcs_room_session registration, D-33) | **RETAIN** | Already satisfies 4.4 SC1's linkage shape; auto-joins CI ctest lanes |
| test/test_gcs_room_session.cpp (700 lines, 12 cases) | **RETAIN** | Executed 12/12 with provenance-checked binaries; becomes 4.4's formal lib-only target unchanged (4.1-VERIFICATION.md:23) |
| test/test_gcs_member_helpers.hpp consolidation (+49) | **RETAIN** (tripwire **REHOME**→4.4) | One test-side implementation is correct per invariant 11; the missing tripwire is 4.4 scope, not a defect of this consolidation |
| test/test_gcs_ffi.cpp +47 (two delegation tests :759,:781) | **RETAIN — but unexecuted** | Substantive adapter pin; must be executed before any merge/PR (F-A5-01) |
| test_gcs_entities/messaging/membership deltas (+31/+13/+60) | **RETAIN** | Policy boundary cases; verifier-executed |

### MINIMUM REPRODUCIBLE BASELINE (proposed gate for the revised plan)

Preconditions stated honestly: local compile gates need the workspace repair (F-A5-02); CI gates need a pushed ref and obey the no-blind-runs policy.

- **Tier 0 — git-level, zero dependencies (run always):**
  `git diff --stat c56bc17..HEAD -- src/ffi/gcs_core.h src/proto/ src/lib/` → empty;
  frozen error-string set diff vs `git show c56bc17:src/ffi/gcs_core_ffi.cpp` → 25/25 identical (method per 4.1-VERIFICATION.md:103).
- **Tier 1 — local, existing binaries (precondition: string-provenance check per F-A5-09, or rebuild after repair):**
  `./build/OSX/Debug/gcs_test/test_gcs_room_session` → 12/12;
  policy filters: `test_gcs_entities --gtest_filter="*NamePolicy*"`, `test_gcs_messaging --gtest_filter="*TextPolicy*"`, `test_gcs_membership --gtest_filter="*RankPolicy*"`.
- **Tier 2 — full regression (requires workspace repair OR a CI run of the ref; blocks adapter-touching merges):**
  `ninja -C build/OSX/Debug && ctest --test-dir build/OSX/Debug --output-on-failure` → **14/14 expected** (13 gtest binaries + `test_gcs_ffi_dart`), explicitly including `test_gcs_ffi` 21/21 with the two never-executed delegation tests;
  CI equivalent: Release Build CI ctest lanes (OSX/Linux/Windows-Release) green on the ref — CI downloads its own deps and is immune to F-A5-02.
- **Scope exclusions to record:** multinode pair (`test_gcs_messaging_multinode`, `test_gcs_membership_multinode`) gated separately until F-A5-05 is resolved; Windows dart leg tracked, not gated.

### Open questions for the owner gate

1. Is CI an acceptable substitute for local-workspace repair as the Tier-2 instrument (runner-cost vs repair-cost trade)?
2. Does the 4.4 SC4 builder export (a public-header change on gcs_membership.hpp) proceed as planned, given it is the one 4.4 item that widens a public contract? (Payload-adjacent → owner axis 2.)
3. Multinode lane: fix-first (re-land PR #28 + diagnose residual transport failure) or scope-out of the gate?
4. clang-tidy/coverage gates: add automation, or record manual-only status? (F-A5-06.)

---

## Footer — post-write read-only gate

`git status --porcelain -- src/ test/ CMakeLists.txt cmake/ docs/ .github/ GNUS-NEO-SWARM gendoc.yml gendoc-template wrangler-ask.toml llms-meta.json .gitmodules .clang-format .clang-tidy` → empty; `git submodule status | grep -c '^+'` → 0. Recorded in the task-return message after the write.
