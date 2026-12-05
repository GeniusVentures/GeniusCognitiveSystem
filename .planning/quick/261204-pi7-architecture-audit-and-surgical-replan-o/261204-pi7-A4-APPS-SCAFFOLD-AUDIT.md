# A4 — Apps & Shared Scaffold Audit

**Domain:** GCS Chat cubits/shell Dart rule-homes · GeniusTube PR #20 · GeniusFunding linkage · genius-ai-boss wiring + Boss 23.x doctrine locatability · shared scaffold pin/drift
**Date:** 2026-12-04
**Executing agent:** Claude (GLM 5.3), GSD phase-researcher runtime, Task 4 of 261204-pi7

## Header block — verbatim pre-flight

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

HEAD == pin 26077d0 and all audited source paths are clean, so working-tree reads equal the pin; all line numbers below are pinned-content line numbers.

**Pins used (re-read from the locked table):** GCS HEAD `26077d0` · origin/develop `42c2140` · baseline `c56bc17` · swarm `b2cb9d6` · GDA `a131d66` · src/app/scaffold gitlink `8ada743` (verified `git ls-tree HEAD src/app/scaffold`). Cross-repo HEADs recorded read-only during this audit: genius-tube `4729870` @ `gsd/phase-02.2-architecture-repair-coupling-audit-remediation-pull-ffi-wire` (clean), GeniusFunding `a57b3e8`, genius-ai-boss `970269c`.

