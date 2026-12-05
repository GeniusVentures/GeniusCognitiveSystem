# SYNTHESIS — Consolidated Architecture Audit (Tasks A1–A5 assembled)

**Date:** 2026-12-04
**Assembled by:** GSD quick-task executor (Task 6 / S), model glm-5.3
**Method:** mechanical assembly of the five A* synthesis-ready blocks. No source re-audit; every claim below is cited to its A* ledger row (which carries repo + SHA + file:line). Where two artifacts claim the same fact, the claims were reconciled at the evidence — never by vote (reconciliation log in section 8).

## Pre-flight (verbatim, re-run at assembly start)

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
```

## Pins (locked; not re-derived)

| Pin | Value |
|---|---|
| GCS HEAD | `26077d069443afc78d04941a445cba78639ce3a6` |
| origin/develop | `42c214099e472351573d0d9b13db3707b1f8bc7d` |
| Phase 04.1 behavior baseline | `c56bc17295f0acda97d4997c30818dcacb9d9f5c` |
| GNUS-NEO-SWARM pin / previous | `b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3` / `43712056734fc41bccc74fe3f9cd7db8767cb32e` |
| GeniusDevAgent | `a131d6686f9472a53202e606e962e1d8ed2aa63f` |
| Attribution rule | 04.1 changes = develop-diff `42c2140..26077d0` (34 files, +3677/−410); inherited = rest of repo at 26077d0; baseline comparisons vs `c56bc17`; GQHSM gitlink classified on its own merits |

## Source artifacts (evidence authority — this document adds no new evidence)

| Artifact | Domain | Findings |
|---|---|---|
| 261204-pi7-A1-ROOM-MEMBERSHIP-AUDIT.md | CR/WR re-adjudication + room/membership ownership map | 12 (CR-01/02, WR-01..05, IN-01..05) |
| 261204-pi7-A2-NATIVE-CONTRACTS-AUDIT.md | ABI/wire inventory, D-30..D-40 reconciliation, adapter residue | 8 (F-A2-01..08) |
| 261204-pi7-A3-SWARM-SDK-AUDIT.md | GQHSM gitlink verdict, swarm/SDK symbols, build deps | 6 (F-SWARM-01..06) |
| 261204-pi7-A4-APPS-SCAFFOLD-AUDIT.md | Dart rule-homes, GeniusTube PR #20, Funding/Boss, doctrine locatability | 15 (F-A4-01..15) |
| 261204-pi7-A5-VERIFICATION-ENFORCEMENT-AUDIT.md | test targets, named-baseline adjudication, enforcement census | 9 (F-A5-01..09) |

**Totals:** 50 source findings → **48 consolidated disposition rows** (two merge-pairs: F-A2-08 into CR-02; F-A4-05 into WR-04 — see section 8).

---

## 1. Consolidated Finding Disposition Ledger

Severity rollup: **3 Blockers · 19 Warnings · 26 Info** (48 rows).
Attribution shorthand: `04.1` = develop-diff-introduced · `inh` = inherited-at-c56bc17 (or pre-existing for non-code rows) · `mixed` = split · `env` = environment/infrastructure.
Disposition shorthand: `4.2R/4.3R/4.4R` = proposed for the reshaped phase (REVISED-PLAN) · `OG` = routed to OWNER-GATE · `rec` = record only · `acc` = accept as-is.
All file:line citations are GCS@26077d0 unless prefixed (`GNUS-NEO-SWARM@b2cb9d6`, `../GeniusSDK`, `../SuperGenius`, app repos at their recorded HEADs); full evidence chains live in the cited A* row.

| ID | Sev | Attr | Claim / root cause (short) | Owning module | Smallest correction | Regression proof required | Blocked integration | Disposition |
|---|---|---|---|---|---|---|---|---|
| CR-01 | Blocker | inh | `Denied()` conflates `MembersFor()` error with empty roster → permission gates fail OPEN during scan failure (opposite of `AdminCount` CR-05 fail-closed on the same seam) | `src/lib/gcs_room_session.cpp:81-89`; seam `gcs_membership.cpp:1054-1062` | Split conditions at :84 — error ⇒ deny (or surface `GcsDbError`) | Lib-level MembersFor-error injection asserting the three denials fire | Wire-visible only if `GCS_ERROR_GENERIC` surfacing chosen (frozen-string touch) | 4.2R (silent-deny variant); error-surfacing variant → OG (A1) |
| CR-02 (absorbs F-A2-08) | Blocker | inh | `kLeave`/`kDeleteScope` never recompute derived joins (`ApplyDerivedJoins` only at :1134/:1468/:1517) → left/deleted members stay joined, can still send; stale RoomList on the wire | Arms `src/ffi/gcs_core_ffi.cpp:1639-1691`; rule `gcs_room_session.cpp:228-323` | 1-line `ApplyDerivedJoins(lock)` + `BuildRoomListEvent()` push per arm, mirroring kUpdateSpace :1517-1520 | Adapter-level kLeave→RoomList-excludes-derived + subsequent send rejected | **Cannot run today** (F-A5-01); RoomList push ORDER is Dart-visible → OG before shipping (A1) |
| WR-01 | Warn | 04.1 | `RefreshDerivedJoins` snapshot/commit not self-serializing; contract text claims self-serialization; survivor-missing-from-`m_joinedTopics` heal absent | `src/lib/gcs_room_session.cpp:228-323` (contract hpp:289-297, FFI comment :85-86) | (a) phase-3 presence heal (4-line) or (b) contract-text fix | Serialized-equivalence test (projection == derived ∪ explicit); concurrency test new territory | None (internal consistency) | 4.2R option (a) (A1) |
| WR-02 | Warn | inh | atexit teardown discards `wait_for` drain result → use-after-free on drain timeout, contradicting its own abandon-on-lock reasoning | `src/ffi/gcs_core_ffi.cpp:267-268` | Check return; on false `spdlog::error` + return (mirror :261-265) | Manual-only (exit-path timing not seamed) | None | 4.2R (A1) |
| WR-03 | Warn | inh | 2 of 3 `gcs_init` failure paths skip `GeniusSDKShutdown` pairing → orphaned booted node + `g_sdkBootedHere` desync | `src/ffi/gcs_core_ffi.cpp:822-827, 841-848` (paired path :789-804) | `failInit` lambda extracting the pairing, called from all three | Adapter init-failure injection — blocked until Tier-2 instrument (F-A5-01) | None wire-visible | 4.2R (A1) |
| WR-04 (absorbs F-A4-05) | Warn | mixed | `"gcs/chat/"` literal: 3 C++ homes (`gcs_room_session.hpp:54` NEW-04.1, `gcs_entity_store.cpp:42`, `gcs_membership.cpp:47`) + 1 Dart home (`rail_cubit.dart:43`) + soft inverse (`room_rail.dart:41-47`) = 4 across the ABI. 04.1 deleted the FFI copy but minted a fresh lib constant instead of consolidating | Declared owner `gcs_room_session.hpp:54` | Route EntityStore :487 + Membership :362-364 through `RoomSession::TopicForRoomId` (hpp:166); delete the two private constants | Byte-identity tripwire: `DerivedJoinedTopics()` == `TopicForRoomId(id)` per derived room | None (pure refactor) | 4.2R C++ half (SC3); Dart half 4.3R (A1+A4, reconciled §8.1) |
| WR-05 | Warn | inh | Both receive funnels deliver unconditionally (teardown gate only) → evicted/left rooms keep being decrypted, pushed, archived; no unsubscribe anywhere in the chain (F-SWARM-05 confirms substrate) | Funnels `src/ffi/gcs_core_ffi.cpp:635-660, 893-924` | `IsJoined` early-return in live callback under `g_mutex`; heal funnel keyed on room topic or predicate injected into `Messaging::ApplyMessage` | Adapter-level (blocked today) or lib-level predicate-injection variant | **Behavior change on receive path** → OG; sequence after CR-02 (A1) |
| IN-01 | Info | 04.1 | Dead store `initialSmokeTopics` (declared :811, moved-into :817, never read) | `src/ffi/gcs_core_ffi.cpp:811-817` | Delete | Compile | None | 4.2R (the diff's only DISCARD content) |
| IN-02 | Info | inh | FFI re-states D-07 listen-then-broadcast inline for the membership topic instead of the registrar route | `src/ffi/gcs_core_ffi.cpp:841-842` | Route through the registrar/service seam | Existing init tests | None | 4.2R (A1) |
| IN-03 | Info | inh | Name cap counts UTF-8 code points with no byte ceiling → malformed UTF-8 undercounts | `src/lib/gcs_entity_store.cpp:71-76, 134-137` | Add byte bound beside the code-point bound | Property test (malformed/truncated sequences) | Behavior-affecting for malformed input → confirm at OG (A1) |
| IN-04 | Info | inh | `"0x"` hex-prefix strip ×3 (FFI lambda + two Membership verifiers) | `gcs_core_ffi.cpp:1086-1090`, `gcs_membership.cpp:480-484, 508-512` | `NormalizeHexAddress` in `gcs_crypto` (single home) | Existing verifier tests stay green | None | 4.2R (A1) |
| IN-05 | Info | inh | `g_tearingDown` never cleared on exit path; abandoned path latches `g_receivingDisabled` | `src/ffi/gcs_core_ffi.cpp:346-350` | Clear-or-document (process-exit scope) | n/a | None | rec (A1) |
| F-A2-01 | Warn | process-drop (architecture inh) | D-37 silently dropped: FFI still owns ALL pb↔domain translation (7 builder sites :481-606, 41 error-string compositions); zero codec TUs exist | `src/ffi/gcs_core_ffi.cpp:481-606`; ruling `4.1-CONTEXT.md:92-103` | Owner re-ratifies or descopes WITH a recorded ruling; if ratified, fold codec move into D-40(b) phase or 4.4 | Payload-byte golden diff + event-order golden + ffigen regen byte-compare | 4.2/4.4 planning proceeds on stale assumptions about where translation lives | OG axes 1+2 (A2) |
| F-A2-02 | Warn | process-drop | D-39 silently dropped: `gcs_core` PUBLIC include path = src/ root, so lib TUs can still physically include `ffi/gcs_core.h`; D-30 holds by convention + test linkage only | `src/CMakeLists.txt:13-15` | Narrow PUBLIC includes to `.../lib` (+ storage/proto as needed); fix lib include spellings | Build green on all 5 platforms; deliberate wrong-include scratch TU fails | Weakens the D-30 guarantee roadmap text assumes | 4.2R candidate (behavior-preserving) (A2) |
| F-A2-03 | Warn | process-drop | D-40(b) inserted phase (remaining codecs + kind namespace) never inserted into ROADMAP; STATE.md:6/:220 still record it as "Next" | `.planning/workstreams/app/ROADMAP.md:240-294`, `STATE.md:6,220` | Owner decision: insert as ruled / fold into 4.4 / descope with recorded ruling | n/a (planning) | D-38 has no scheduled home | OG axis 2 (A2) |
| F-A2-04 | Info | ruled-never-executed | D-38 unadopted in code (expected — belonged to the unlanded phase): proto oneof remains THE discriminator; zero Fnv1a/`gcs_event_kind_for`/kind-manager | `src/proto/gcs_chat.proto` (GcsEvent oneof 1-8) | Route to OG with wire-churn cost: one-change consumer migration, Dart dispatch rewrite, ffigen surface grows | If adopted: kind-value golden table, oneof↔kind equivalence, unknown-kind degradation | Cross-repo consistency (GT PR #20 precedent) | OG axis 2 (A2) |
| F-A2-05 | Info | inh | Header doc drift (frozen header): subscribe doc understates the boot push sequence | `src/ffi/gcs_core.h:124-126` vs `gcs_core_ffi.cpp:1750-1773` | Comment-only edit next legitimate freeze opening | n/a | none | rec (A2) |
| F-A2-06 | Info | 04.1 (improvement) | Adapter residue improved: 18 → 15 declared file-scope mutables (−3 registry vectors, +1 service pointer); remainder is lifecycle plumbing | `gcs_core_ffi.cpp:76-121` vs c56bc17 :103-145 | None now; codec move (F-A2-01) is the next shrink | n/a | none | rec — evidence FOR retention (A2) |
| F-A2-07 | Info | inh | `GCS_ERROR_UNSUPPORTED_CODEC` defined, never returned — deliberate ABI headroom | `src/ffi/gcs_core.h:62, 71-74` | None (by design) | n/a | none | acc (A2) |
| F-SWARM-01 | Info | own-merits | GQHSM gitlink RETAIN: b2cb9d6 vs 4371205 differs by exactly `.gitmodules` (3 del) + GQHSM gitlink (1 del); zero GQHSM refs in GCS src/build or the 3 sibling apps; SUBREPOS.md clean | `GNUS-NEO-SWARM@b2cb9d6`; parent gitlink at 26077d0 | None — retain. Note: develop still records 4371205; removal reaches develop on merge (local-only per 261113 record) | n/a | none | rec: RETAIN pin (A3) |
| F-SWARM-02 | Warn | inh | `GcsGlobalDb` mirrored in the swarm submodule and semantically diverged (455/580 diff lines; C-API `GeniusSDKGetPubSub()` vs C++ facade; GCS copy owns graphsync borrow + topics-aware Put + test seam) | `GNUS-NEO-SWARM@b2cb9d6 src/storage/*` vs `src/lib/gcs_storage/gcs_global_db.*` | Delete swarm `src/storage/` + `test/storage/` (swarm-repo change — NOT GCS-schedulable) or record as dead in swarm docs | Swarm-side suite (unprovable here); GCS unaffected (zero `neoswarm_storage` link edges) | ODR collision only if one binary ever links both (none does) | OG (owner/swarm-maintainer ruling) (A3) |
| F-SWARM-03 | Warn | pre-existing | Stale linkage rationale: `src/ffi/CMakeLists.txt:20-34` justifies `-Wl,-Bsymbolic-functions` via a `gcs_core -> neoswarm_core -> MNN` edge that no longer exists; GCS links ZERO swarm symbols | `src/ffi/CMakeLists.txt:20-34`; `src/CMakeLists.txt:17-21` | Comment-level: re-derive or drop the rationale vs the real chain (gcs_core→gcs_storage→sgns::GeniusSDK) | Linux Release build before/after — blocked today (F-SWARM-04) | Link-option change itself is build-behavior → OG | 4.2R comment fix; option change → OG (A3) |
| F-SWARM-04 | Blocker (infra) | inh/env | Every native-build dependency except the swarm gitlink is an UNPINNED filesystem dep (SuperGenius install trees, GeniusSDK source, thirdparty installs); workspace cannot configure — GeniusAccount.hpp resolvable nowhere | `src/lib/gcs_storage/CMakeLists.txt:19-65`; `cmake/CommonBuildParameters.cmake:495`; re-verified: thirdparty OSX dirs empty/absent | Owner action: rebuild install trees; rule on pinning GeniusSDK+SuperGenius (gitlink or recorded SHA) | A5 baseline consumes verbatim; any local full-configure claim gates on repair | Blocks: workspace configure, adapter runtime evidence, ELF verification, local CI reproduction | OG (infra) (A3) |
| F-SWARM-05 | Info | inh | CoreSession raw surface fully inventoried; NO unsubscribe anywhere (CoreSession, GlobalDB wrapper, GossipPubSub) — WR-05's substrate; thread contracts documented at the seam | `src/lib/gcs_core.hpp:76-210`; `gcs_storage/gcs_global_db.hpp:179-313` | None (inventory); true unsubscribe needs an upstream API → OG scope | Lib suite covers seam behavior | none | rec — substrate fact for WR-05 (A3) |
| F-SWARM-06 | Info | mixed | SDK lifecycle correctly paired on the happy path; account/signer headers resolve ONLY through the missing SuperGenius install tree (compounds F-SWARM-04) | `src/ffi/gcs_core_ffi.cpp:31-33, 267-422` | None (inventory + WR-02/WR-03 cross-refs) | Adapter runtime proof blocked by F-SWARM-04 | none | rec (A3) |
| F-A4-01 | Warn | inh | Dart capability predicates key on display-label strings (`'Super Admin'`/`'Admin'`), not proto enums — capability gating coupled to UI copy | `src/app/lib/cubits/members_cubit.dart:153-173` vs `gcs_membership.cpp:96, 404-407` | Push C++-stamped capability set/role enum (additive) OR single Dart home on the enum (payload-preserving) | Widget tests per role before/after | Additive proto fields = payload change → OG if capability-push chosen | 4.3R default = Dart single-home; capability-push → OG (A4) |
| F-A4-02 | Warn | inh | D-03 immunity diverges: Dart hides change-role/remove for ANY Super-Admin-labeled target; C++ immunizes only the creator (peer SA demotable → dormant) | `members_dialog.dart:327-337` vs `gcs_membership.cpp:1164-1171` | Keep conservative UI + document divergence, or stamp "target locked" per row; real fix = capability push | Dart affordance test + C++ peer-demotion test pair | Product question | OG then 4.3R (A4) |
| F-A4-03 | Warn | inh | MEMB-05 invite gate ×2 homes: Dart `_viewerCanInvite` re-derives over labels; C++ `CanInviteFor` owns it | `members_dialog.dart:220-228` vs `gcs_membership.cpp:1131-1155` | Fold into F-A4-01's single-home/capability route | Existing invite-CTA tests stay green | — | 4.3R (fold into F-A4-01) (A4) |
| F-A4-04 | Warn | mixed | D-07 dormancy re-derived ×3 in Dart (`members_cubit.dart:93-95`, `room_rail.dart:426-428, 746-749`) and inlined ×6 in C++ arms (lone local helper :1898-1904) | Dart + `gcs_membership.cpp:613-809, 2197-2217` | C++: one named `IsDormant(record)` in the membership owner (4.2); Dart: one decode-home (4.3) | C++ suite green per-step (behavior-preserving); Dart badge tests unchanged | — | Split 4.2R (C++) + 4.3R (Dart) (A4) |
| F-A4-06 | Info | inh | Name cap 64 duplicated (Dart `kMaxNameLength` vs `kMaxEntityNameLength`); LOW-confidence sub-claim: Flutter maxLength counting semantics may admit strings C++ rejects | `space_room_dialog.dart:57-59, 386` vs `gcs_entity_store.hpp:226` | Verify Flutter counting semantics FIRST; then single authority or tripwire on the literal 64 | Property test: identical accept/reject across ASCII + combining + astral | — | 4.3R verify-then-fix (A4) |
| F-A4-07 | Info | inh | Invite-URL grammar re-derived as Dart RegExp UX gate vs C++ mint/redeem grammar (documented as UX gate) | `join_dialog.dart:52-58` vs `gcs_membership.cpp:49, 1459` | Accept + shared corpus test | Corpus test green both suites | — | acc + 4.3R corpus test (A4) |
| F-A4-08 | Info | inh | `'gcs/command'` unpaired string constant both sides; mismatch fails CLOSED (inherent to the topic-parameter C ABI) | `session_cubit.dart:56` ↔ `gcs_core_ffi.cpp:55, 1165-1168` | None required (fail-closed); optional ABI getter | Existing publish-path tests | — | acc (A4) |
| F-A4-09 | Info | inh | `'gcs/event'` Dart constant ornamental — subscribe ignores the topic argument (single stream) | `session_cubit.dart:53` vs `gcs_core_ffi.cpp:1728-1774` | Doc-only comment, or fold into the D-38 option family | None | — | rec / OG-axis-2 input (A4) |
| F-A4-10 | Info | inh | POSITIVE: D-30 single-FFI-door holds at the app layer — ffigen binds only `gcs_core.h`; no Dart file includes C headers; `dart:ffi` confined to session cubit + 2 tests | `src/app/ffigen.yaml:6-8` | None — preserve | ffigen regeneration diff-stable | — | rec (positive control) (A4) |
| F-A4-11 | Info | inh | Scaffold pin matrix: GCS == genius-tube (`8ada743`), boss differs (`d7a417f`); GCS chat composites are gitignored codegen output — silent scaffold-template dependence | `src/app/CMakeLists.txt:22-121`; `git check-ignore` evidence | Record pin alignment; any bump gates on regenerate + analyze + test | Post-bump flutter green | Cross-repo coordination (3 consumers) | rec + baseline hook (A4) |
| F-A4-12 | Info | n/a | GeniusTube PR #20 recorded: DRAFT, +17308/−3413, 131 files, 8/8 truths verified 2026-11-05, cross-platform CI outstanding; provenance map GT D-44↔GCS D-37/D-38, GT D-41↔D-39, GT D-42↔enforcement family | `gh pr view 20` (2026-12-04); genius-tube@4729870 02.2-CONTEXT | None — worked precedent for axis 2 | n/a | — | evidence-only → OG axis 2 (A4) |
| F-A4-13 | Info | n/a | GeniusFunding: NOT a GCS consumer (bounded probe zero; sole hit a path-convention comment in its cmaketemplate submodule) | GeniusFunding@a57b3e8 | None | n/a | — | rec non-consumer (A4) |
| F-A4-14 | Info | n/a | genius-ai-boss: NOT a linked consumer (pattern comment + future protobuf seed only) | genius-ai-boss@970269c `cmake/CommonBuildParameters.cmake:187`, `.planning/seeds/protobuf-importer.md:11` | None — revisit if Boss links GCS | n/a | — | rec non-consumer (A4) |
| F-A4-15 | Info | n/a | DOCTRINE-DOCS-NOT-LOCATED: Boss 23.1/.2/.3 do not exist as named artifacts (8-root trail recorded); audit proceeds on the owner-supplied summary, marked not-verbatim | genius-ai-boss@970269c `.planning/ROADMAP.md:767, 910-936`; full trail in A4 coverage table | Owner supplies true paths or ratifies the summary | n/a | — | OG input (A4) |
| F-A5-01 | Warn | 04.1 × env | The Nov-30 rewired adapter has ZERO executed runtime evidence anywhere: local binaries 27 days stale; branch never CI-built; no PR carries it | binaries Nov 3 16:31 vs sources Nov 30 15:08; `gh run list`/`gh pr list` read-only | Build + run `test_gcs_ffi` (CI route cheapest — workflows dep-self-sufficient) | `test_gcs_ffi` 21/21 incl. the two delegation tests (:759, :781) + sdk + coldboot + dart leg | SC5 closure; any 4.2+ work assuming the adapter contract; merge/PR of this branch | Tier-2 gate requirement; branch-strategy evidence (A5) |
| F-A5-02 | Warn | env | Configure blocker re-verified: thirdparty install trees stamp-only; rocksdb lib-without-include; GeniusAccount.hpp in no tree; SuperGenius old layout gone (broken since 2026-11-09) | `../thirdparty/build/OSX/Debug/*`; `src/ffi/gcs_core_ffi.cpp:32` | Owner repairs installs, or the gate routes through CI | `ninja -C build/OSX/Debug` configures + builds | All local compile/test gates | OG (infra); CI-substitute option (A5) |
| F-A5-03 | Warn | mixed | No canonical-payload tripwire exists; prod builders anonymous-namespace (unreachable from tests) → 4.4 SC4 requires a public-contract export | `gcs_membership.cpp:271, 307, 331`; mirrors `test/test_gcs_member_helpers.hpp:20-25`, `test_gcs_invite_helpers.hpp:16-22` | Export builders via `gcs_membership.hpp` + one comparison test | Tripwire fails when either side alone changes | Wire-format pin for any D-38-class change | 4.4R SC4; export = public-contract change → OG flag (A5) |
| F-A5-04 | Info | planning-doc | ROADMAP SC5 count off by one at every pin: 12 pre-existing at develop, 13 total at HEAD, +1 dart leg = 14 expected | `ROADMAP.md:251, 305`; `cmake/OSX/tests.cmake:14-20` | Correct counts in the reshaped 4.4 text (done in REVISED-PLAN) | None (doc) | A future gate asserting "14" from current text would mis-count | Fixed in REVISED-PLAN (A5) |
| F-A5-05 | Warn | inh × env | Multinode suites a known CI-failing lane; fix CLOSED-unmerged (PR #28, 2f439c3); HEAD still binds 0.0.0.0; even the fix branch failed 7 legs with transport errors | `test_gcs_messaging_multinode.cpp:58`, `test_gcs_membership_multinode.cpp:57`; run 45738001734 | Re-land loopback fix AND diagnose residual transport failure before gating | Multinode green on ≥1 CI lane | Any full-matrix gate; 4.4 SC5 as written | Gate-design: scope out until fixed (A5) |
| F-A5-06 | Warn | pre-existing | clang-tidy (and coverage) gates have NO enforcement mechanism: no root config, no binary, no CI lane, no hook | root tree; PATH probes; workflow greps | Add tidy config + lane, or record manual-only | Lane green on a config change | "Verification is a gate, not a promise" for tidy/coverage | OG (A5) |
| F-A5-07 | Info | inh | CI census: cmake.yml builds+ctests on OSX/Linux/Windows-Release only (Android/iOS/Win-Debug no tests); deploy.yaml docs-only; oss-scanner one offline crypto test on narrow trigger | `.github/workflows/cmake.yml:829-937` et al. | None (inventory); revised plan states which lane each gate rides | n/a | — | rec → 4.4 gate design (A5) |
| F-A5-08 | Info | inh | Dart ctest leg (`test_gcs_ffi_dart`) is the only instrument running the flutter native-port test against the built dylib; known-failing on Windows Release (TEMP diagnostics step) | `cmake/{OSX,Linux,Windows}/tests.cmake:14-20`; `cmake.yml:891-932` | Resolve or scope the Windows dart leg in 4.4 | Dart leg green on ≥1 lane | Flutter-side adapter evidence | 4.4R scoping (A5) |
| F-A5-09 | Info | evidence-quality | Verifier binary-validity STRENGTHENED: the executed 12/12 room-session binary provably contains HEAD's full 12-case suite (string proof incl. cases committed after binary mtime; lib unchanged since build era) | binary grep -a; `git diff d9f93f5..26077d0 -- src/lib/` empty | None — record stands | None | None | rec (A5) |

---

## 2. Ownership Matrix (rule → current owner → second homes → target state)

Prior: `.planning/notes/whole-project-coupling-audit.md` (2026-11-03). All C++ citations at 26077d0; Dart homes inherited (src/app untouched by the develop-diff — A4 attribution foundation).

| # | Rule | Current owner @file:line | Second homes | Target state |
|---|---|---|---|---|
| 1 | Composed join predicate (D-02) | `RoomSession::RefreshDerivedJoins` `src/lib/gcs_room_session.cpp:228-254` | Positive half `EntityStore::DerivedJoinedTopics` `gcs_entity_store.cpp:445-490` (deliberate co-owner per D-02 split); leave half `Membership::HasExplicitLeave` `gcs_membership.cpp:1119-1127` | KEEP as-is (D-02 split is ruled); close the reachability gap (CR-02) |
| 2 | Explicit-leave term | `Membership::HasExplicitLeave` (read) / `Membership::Leave` (write) `gcs_membership.cpp:1119-1127, 1929` | Sole consumer is the recompute — correct shape; the DEFECT is that send/local-role paths never consult it (CR-02) | Unchanged owner; CR-02 correction restores reachability |
| 3 | Role gates + capability display | C++: `Membership::RoleAtLeast`/`PrivilegeRank` `gcs_membership.cpp:96-113, 404-407`; single gate `Denied` `gcs_room_session.cpp:81-89` | Dart label-keyed predicates `members_cubit.dart:153-173` (F-A4-01); SA-approver twins `room_rail.dart:434, 755` | C++ owner stands; Dart single-homes on pushed state (4.3), capability-push only if owner sanctions additive fields |
| 4 | Roster / scope resolution | `Membership::MembersFor` `:1054-1107`, `ResolveScope` `:410`; `EffectiveScopeForRoom` `gcs_room_session.cpp:54-64` | "nested room's scope = parent space" encoded twice inside lib (`EffectiveScopeForRoom` vs `DerivedJoinedJoins` parent-space arms `gcs_entity_store.cpp:466-485`) — minor, both lib-side | Optional consolidation when 4.2 touches either TU; not a standalone change |
| 5 | Send-requires-joined | `RoomSession::IsJoined` + `SendTextDenial` `gcs_room_session.cpp:221-226, 325-343` | None (FFI consult sites mechanical `:1279, :1294`) | Unchanged; defects are CR-01 (fail-open) and CR-02/WR-05 (reachability/receive) |
| 6 | Eviction | `RefreshDerivedJoins` phase-3 `gcs_room_session.cpp:303-319` | None (adapter version deleted at baseline→04.1) | KEEP — real consolidation delivered by 04.1 |
| 7 | Topic grammar + caps | Grammar `gcs_room_session.cpp:92-119`; name cap `gcs_entity_store.cpp:134-137` (kMax 64 hpp:226); message cap `gcs_messaging.cpp:87-89` | **WR-04**: `"gcs/chat/"` ×3 C++ (`gcs_room_session.hpp:54` NEW + `gcs_entity_store.cpp:42` + `gcs_membership.cpp:47`), ×1 Dart (`rail_cubit.dart:43`), soft inverse `room_rail.dart:41-47`; Dart name cap `space_room_dialog.dart:59` | ONE C++ definition (`kTopicNamespace`/`TopicForRoomId`) consumed by entity/membership (4.2); Dart home consumed-or-pushed in 4.3; byte-identity tripwire |
| 8 | Room-key minting policy | Standalone: `Membership::OnScopeCreated` `gcs_membership.cpp:2316-2344` | **ADAPTER holds the nested-room branch** `gcs_core_ffi.cpp:1420-1436` (mint/store/wrap decided in the adapter) | REHOME the nested-room branch beside `OnScopeCreated` (4.2 candidate; flagged A1) |
| 9 | MEMB-05 invite gate | C++ `Membership::CanInviteFor` `gcs_membership.cpp:1131-1155` | Dart `_viewerCanInvite` `members_dialog.dart:220-228` | C++ owner stands; Dart folds into the 4.3 single-home work |
| 10 | D-03 target immunity | C++ creator-only `gcs_membership.cpp:1164-1171` | Dart ANY-SA-label `members_dialog.dart:327-337` — **semantically divergent** | Owner rules hide-by-design vs mirror-authority; then one home (4.3) |
| 11 | D-07 dormancy | C++ inline ×6 + lone helper `gcs_membership.cpp:613-809, 1898-1904, 2197-2217` | Dart ×3 (`members_cubit.dart:93-95`, `room_rail.dart:426-428, 746-749`) | ONE named C++ helper (4.2) + ONE Dart decode-home (4.3) |
| 12 | Invite-URL grammar | C++ `gcs_membership.cpp:49, 1459` (contract hpp:233-244) | Dart RegExp `join_dialog.dart:52-58` (declared UX gate) | Accept pair + corpus test (4.3 low) |
| 13 | Command-topic string | FFI `kCommandTopic` `gcs_core_ffi.cpp:55` | Dart `session_cubit.dart:56` | Accept (fail-closed pair); optional ABI getter — OG-axis-2 family |
| 14 | Canonical payload builders | Prod anon-namespace `gcs_membership.cpp:271, 307, 331` (unreachable) | Test mirrors `test_gcs_member_helpers.hpp:20-25`, `test_gcs_invite_helpers.hpp:16-22` | 4.4 SC4: export prod builders + tripwire (public-contract change → OG flag) |

**Ownership deltas vs the 2026-11-03 coupling audit** (A1): healed by 04.1 — D-02 composition into lib; grammar+caps into lib; adapter `RoleAtLeast`/`Utf8CodePointCount`/registry globals removed. Regressed — third `"gcs/chat/"` home recreated in lib (WR-04). Untouched — nested-room key-mint policy in adapter; Membership internal dormancy mirror.

---

## 3. ABI / Wire Inventory Rollup (from A2) + App/Pin Impact Matrix (from A3/A4)

### 3.1 ABI/wire rollup

- **C-ABI:** 5 exports (`gcs_init`, `gcs_publish`, `gcs_subscribe`, `gcs_shutdown`, `gcs_use_test_secure_storage`) at `src/ffi/gcs_core.h:66-164`; `GcsStatus` 5 values, one (`GCS_ERROR_UNSUPPORTED_CODEC`) unreachable by design; header byte-frozen since c56bc17 (empty diff; identical blob hashes `7ca72330…`/`2e6d9df9…`).
- **Wire:** 8 event kinds (proto oneof arms 1-8); ALL builders adapter-side `gcs_core_ffi.cpp:481-606`; payload sources RoomSession/EntityStore/Membership/Messaging; per-arm push-ordering table at A2 §2.2 (kJoinTopic sink-first, kCreateRoom MemberList→recompute→SpaceTree→RoomList, kLeave/kDeleteScope LACKING recompute+RoomList = CR-02); subscribe boot = SpaceTree→RoomList→MemberList×scopes→Readiness.
- **Freeze:** D-32 held — empty diff c56bc17..26077d0 on header+proto; 5/5+1 frozen error strings byte-identical (A2 §3); 25/25 set verifier-recorded (A5 2.1).

### 3.2 App/pin impact matrix (merged A3 §6 + A4 matrix)

| Consumer / pin | Consumes GCS? | Scaffold pin | Exposure to this branch's changes | Notes |
|---|---|---|---|---|
| GCS Chat (in-repo `src/app`) | — (is the app) | `8ada743` (path dep `frontend_scaffold`) | Full (the C ABI + event stream it binds) | 7 re-derived rule families; FFI door clean (F-A4-10) |
| origin/develop @42c2140 | records OLD swarm pin 4371205 | — | Merge advances swarm pin to b2cb9d6 (GQHSM removal local-only until merge) | develop lacks ALL 4.1 code (12 test targets there) |
| genius-tube @4729870 | NO code linkage (pattern source only) | `8ada743` (== GCS) | None | PR #20 DRAFT = the D-37/D-38/D-39 precedent (F-A4-12) |
| GeniusFunding @a57b3e8 | NO | none (build/htmlgames only) | None | Non-consumer (F-A4-13) |
| genius-ai-boss @970269c | NO (pattern comment + future protobuf seed) | `d7a417f` (≠ GCS/GT) | None today | Revisit if Boss links GCS (F-A4-14) |
| GNUS-NEO-SWARM @b2cb9d6 | configure-scope only; ZERO link edge to GCS targets | n/a | None on compiled behavior | Owns the GcsGlobalDb mirror (F-SWARM-02) |
| ../GeniusSDK @develop b7112e3 (UNPINNED) | consumed symbols: `GeniusSDKGetNode/GetPubSub/GetGraphsyncNetwork`, Init/InitWithMnemonic/Shutdown, GetAddress | n/a | API drift reaches GCS silently | Pin ruling → OG (F-SWARM-04) |
| ../SuperGenius install tree (UNPINNED, ABSENT) | `sgns::crdt_globaldb`, `GeniusAccount/GeniusSigner` headers | n/a | Configure blocker | Repair + pin ruling → OG (F-SWARM-04/F-A5-02) |

---

## 4. RETAIN / REFACTOR / REHOME / DISCARD — every Phase-04.1 develop-diff change (34 files, grouped)

Merging the per-domain votes (A1, A2, A3, A5; A4 casts none — `src/app` untouched by the diff, proven empty `git diff --stat 42c2140..26077d0 -- src/app`).

| # | Change group (files) | Verdict | Rationale (source votes) |
|---|---|---|---|
| 1 | `src/lib/gcs_room_session.hpp/.cpp` (new, 673 lines) | **RETAIN + REFACTOR** | RETAIN: single owner of joined-room rules; D-31/D-35 discipline verified; lib-only tests exist (A2). REFACTOR: `kTopicNamespace` becomes THE one `"gcs/chat/"` home; CR-01 fail-closed split and WR-01 phase-3 heal scheduled as corrections (A1) |
| 2 | `src/ffi/gcs_core_ffi.cpp` rewrite (−328/+147) | **RETAIN** | Registry globals and rule computation removed; SOLID tripwire clean on the diff; frozen strings/order preserved (A1, A2). Corrections scheduled in the arms: CR-02, WR-02, WR-03, WR-05(OG), IN-01..02 |
| 3 | Adapter rule removals (`RoleAtLeast`, `Utf8CodePointCount`, registry globals — content within group 2, itemized for the record) | **RETAIN** | Verified real consolidation, not cosmetic (A1 ownership map) |
| 4 | `src/CMakeLists.txt` (+1 TU line) | **RETAIN** | Minimal; D-39 include-narrowing is a follow-up REFACTOR candidate (F-A2-02) |
| 5 | `test/test_gcs_room_session.cpp` (700 lines, 12 cases) + `test/CMakeLists.txt:134` registration | **RETAIN** | Implements D-33 linkage exactly; executed 12/12 with provenance-checked binaries (A2, A5/F-A5-09) |
| 6 | `test/test_gcs_ffi.cpp` +47 (two delegation tests :759/:781) | **RETAIN — unexecuted** | Substantive adapter pin; MUST be executed before any merge/PR (F-A5-01 → Tier-2 gate) |
| 7 | `test/test_gcs_member_helpers.hpp` consolidation (+49) | **RETAIN** (+ **REHOME** of the missing tripwire → 4.4) | One test-side implementation is correct per invariant 11; the tripwire is 4.4 scope, not a defect of this consolidation (A5/F-A5-03) |
| 8 | Test deltas `test_gcs_entities/messaging/membership.cpp` (+31/+13/+60) | **RETAIN** | Policy boundary cases; verifier-executed (A5) |
| 9 | Lib deltas (`gcs_entity_store/membership/messaging` hpp+cpp, +105) | **RETAIN** | Owner-side helpers the service composes over; no duplication introduced (A1, A2) |
| 10 | `GNUS-NEO-SWARM` gitlink 4371205→b2cb9d6 (own merits per the attribution rule) | **RETAIN** | Pure GQHSM removal, fully evidenced; zero link-edge impact; carries to develop on merge (A3/F-SWARM-01) |
| 11 | `.planning/SUBREPOS.md` (GQHSM row removals) | **RETAIN** | Documents the same removal; matches reality (A3) |
| 12 | Planning docs (19 files: REQUIREMENTS, ROADMAP, STATE, 4.1 phase docs) | **RETAIN with amendment** | STATE.md:6 "Next" note stale (F-A2-03); ROADMAP SC5 count off-by-one (F-A5-04); the D-37..40 silent drops must be recorded in the owner ruling (A2) |

**Rollup:** 12 groups — 10 RETAIN · 1 RETAIN+REFACTOR · 1 RETAIN-with-amendment · 0 DISCARD groups · 0 REHOME-only groups. Embedded sub-verdicts: REFACTOR = `kTopicNamespace` single-homing; REHOME = canonical-payload tripwire (→ 4.4); the diff's only DISCARD content is IN-01's dead store `initialSmokeTopics` (delete, not keep).

---

## 5. Dependency Diagrams

### 5.1 Current (at 26077d0)

```
        +----------------------- Flutter src/app (inherited) -----------------------+
        | shell: members_dialog / room_rail / join_dialog / space_room_dialog        |
        | cubits: session . rail . members . message_flow . composer                 |
        | 7 re-derived rule families (F-A4-01..09) | ffigen door ONLY gcs_core.h (D-30 holds)
        +------------------------------+  gcs_bindings_generated.dart (5 exports) ---+
                                       |
                                       v
        src/ffi/gcs_core_ffi.cpp  (gcs_ffi SHARED)  <-- gcs_proto (frozen oneof, 8 kinds)
        15 file-scope globals | ALL pb builders :481-606 | 41 frozen error strings
        DEFECTS: kLeave/kDeleteScope no recompute (CR-02) | funnels ungated (WR-05)
        | installs sink+registrar :1126-1131 | nested-room mint policy :1420-1436 (mis-homed)
        v
  gcs_room_session (NEW 04.1)  =  registry + D-02 predicate + 3 denials + grammar
        |   composes                     \omits error/empty split (CR-01) ; WR-01 contract gap
        v                                 v
  gcs_entity_store   gcs_membership   gcs_messaging   gcs_crypto      gcs_core (CoreSession)
  ("gcs/chat/" #2)   ("gcs/chat/" #3)                  key store      raw topics, NO unsubscribe
        |                 |                                |               |  (WR-05 substrate)
        +----------------+--------------------------------+---------------+
                                       v
                       gcs_storage (GcsGlobalDb; swarm-side mirror diverged F-SWARM-02)
                                       |  sgns::GeniusSDK   ../GeniusSDK @develop  UNPINNED
                                       |  sgns::crdt_globaldb + account headers  ../SuperGenius
                                       |  thirdparty installs   STAMP-ONLY  --> CONFIGURE BLOCKED
  GNUS-NEO-SWARM gitlink b2cb9d6: configure-scope only, ZERO link edge to any GCS target
  tests: 10 lib-only (D-33) | 3 ffi-linked (binaries 27 days STALE, F-A5-01) | 1 dart leg
```

### 5.2 Proposed (after the revised plan, behavior-preserving by default)

```
        Flutter: ONE Dart home per predicate (4.3) [capability bits only if OG sanctions]
            | same 5-export frozen C ABI | payload bytes + error strings + ordering frozen (D-32)
            v
        gcs_core_ffi.cpp = pure ABI: arg validation, routing, PostToDart
            [IF owner re-ratifies D-37: per-domain codec TUs beside lib modules own translation]
            corrections landed in arms: CR-02 recompute+RoomList | WR-02/03 pairing | IN-01/02
            | receive gating (WR-05) only after OG ruling, sequenced after CR-02
            v
        lib owners (shape unchanged):
        gcs_room_session --THE one "gcs/chat/" home (WR-04 solved; CR-01 fail-closed; WR-01 heal)
        gcs_entity_store . gcs_membership (IsDormant named helper; builders exported IF OG)
        gcs_messaging . gcs_crypto (NormalizeHexAddress) | nested-room mint REHOMED (candidate)
            [D-39 fence: gcs_core PUBLIC include path -> src/lib, wrong-include fails to compile]
            v
        gcs_storage -> GeniusSDK / SuperGenius PINNED per owner ruling | thirdparty repaired
        tests = MINIMUM REPRODUCIBLE BASELINE:
          Tier 0 git proofs (always) | Tier 1 existing binaries (12/12 + policy filters)
          Tier 2 ctest 14/14 incl. test_gcs_ffi 21/21 (local repair OR CI lane) | multinode scoped out
          tripwire (4.4 SC4) after builder export | dart leg on >=1 lane
```

---

## 6. D-37..D-40 Reconciliation Verdict and Roadmap Consequence

**Verdict (A2 §4, three-state classification):**

| Decision | State |
|---|---|
| D-30, D-31 (surviving clause), D-32, D-33, D-34 (original clause), D-35, D-36 | **implemented** (D-30 with the caveat that it holds by convention + test linkage, not a physical fence — F-A2-02) |
| D-37 (per-domain codec TUs own pb↔domain translation) | **silently-dropped** — zero codec TUs; adapter remains the translation owner; no descoping ruling exists in 4.1-DISCUSSION-LOG.md or the 04.1-0N summaries |
| D-38 (Fnv1a kind namespace replacing the proto oneof) | **silently-dropped** (ruled, never executed — zero Fnv1a/`gcs_event_kind_for`/kind-manager in src/) |
| D-39 (lib→FFI compiler fence via include paths) | **silently-dropped** — gcs_core PUBLIC include path is still the src/ root |
| D-40(a) (04.1-04 = handoff + codec + fence) | **partially silently-dropped** — handoff implemented; codec and fence absent; 04.1-04-PLAN scoped itself to delegation with no recorded narrowing |
| D-40(b) (new inserted phase: remaining codecs + kind namespace) | **silently-dropped** — no phase inserted between 4.1 and 4.2; STATE.md still records the intent as "Next" |

**Roadmap consequence:** the drops are planning-process omissions, not code defects — the shipped 04.1 code is internally coherent without them. But (a) Phases 4.2/4.4 planning text assumes translation and fence postures that do not hold, and (b) D-38 has no scheduled home. The consequence is routed to the owner gate as decision axis 2 (payload-change sanction): adopt D-38 as the D-40(b) inserted phase (wire-churn cost: one-change consumer migration, Dart dispatch rewrite, ffigen surface growth; GeniusTube PR #20 GT-D-44 is the worked precedent with its own disclosed open CI items), fold into 4.4, or descope with a recorded ruling. The REVISED-PLAN presents this as an option, never as settled.

---

## 7. Branch Recommendation — RECOMMENDATION (owner decides)

**RECOMMENDATION: correct-in-place on `gsd/phase-04.1-room-session-service`.**

Costs and evidence, briefly:

- What correct-in-place retains: a verified-sound extraction (D-30..36 implemented; freeze held at byte level; SOLID tripwire clean on the diff; residue 18→15 with the domain state fully exited; 12/12 lib suite with provenance-checked binaries — A2 §3/§5, A5 2.1/F-A5-09). Re-planning from baseline would discard or re-land all of that for zero defect removal: **5 of the 7 confirmed CR/WR findings are inherited-at-c56bc17** (CR-01, CR-02, WR-02, WR-03, WR-05; WR-04 is mixed; only WR-01 and IN-01 are 04.1-new) — every one of them survives any replan because it predates the branch.
- What correct-in-place costs: the inherited Blockers stay in-tree until the scheduled corrections land (reshaped 4.2 first plans are small and wire-safe), and the D-37..40 drops remain an unrecorded process debt until the owner rules (axis 2).
- The decisive shared gap — zero executed runtime evidence for the rewired adapter (F-A5-01) — exists under BOTH strategies until a build runs; correct-in-place reaches that first executed build soonest (no re-landing detour), and the CI route is immune to the local configure blocker (F-SWARM-04/F-A5-02).
- Preserve-and-replan would be indicated only if the develop-diff itself were unsound (it is not — section 4: 10 RETAIN, 0 DISCARD groups) or if the owner rules the D-38 kind-namespace adoption so foundational that re-deriving frozen contracts first is preferred (that is the owner's call at axis 4, not this synthesis's).

This is a recommendation. The owner gate (Task 8) carries the ruling.

---

## 8. Cross-Artifact Reconciliation Log (same-fact claims checked)

1. **`"gcs/chat/"` home count — A1 WR-04 vs A4 F-A4-05.** A1: "three homes in src/lib; still ×3 (was ×3 incl. FFI; now ×3 all-lib)" — scope is C++ per A1's brief (Dart deferred to A4). A4: "homes now number 4" — scope is the whole ABI (3 C++ + 1 Dart + soft inverse). Evidence agrees on every underlying fact: `gcs_room_session.hpp:54` NEW-in-04.1; entity/membership homes inherited; the FFI literal deleted by 04.1; one Dart home unchanged. **Reconciled:** one disposition row (WR-04) stating both counts with their scopes; one target state (single C++ owner 4.2 + Dart consumption route 4.3). No conflict at the evidence level.
2. **CR-02 wire consequence — A1 CR-02 vs A2 F-A2-08.** A2's row is explicitly a cross-reference ("owned by A1/CR-02"). Call-site census identical (:1134/:1468/:1517). **Merged:** single row CR-02.
3. **No-unsubscribe substrate — A1 WR-05 vs A3 F-SWARM-05.** A1 flagged the absence in `gcs_core.hpp` and deferred deeper confirmation to A3; A3 read the full chain (CoreSession header, GlobalDB wrapper, GossipPubSub) and confirmed no removal API anywhere. **Consistent; kept as two rows** (WR-05 = the gating defect; F-SWARM-05 = the substrate inventory) cross-linked.
4. **SDK lifecycle pairing — A1 WR-02/WR-03 vs A3 F-SWARM-06.** A3 confirms the happy-path pairing structure and the two unpaired paths with the same file:line set A1 cites. **Consistent.**
5. **Configure blocker — A3 F-SWARM-04 vs A5 F-A5-02.** Both independently re-verified read-only (empty/absent thirdparty trees; GeniusAccount.hpp nowhere; SuperGenius layout gone); A5 adds the breakage date (2026-11-09) and the CI-substitute repair path. **Consistent; one consolidated infra row each, cross-linked** (F-SWARM-04 owns the pin-unpin ruling; F-A5-02 owns the baseline consequence).
6. **D-33 lib-only linkage — A2 D-33 row vs A5 Part 1 target #9.** Identical citation (`test/CMakeLists.txt:134`, links `gcs_core;gcs_storage;neoswarm_common`, no gcs_ffi). **Consistent.**
7. **Freeze evidence — A2 §3 vs A5 2.1.** A2: empty diff + blob hashes + 5/5+1 string spot-checks (first-hand). A5: empty diff re-run (first-hand) + 25/25 verifier-recorded (attributed). **Complementary strength; no conflict.**
8. **D-37/D-38/D-39 provenance — A2 §4 vs A4 F-A4-12.** A4's GeniusTube mapping (GT D-44↔GCS D-37/D-38; GT D-41↔D-39) is consistent with A2's characterization of the rulings as unexecuted transplants. IDs kept in their namespaces per the brief. **Consistent.**

No unresolved same-fact conflicts. Where an A* synthesis-ready block conflicts with its own ledger, the ledger (evidence) governed — no such case arose.

---

## 9. Open Questions Routed to the Owner Gate

From all five synthesis-ready blocks (full options/costs live in OWNER-GATE.md, Task 8):

1. CR-01 error posture: silent-deny (wire-safe) vs `GCS_ERROR_GENERIC` surfacing (frozen-string touch). (A1)
2. CR-02 RoomList push ordering after kLeave/kDeleteScope (Dart-visible sequence; match kUpdateSpace precedent?). (A1)
3. WR-05 receive-gating route (FFI check vs Messaging predicate injection) and sequencing vs CR-02 — behavior change. (A1)
4. D-37/D-38/D-40(b): re-ratify and insert the phase / fold into 4.4 / descope with recorded ruling. (A2, A4)
5. D-39 include-fence narrowing as a standalone behavior-preserving correction. (A2)
6. Swarm mirror deletion (F-SWARM-02) and the GeniusSDK/SuperGenius pinning ruling (F-SWARM-04); `-Bsymbolic-functions` retention (F-SWARM-03).
7. D-03 divergence: Dart any-SA-target immunity — hide-by-design or bug. (A4)
8. Boss 23.x doctrine docs: supply true paths or ratify the owner-supplied summary. (A4/F-A4-15)
9. Tier-2 instrument: CI as substitute for local workspace repair; multinode fix-first vs scope-out; clang-tidy/coverage lane or manual-only record. (A5)
10. 4.4 SC4 builder export (public-contract widening) proceed as planned? (A5/F-A5-03)
11. Branch strategy: adopt the correct-in-place RECOMMENDATION or preserve-and-replan. (Section 7)

---

## Verify (post-write, executed)

```
$ grep -c "A1-ROOM-MEMBERSHIP\|A2-NATIVE-CONTRACTS\|A3-SWARM-SDK\|A4-APPS-SCAFFOLD\|A5-VERIFICATION" SYNTHESIS.md   -> >= 5 lines matched; each name present
$ grep -c "RETAIN\|REFACTOR\|REHOME\|DISCARD" SYNTHESIS.md                                                          -> >= 4
$ read-only gate (pathspec status + submodule drift)                                                                  -> clean / 0
```

*Assembled 2026-12-04 against pinned refs GCS 26077d0 / develop 42c2140 / baseline c56bc17 / swarm b2cb9d6 / GDA a131d66. Read-only held: this file and REVISED-PLAN.md are this task's only writes. Nothing here schedules implementation — the plan ends at the owner gate.*