**Attribution foundation for this domain:** `git diff --stat 42c2140..26077d0 -- src/app` is **EMPTY** — the Phase-04.1 develop-diff touched **zero** files under `src/app/`. Every Dart/shell finding below is therefore **inherited-at-baseline** (pre-existing architecture at 26077d0), except where a C++-side home was added by the develop-diff (noted per row; those belong to A1/A2 adjudication — noted-and-deferred here per the plan's division).

---

## Findings ledger

Severity per architecture-review rubric. Every row: evidence as repo@SHA file:line. "GCS" = GeniusCognitiveSystem@26077d0.

| ID | Sev | Claim | Evidence (repo@SHA file:line) | Attribution | Smallest correction | Regression proof required | Blocked integration |
|---|---|---|---|---|---|---|---|
| F-A4-01 | Warning | Dart capability predicates key on **display-label strings**, not proto enums: `viewerCanManageMembers`/`viewerIsSuperAdmin` compare the role *label* (`'Super Admin'`/`'Admin'`), coupling capability gating to UI copy. Distinct Dart home of the C++ rank rule (`PrivilegeRank`, `RoleAtLeast`) and its inline twin. | GCS `src/app/lib/cubits/members_cubit.dart:153-154,160-161,170-173` vs `src/lib/gcs_membership.cpp:96` (PrivilegeRank), `:404-407` (RoleAtLeast), `:1144-1146` (inline `SUPER_ADMIN \|\| ADMIN → true` in CanInviteFor). Call sites: `members_dialog.dart:224,326,338`; `room_rail.dart:429-434,750-755`. | inherited-at-baseline (src/app untouched by 42c2140..26077d0) | Phase 4.3: push a C++-stamped capability set (or role enum) through `MemberList`/`SpaceTree` and gate affordances on it; delete label-keyed predicates | Widget tests asserting affordance visibility per role before/after; frozen-string n/a (no wire change if capability fields are additive) | Phase 4.3 (roadmap SC1/SC2: members_dialog.dart, room_rail.dart) |
| F-A4-02 | Warning | **D-03 immunity semantics diverge across homes.** Dart immunizes ANY Super-Admin-*labeled* target (hides change-role/remove); C++ immunizes only the **creator**, resolved from catalog identity — a peer Super Admin IS demotable in C++ (goes dormant). The Dart home silently hides an operation the authority layer permits. | GCS `src/app/lib/shell/members_dialog.dart:327-337` (`targetIsSuperAdmin = member.role == kRoleLabelSuperAdmin`; showChangeRole/showRemove) vs `src/lib/gcs_membership.cpp:1164-1171` (creator-target rejection), `:1174-1180` (comment: creator never grantable by anyone), `:1208` (rank comparison for non-creator authors), doc `src/lib/gcs_membership.hpp:13` region. | inherited-at-baseline | Smallest: keep the conservative UI but document the divergence at the Dart site AND record it as an owner-gate question (hide-by-design vs mirror authority); real fix = F-A4-01's capability push (C++ can stamp "target locked" per row) | A Dart test showing a peer-Super-Admin row's affordances vs C++ test proving peer demotion accepted+dormant (exists in C++ suite; Dart mirror missing) | Phase 4.3; owner gate (behavioral divergence is a product question) |
| F-A4-03 | Warning | MEMB-05 invite gate has **two homes**: Dart `_viewerCanInvite` re-derives "SA/Admin always; Member iff flag" over labels; C++ `CanInviteFor` owns the same rule over proto roles + `ResolveScope`. | GCS `src/app/lib/shell/members_dialog.dart:220-228` (and flag plumbing `:132-140,500-514`) vs `src/lib/gcs_membership.cpp:1131-1155` (`Membership::CanInviteFor`, MEMB-05 gate at `:1150-1153`), `src/lib/gcs_membership.hpp:480-492`. Flag surfaced verbatim in Dart (`rail_cubit.dart:31-33,72-74`) — inputs pushed, rule re-computed. | inherited-at-baseline | Fold into the F-A4-01 capability push (one `canInvite` bit per scope alongside membersCanInvite, or per-viewer capability) | Existing Dart invite-CTA tests (shell_cubits_test.dart / members_dialog_test.dart) stay green; C++ MEMB-05 tests unchanged | Phase 4.3 |
| F-A4-04 | Warning | **D-07 dormancy predicate re-derived in Dart ×3** (member-level, space-level, room-level) and inlined in C++ settle/approve arms; no single named classification helper on either side (C++ has one local `isDormant` at one site only). | Dart: GCS `src/app/lib/cubits/members_cubit.dart:93-95` (`approvedBy.isEmpty && pendingAction != UNSPECIFIED`), `src/app/lib/shell/room_rail.dart:426-428` (space), `:746-749` (room). C++ inline: `src/lib/gcs_membership.cpp:613-615,623-625,697-699,806-809,2197-2199,2215-2217`; lone local helper `:1898-1904`. | Dart homes inherited-at-baseline; C++ sites largely pre-existing (gcs_membership.cpp modified by develop-diff — per-site attribution deferred to A1) | C++: one named `IsDormant(record)` helper in the membership owner consumed by all arms. Dart: a single dormancy classification next to the pushed record decode (or pushed flag), not three widget-local re-derivations | C++ membership suite green (behavior-preserving refactor, per-step green); Dart badge tests unchanged | Phase 4.2/4.3 boundary; pairs with WR re-adjudication in A1 |
| F-A4-05 | Warning | **Topic-grammar prefix homes now number 4** — the Phase-04.1 extraction ADDED a new home (`kTopicNamespace` in the new service) instead of consolidating onto the existing ones. Coupling audit counted prefix ×3 pre-04.1. Plus one Dart home and a soft inverse. | C++: GCS `src/lib/gcs_membership.cpp:46-47` (`kRoomTopicPrefix` + `RoomTopicFor` `:362-365`), `src/lib/gcs_entity_store.cpp:41-42` (file-local second `kRoomTopicPrefix`, used `:487`), **`src/lib/gcs_room_session.hpp:54` (`kTopicNamespace = "gcs/chat/"` — NEW in the develop-diff, file is `A` in 42c2140..26077d0)**. Dart: `src/app/lib/cubits/rail_cubit.dart:43` (`'gcs/chat/$id'`). Soft inverse: `src/app/lib/shell/room_rail.dart:41-47` (last-slash strip). Frozen error strings (not counted): `src/ffi/gcs_core_ffi.cpp:1217,1275`. | membership/entity/Dart homes inherited-at-baseline; **`gcs_room_session.hpp:54` = 04.1 develop-diff** | Phase 4.2 consolidation target: one `gcs/chat/` definition (single constexpr + derivation fn in one lib owner); room_session, entity_store, and Dart consume it (Dart via a pushed topic or a single bindings-level constant — see F-A4-08 pattern) | Tripwire test: grep-based negative count of `"gcs/chat/"` literals outside the one owner (GeniusTube 02.2 wave-14 pattern — F-A4-12) | Phase 4.2 (WR-04 reshape); the 04.1-added home is an A1/A2 RETAIN-with-refactor datum |
| F-A4-06 | Info | Name-length cap (64) duplicated across the ABI: Dart `kMaxNameLength` vs C++ `kMaxEntityNameLength` — consistent today, commented as defense-in-depth, but two homes that can drift. **Sub-claim (LOW confidence, needs verification):** C++ counts UTF-8 *code points* (`Utf8CodePointCount`) while Flutter's `maxLength` counting semantics (UTF-16 code units vs grapheme clusters) may allow strings C++ rejects (combining sequences / astral chars). | GCS `src/app/lib/shell/space_room_dialog.dart:57-59` (applied `:386`) vs `src/lib/gcs_entity_store.hpp:226` (`kMaxEntityNameLength = 64`), `src/lib/gcs_entity_store.cpp:134-137`. | inherited-at-baseline | Single home: C++ is the authority; make the Dart cap read a value that cannot diverge (pushed/pinned constant) or accept the two-home with a tripwire test on the literal `64` | Property test: same string accepted/rejected identically by Dart gate and `IsNameTooLong` across ASCII + combining + astral samples | Phase 4.3 polish; verify Flutter counting semantics before scheduling |
| F-A4-07 | Info | Invite-link grammar `gcs://invite/{space|room}/<scopeId>/<inviteId>?key=<key>` has a Dart RegExp UX gate that re-derives the C++ mint/redeem grammar. | GCS `src/app/lib/shell/join_dialog.dart:52-58` (`kInviteLinkPattern`) vs `src/lib/gcs_membership.cpp:49` (`kInviteUrlScheme`), `:1459` (redeem rejection), contract doc `src/lib/gcs_membership.hpp:233-244`. | inherited-at-baseline | Acceptable as documented UX gate (comment at join_dialog.dart:5-7 declares it); add a shared corpus test (same URLs through Dart regex and C++ redeem parse) so drift is caught | Corpus test green in both suites | Phase 4.3 (low priority) |
| F-A4-08 | Info | Wire topic `'gcs/command'` exists as an unpaired string constant on both sides of the ABI (inherent to the topic-parameter C ABI; no single home). Mismatch fails CLOSED (`GCS_ERROR_INVALID_ARGUMENT`). | GCS `src/app/lib/cubits/session_cubit.dart:56` (used `:411-414` in `gcs_publish`) ↔ `src/ffi/gcs_core_ffi.cpp:55` (`kCommandTopic`), compared `:1165-1168`. | inherited-at-baseline | None required now (fail-closed); optional: expose the topic from the ABI (getter) so Dart never hard-codes it | Existing publish-path tests | — |
| F-A4-09 | Info | `'gcs/event'` Dart constant is **ornamental**: `gcs_subscribe` ignores the topic argument entirely (documented: "Phase 1 delivers the single event stream to the port regardless of the topic argument"). Misleading API surface suggesting topic-graded delivery that does not exist. | GCS `src/app/lib/cubits/session_cubit.dart:53` (used `:367`) vs `src/ffi/gcs_core_ffi.cpp:1728-1774` (arm never reads `topic` beyond the null check; comment `:1746-1751`). | inherited-at-baseline | Doc-only: comment the Dart constant as a placeholder, or record under the D-38 kind-namespace owner-gate option (topic-graded delivery is the same family) | None (no behavior) | Owner gate axis 2 (payload changes) — input only |
| F-A4-10 | Info | **D-30 single-FFI-door discipline HOLDS at the app layer (positive finding).** `ffigen.yaml` entry-points and include-directives bind ONLY `../ffi/gcs_core.h`; no Dart file includes any C header; `dart:ffi` is imported only by the session cubit (opaque handle + string marshalling) and two test files. | GCS `src/app/ffigen.yaml:6-8`; import audit: `src/app/lib/cubits/session_cubit.dart:37,42`, `src/app/test/gcs_native_port_smoke_test.dart:27,32`, `src/app/test/cubits/shell_cubits_test.dart:15,19`; generated door `src/app/lib/gcs_bindings_generated.dart` (regenerated by ffigen per config). | inherited-at-baseline | None — preserve | ffigen regeneration diff-stable | — |
| F-A4-11 | Info | **Scaffold pin/drift:** GCS and genius-tube pin the SAME scaffold commit (`8ada743`); genius-ai-boss frontend/scaffold is at `d7a417f` (different). GCS's generated chat composites are **gitignored build output** regenerated by the scaffold's codegen at configure/build time — the app's committed surface silently depends on scaffold template behavior. | GCS `git ls-tree HEAD src/app/scaffold` → `8ada743f...`; genius-tube `git -C ../apps/genius-tube ls-tree HEAD src/scaffold` → `8ada743f...`; genius-ai-boss `git -C ../apps/genius-ai-boss ls-tree HEAD frontend/scaffold` → `d7a417f8...`. Codegen wiring: GCS `src/app/CMakeLists.txt:22-29,39-70,109-121`; `git check-ignore src/app/lib/generated/chat/chat_message_bubble.dart` → IGNORED, `git ls-files src/app/lib/generated/chat/` → 0 tracked; proto committed (`src/app/lib/generated/proto/gcs_chat.pb.dart` tracked). Scaffold provides `frontend_scaffold` pkg (M3 atoms/theme/blocs) + OpenAPI/codegen toolkit (`src/app/scaffold/README.md`, `pubspec.yaml` path dep `frontend_scaffold: path: scaffold`). | inherited-at-baseline | Record pin alignment as a standing cross-repo fact; any scaffold bump must regenerate chat composites and re-run flutter analyze/tests (A5 baseline hook) | Post-bump: flutter analyze + flutter test green with regenerated composites | Cross-repo coordination (three consumers of openapi-client-scaffold) |
| F-A4-12 | Info | **GeniusTube PR #20 recorded:** "Phase 02.2: Architecture Repair — Coupling Audit Remediation", state **DRAFT**, +17308/−3413 across **131 files**, 8/8 automated truths verified 2026-11-05, cross-platform CI matrix outstanding (its own human items 1-2 open). Pattern provenance for GCS's unadopted rulings: GT D-44/D-44-rev2/3 (per-domain codecs + kind manager + `event_kind_for(name)` C-ABI accessor) ↔ GCS D-37/D-38; GT D-41 (CMake two-library include fence + negative compile proof) ↔ GCS D-39; GT D-42 (string-literal scanner gates) ↔ GCS enforcement-gate family. Their IDs stay in their namespace. | `gh pr view 20 --repo GeniusVentures/genius-tube` (executed 2026-12-04, output captured above in this audit's working record); `gh pr diff 20 --name-only \| wc -l` → 131; genius-tube@4729870 `.planning/phases/02.2-architecture-repair-coupling-audit-remediation-pull-ffi-wire/02.2-CONTEXT.md:32,46,60-134`. | n/a (cross-repo evidence) | None — feeds owner-gate axis 2 (D-38 adopt/fold/drop) as the worked precedent, including its disclosed open CI items | n/a | Owner gate axis 2 |
| F-A4-13 | Info | **GeniusFunding verdict: NOT a GCS consumer.** No `gcs`/`gcs_core`/`gcs_ffi`/`GeniusCognitiveSystem` tokens in any build file, Dart source, yaml, or json (case-insensitive, bounded probe); submodules are `build` (cmaketemplate @239e776) and `htmlgames` (@7d82183) only; the single textual match is a path-convention **comment inside the cmaketemplate submodule**. | GeniusFunding@a57b3e8: probe across `CMakeLists.txt`, `cmake/`, `src/`, `sampleUI/` → zero matches; sole hit `build/cmake/functions.cmake:75` ("GeniusCognitiveSystem at ${CMAKE_BINARY_DIR}/GNUS-NEO-SWARM/src/..." — cmaketemplate submodule comment); `git submodule status` → `239e776 build`, `7d82183 htmlgames`. | n/a | None — record as non-consumer in the app/pin impact matrix | n/a | — |
| F-A4-14 | Info | **genius-ai-boss GCS-wiring verdict: NOT a linked consumer today.** Only references are (a) a CMake **pattern** comment ("Source-tree wiring (GeniusCognitiveSystem pattern)") and (b) a forward-looking planning seed ("GeniusCognitiveSystem will [supply protobuf]"); zero `gcs_*` symbol/token matches in backend or frontend sources. | genius-ai-boss@970269c: `cmake/CommonBuildParameters.cmake:187`; `.planning/seeds/protobuf-importer.md:11`; source probe backend/ + frontend/ → zero matches. | n/a | None — the seed notes future protobuf supply; revisit if Boss begins linking GCS libs | n/a | — |
| F-A4-15 | Info | **DOCTRINE-DOCS-NOT-LOCATED.** Boss 23.1/23.2/23.3 doctrine docs do not exist as named artifacts. Complete search trail in the Coverage table below. Closest locatable in-repo echoes of the doctrine are cited; the brief's doctrine summary is used, marked **owner-supplied-summary-not-verbatim**. | genius-ai-boss@970269c: `.planning/ROADMAP.md:767,910-936` (Phase 23 = "Tender, Over-Tender & Tip Consolidation", Plans: TBD, no 23.x sub-parts); `.planning/phases/` = 19/20/21/22 only; `.planning/notes/phase-19-22-invariant-audit.md:1-6` (standard: "one owning module per rule, never duplicate, no domain logic in adapters, contracts small, errors part of contract, gates not promises"); `.planning/notes/gt-ai-boss-ffi-architecture-sync.md:8-12` ("C++ is the whole app" org-wide pattern). | n/a | Proceed on the owner-supplied summary; if the owner knows the 23.x docs' true home, supply paths and this finding re-points | n/a | Owner gate input |

**Severity rollup:** Blocker 0 · Warning 5 (F-A4-01..05) · Info 10 (F-A4-06..15) · total 15.

**Doctrine basis for this audit (owner-supplied-summary-not-verbatim):** one C++ owner per business rule; clients display authoritative facts; tests through real boundaries; independent review before execution.

---

## Coverage table

| Brief question | Answer | Evidence pointer |
|---|---|---|
| (1) Inventory the five cubits + shell widgets | ANSWERED — 5 cubits (session 553L, rail 238L, members 220L, message_flow 135L, composer 121L) + shell (gcs_shell, join_dialog, members_dialog 1228L, room_rail 894L, space_room_dialog) + theme/main; 4,690 Dart lines total in lib/ (excl. generated) | `src/app/lib/cubits/{session,rail,members,message_flow,composer}_cubit.dart`, `src/app/lib/shell/{gcs_shell,join_dialog,members_dialog,room_rail,space_room_dialog}.dart` @26077d0 (file list + wc -l recorded) |
| (1) Every Dart re-derivation of a domain rule, distinct homes counted | ANSWERED — 7 rule families: capability predicates (1 home, label-keyed), SA-approver (1), no-second-delete (1), MEMB-05 invite (1), D-03 target immunity (1, semantically divergent), D-07 dormancy (3 homes), topic grammar (1 + soft inverse); plus name cap, invite-URL regex, wire topic pairs | F-A4-01..F-A4-09 rows |
| (1) MEMB-05 invite gate Dart home | ANSWERED — `_viewerCanInvite`, members_dialog.dart:223-228 | F-A4-03 |
| (1) Row-affordance gates incl. D-03 Super-Admin immunity | ANSWERED — members_dialog.dart:326-338 (showChangeRole/showRemove/showApprove) | F-A4-02 |
| (1) D-07 dormancy predicate Dart homes | ANSWERED — ×3: members_cubit.dart:93-95; room_rail.dart:426-428; room_rail.dart:746-749 | F-A4-04 |
| (1) Single FFI door per D-30; no Dart FFI-header includes | ANSWERED — HOLDS: ffigen.yaml binds only `../ffi/gcs_core.h`; zero C-header includes in Dart | F-A4-10 |
| (1) scaffold submodule pin 8ada743 + what it provides + drift risk | ANSWERED — pin verified; provides `frontend_scaffold` widget library + codegen toolkit; GCS==GT pin, Boss differs; generated chat composites are gitignored codegen output | F-A4-11 |
| (2) GeniusTube PR #20 title/state/diffstat | ANSWERED — DRAFT, +17308/−3413, 131 files, verification state captured | F-A4-12 |
| (2) 02.2 pattern provenance for GCS D-37/D-38 (IDs kept in their namespace) | ANSWERED — GT D-44 (codecs/kind manager) → GCS D-37/D-38; GT D-41 (fence) → GCS D-39 | F-A4-12 |
| (3) GeniusFunding real-consumer verdict | ANSWERED — NOT a consumer | F-A4-13 |
| (4) Boss GCS wiring verdict ("if real") | ANSWERED — NOT real (pattern + future seed only) | F-A4-14 |
| (4) Boss 23.1/23.2/23.3 doctrine docs located? | **DOCTRINE-DOCS-NOT-LOCATED** — full trail: (a) `.planning/milestones/pre-v3.0/phases/` does not exist; the milestone phases live directly under `.planning/milestones/pre-v3.0/` = 01..15 slugs (01-http-server … 15-cloudflare-tunnel), no 23.x; (b) `.planning/workstreams/{backend-admin,backend-api,backend-refactor,frontend-scaffold,frontend-templates,touch-pos}/phases/` — no 23.x (planner anchor 7, re-confirmed by workstreams listing); (c) `.planning/phases/` = only 19/20/21/22; (d) `.planning/notes/` (5 files) — doctrine-adjacent echoes only (phase-19-22-invariant-audit.md, gt-ai-boss-ffi-architecture-sync.md), no 23.x; (e) `.planning/research/` (ARCHITECTURE/CROSS-PROJECT/FEATURES/PITFALLS/STACK/SUMMARY + pending/) and `.planning/todos/` (empty except pending/) — nothing; (f) `.planning/ROADMAP.md` — Phase 23 exists but is Tender/Over-Tender/Tip Consolidation with no 23.1/.2/.3 sub-parts and Plans: TBD; (g) bounded `find ../apps/genius-ai-boss -name "*23*" -type f` (excluding node_modules/build/.git/.dart_tool) — only incidental numeric matches (db WAL logs, PDFs, Laravel migration timestamps, vendor files); (h) content grep `23\.1\|23\.2\|23\.3` across `.planning/` — only unrelated timestamp/04.3 hits in WINDOWS.md | F-A4-15 |
| App/pin impact matrix rows produced | ANSWERED — table below | Impact matrix |

---

## App / pin impact matrix (synthesis feed)

| Consumer | Repo@SHA | Consumes GCS? | Consumes scaffold (openapi-client-scaffold)? | Pins affected by GCS wire/ABI freeze | Notes |
|---|---|---|---|---|---|
| GCS Chat | GCS@26077d0 (in-repo `src/app`) | — (is the app) | YES — `src/app/scaffold` gitlink `8ada743`, path dep `frontend_scaffold` | Own C ABI (`src/ffi/gcs_core.h`), proto (`gcs_chat.proto`), `'gcs/command'` pair (F-A4-08) | 7 re-derived rule families (F-A4-01..09); FFI door clean (F-A4-10) |
| GeniusTube | genius-tube@4729870 @ branch `gsd/phase-02.2-...` | NO code linkage — "GCS/SuperGenius are pattern sources, not dependencies" (their intel note; planning-text references only, e.g. `.planning/intel/context.md:83,109`) | YES — `src/scaffold` gitlink `8ada743` (== GCS pin) | None | PR #20 DRAFT is the D-37/D-38/D-39 precedent (F-A4-12) |
| GeniusFunding | GeniusFunding@a57b3e8 | NO (F-A4-13) | NO scaffold submodule (build=cmaketemplate, htmlgames only) | None | — |
| genius-ai-boss | genius-ai-boss@970269c | NO — pattern comment + future protobuf seed (F-A4-14) | YES — `frontend/scaffold` gitlink `d7a417f` (≠ GCS/GT pin) | None today; seed anticipates GCS protobuf supply | Doctrine home searched → NOT-LOCATED (F-A4-15) |
| Shared scaffold | src/app/scaffold@8ada743 (repo: GeniusVentures/openapi-client-scaffold) | n/a | IS the dependency | n/a | Three consumers; GCS+GT aligned, Boss drifted; GCS chat composites are gitignored codegen output of its toolkit (F-A4-11) |

---

## Synthesis-ready block

```yaml
domain: apps-and-shared-scaffold
suggested_dispositions:
  F-A4-01: schedule-phase-4.3 (capability push replaces label-keyed predicates)
  F-A4-02: owner-gate (product question: conservative UI vs mirror authority) then 4.3
  F-A4-03: fold-into-F-A4-01 (same capability push)
  F-A4-04: split — C++ helper consolidation in 4.2 owner work; Dart single-home in 4.3
  F-A4-05: schedule-phase-4.2 (single "gcs/chat/" definition; GT 02.2 wave-13/14 pattern)
  F-A4-06: verify-then-fix (Flutter counting semantics LOW confidence) — 4.3
  F-A4-07: accept-with-corpus-test — 4.3 low priority
  F-A4-08: accept (fail-closed) — no action
  F-A4-09: doc-only or fold into D-38 owner-gate option
  F-A4-10: retain (positive control — D-30 holds at app layer)
  F-A4-11: record pin matrix; scaffold bumps gate on regenerate+analyze+test
  F-A4-12: evidence-only (feeds owner-gate axis 2)
  F-A4-13: record non-consumer
  F-A4-14: record non-consumer (revisit if Boss links GCS)
  F-A4-15: owner to supply true doctrine-docs paths or ratify the summary
develop_diff_votes:   # this domain's files in 42c2140..26077d0
  src_app_changes: NONE (diff --stat on src/app is empty — nothing to vote on)
  note: >
    The only develop-diff change touching this domain's rule families is the NEW
    topic-grammar home src/lib/gcs_room_session.hpp:54 (kTopicNamespace) — counted
    in F-A4-05; its RETAIN/REFACTOR vote belongs to A1/A2 (lib-side), informed by
    this row: REFACTOR-toward-single-home.
ownership_matrix_rows:   # rule -> current homes -> target
  role_to_capability: {dart: members_cubit.dart:153-173, cpp: gcs_membership.cpp:96+404-407+1144-1146, target: cpp-owner + pushed capability bits}
  super_admin_approver: {dart: members_cubit.dart:160-161 + room_rail.dart:434,755, cpp: rank/creator arms, target: pushed approver bit}
  d03_target_immunity: {dart: members_dialog.dart:327-337 (ANY SA label), cpp: gcs_membership.cpp:1164-1171 (creator only), target: reconcile per owner}
  memb05_invite: {dart: members_dialog.dart:223-228, cpp: gcs_membership.cpp:1131-1155, target: cpp-owner + pushed flag/bit}
  d07_dormancy: {dart_x3: members_cubit.dart:93-95 + room_rail.dart:426-428,746-749, cpp_inline_x6: gcs_membership.cpp:613,623,697,806,2197,2215, target: one named cpp helper + one dart decode home}
  topic_grammar: {cpp_x3: gcs_membership.cpp:47 + gcs_entity_store.cpp:42 + gcs_room_session.hpp:54(NEW-04.1), dart_x1: rail_cubit.dart:43, target: single cpp definition (4.2)}
  name_cap_64: {dart: space_room_dialog.dart:59, cpp: gcs_entity_store.hpp:226, target: single authority + tripwire}
  invite_url_grammar: {dart: join_dialog.dart:56-58, cpp: gcs_membership.cpp:49+1459, target: corpus test pins both}
  command_topic_string: {dart: session_cubit.dart:56, ffi: gcs_core_ffi.cpp:55, target: accept (fail-closed pair)}
open_questions_for_owner_gate:
  - D-03 divergence: is the Dart any-SA-target immunity hide-by-design or a bug vs cpp creator-only rule? (F-A4-02)
  - Doctrine docs: supply Boss 23.x paths or ratify the owner-supplied summary (F-A4-15)
  - F-A4-06 Flutter maxLength semantics: sanction the verification step before any fix
severity_rollout: {blocker: 0, warning: 5, info: 10}
```

**RETAIN/REFACTOR/REHOME/DISCARD votes for this domain's develop-diff changes:** none applicable — the 04.1 develop-diff contains zero `src/app` changes (proven: empty `git diff --stat 42c2140..26077d0 -- src/app`). The one cross-domain datum (new `kTopicNamespace` home) is evidenced in F-A4-05 for A1/A2/SYNTHESIS to vote.

---

## Read-only gate re-check (post-audit)

Re-run after writing this artifact — see final verification output in the task log; gate must remain clean and submodule drift 0.

## Metadata

**Confidence:** HIGH for all GCS-repo findings (direct pinned-source reads, HEAD == 26077d0, clean paths); HIGH for cross-repo verdicts (bounded probes at recorded HEADs); MEDIUM for PR #20 facts (gh live view, state can change); LOW only for the F-A4-06 Flutter counting-semantics sub-claim (training knowledge, flagged for verification, not load-bearing).
**Research date:** 2026-12-04. **Valid until:** 2026-12-18 (or until any pinned ref / PR #20 moves).
