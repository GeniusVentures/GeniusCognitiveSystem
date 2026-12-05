# A3 — GNUS-NEO-SWARM & GeniusSDK Ownership Audit

**Domain:** Swarm/SDK dependency ownership — GQHSM gitlink verdict, consumed-symbol inventory, build-time dependency shape
**Date:** 2026-12-04
**Executing agent:** GSD phase researcher (Claude, glm-5.3)
**Type:** Static read-only audit. No source, submodule, or build state was modified.

## 1. Header — Pre-flight (verbatim)

```
$ git rev-parse HEAD
26077d069443afc78d04941a445cba78639ce3a6

$ git submodule status GNUS-NEO-SWARM src/app/scaffold
 b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3 GNUS-NEO-SWARM (heads/gsd/quick-remove-gqhsm)
 8ada743fbb61aecf727dbb78acc9cf29cbc54ff5 src/app/scaffold (v1.1-225-g8ada743)

$ git status --porcelain -- src/ test/ CMakeLists.txt cmake/ docs/ .github/ GNUS-NEO-SWARM gendoc.yml gendoc-template wrangler-ask.toml llms-meta.json .gitmodules .clang-format .clang-tidy
(empty output — gate clean)

$ git submodule status | grep -c '^+'
0
```

**Pins used** (from the locked pin table; not re-derived):

| Pin | Value | Status at audit |
|---|---|---|
| GCS HEAD | `26077d069443afc78d04941a445cba78639ce3a6` | confirmed = working tree HEAD, gated paths clean |
| origin/develop | `42c214099e472351573d0d9b13db3707b1f8bc7d` | read via `git ls-tree`/`git diff` only |
| Phase 04.1 baseline | `c56bc17295f0acda97d4997c30818dcacb9d9f5c` | read via `git ls-tree`/`git merge-base --is-ancestor` |
| GNUS-NEO-SWARM | `b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3` @ `gsd/quick-remove-gqhsm` | clean checkout confirmed; inspected as it stands (`git -C GNUS-NEO-SWARM show b2cb9d6:<path>`) |
| Sibling `../GeniusSDK` | NOT A GCS PIN — filesystem dependency | observed read-only at `b7112e38fac21163bcf1057a71787c482bd7e2c6` @ develop (2026-10-02, "updating build ref id") |
| Sibling `../SuperGenius` | NOT A GCS PIN — filesystem dependency | source tree read-only; headers located (see F-SWARM-04/05) |

All file:line citations below are against the pinned content (`git show 26077d0:<path>` for GCS, `git -C GNUS-NEO-SWARM show b2cb9d6:<path>` for swarm); working-tree reads were permitted only after the gate above confirmed equality.

---

## 2. Findings Ledger

| ID | Severity | Claim | Evidence (repo@SHA file:line) | Attribution | Smallest correction | Regression proof required | Blocked integration |
|---|---|---|---|---|---|---|---|
| **F-SWARM-01** | Info | **GQHSM gitlink verdict: RETAIN.** The b2cb9d6 pin is a pure GQHSM-submodule removal, executed per the 261113 quick task, with zero residual GQHSM references in any GCS source, build file, or sibling app. | Diff between pins is exactly two entries: `GNUS-NEO-SWARM@b2cb9d6 diff --stat 4371205..b2cb9d6` → `.gitmodules \| 3 ---`, `GQHSM \| 1 -` (gitlink) — nothing else changed. `.gitmodules` at b2cb9d6 contains only `[submodule "build"]`. Parent gitlink: `git ls-tree 26077d0 GNUS-NEO-SWARM` → `160000 commit b2cb9d6...`. `grep -c GQHSM .planning/SUBREPOS.md` = 0 (rows `GNUS-NEO-SWARM/` :11 and `GNUS-NEO-SWARM/build/` :12 retained). Residuals: `git grep GQHSM 26077d0 -- src/ test/ CMakeLists.txt cmake/ .gitmodules` = 0 matches; sibling apps `git grep -l GQHSM HEAD` in ../apps/{genius-tube,genius-ai-boss,GeniusFunding} = 0 matches; the 57 GQHSM lines inside develop-diff `42c2140..26077d0` are all `.planning` records (261113 PLAN/SUMMARY + app/STATE.md) and inherited `docs/architecture/*.md` prose — no source/build reference. | Classified on its own merits per the brief (not folded into 04.1 attribution): parent commit `ccee37b` 2026-11-13, which is an ancestor of baseline `c56bc17` (`git merge-base --is-ancestor` = yes) — i.e. the audit branch *inherited* the removal; 04.1's develop-diff merely carries the gitlink delta because develop still records the old pin. | None — retain. Optional hygiene: none identified. | n/a (no behavior surface). | None. Note for synthesis: origin/develop (`git ls-tree 42c2140 GNUS-NEO-SWARM` → `4371205`) still pins the WITH-GQHSM commit; the removal is branch-local and unpushed (261113-gen-SUMMARY.md "Push status: NO push"). Merging this branch advances develop's pin — impact-matrix row below. |
| **F-SWARM-02** | Warning | **GcsGlobalDb is mirrored: the D-25 move left the original in the swarm submodule, and the two copies have semantically diverged** (same class, same namespace `sgns::neoswarm::storage`, different SDK acquisition APIs). Violates invariant 11 (never duplicate domain knowledge) at the dependency layer. | Mirror exists at pin: `GNUS-NEO-SWARM@b2cb9d6 src/storage/gcs_global_db.hpp`, `src/storage/gcs_global_db.cpp`, `test/storage/test_gcs_global_db.cpp`; still built — `GNUS-NEO-SWARM@b2cb9d6 src/CMakeLists.txt:14` `add_subdirectory(.../storage)`, target `neoswarm_storage` (`src/storage/CMakeLists.txt:1`). Same namespace: swarm hpp :48 vs GCS `26077d0:src/lib/gcs_storage/gcs_global_db.hpp:53`. Drift measured: 455 diff lines (hpp), 580 (cpp). Semantic divergence: swarm copy acquires pubsub via the C API `GeniusSDKGetPubSub()` returning `void*` (`GNUS-NEO-SWARM@b2cb9d6 src/storage/gcs_global_db.cpp:18,85-91`; symbol declared `../GeniusSDK/src/GeniusSDK.h:513`, defined `GeniusSDK.cpp:1012`); GCS copy uses the C++ facade `GeniusSDKGetNode()->GetPubSub()` (`26077d0:src/lib/gcs_storage/gcs_global_db.cpp:84,93`; declared `../GeniusSDK/src/GeniusSDK.hpp:22`). GCS copy additionally owns graphsync-Network borrowing + `GraphsyncNetwork()` accessor + topics-aware `Put` + test seam (GCS hpp :147-150, :164-174, :237-238) — absent in the swarm copy. GCS side documents the move: `26077d0:src/lib/gcs_storage/CMakeLists.txt:1` "moved from GNUS-NEO-SWARM/src/storage per D-25"; `gcs_global_db.cpp:5-8` STYLE EXEMPTION note keeps it "diffable against its origin". | Inherited-at-c56bc17 (D-25 move predates the 04.1 baseline; neither file is in the develop-diff 34-file list). | Delete `src/storage/` + `test/storage/` inside GNUS-NEO-SWARM (a submodule-repo change — owner/swarm-maintainer action, NOT schedulable inside GCS), or record the swarm copy as dead in swarm's own docs. No GCS-side edit required. | Swarm-side: its `test/storage/test_gcs_global_db.cpp` still passes against its copy (unverifiable here — no builds allowed; note as unproven). GCS-side: unaffected by deletion (nothing links `neoswarm_storage` — F-SWARM-03). | Workspace full build compiles both copies today (root `CMakeLists.txt:46` add_subdirectory); ODR collision only if one binary ever links both `gcs_storage` and `neoswarm_storage` (none does today — verified: zero `neoswarm` link lines in `26077d0:src/` and `test/` CMake). |
| **F-SWARM-03** | Warning | **GCS's compiled code consumes nothing from the pinned swarm — the pin is configure-scope only, and the FFI build files carry a stale rationale built on linkage that no longer exists.** Anyone reasoning about ELF symbol isolation or MNN double-registration from `src/ffi/CMakeLists.txt:20-34` is reasoning from false premises. | No link edge: `26077d0:src/CMakeLists.txt:17-21` (gcs_core links spdlog/fmt/OpenSSL only) + `:30-43` (gcs_storage, gcs_proto); `26077d0:src/lib/gcs_storage/CMakeLists.txt:9-11` comment "gcs_storage does not depend on the GNUS-NEO-SWARM include tree", links `sgns::crdt_globaldb` + `sgns::GeniusSDK` only (:19-35); `git grep -n neoswarm 26077d0 -- src/ test/` returns only the `sgns::neoswarm::storage` *namespace* and one stale comment. Stale comment: `26077d0:src/ffi/CMakeLists.txt:20-22` claims "gcs_ffi statically embeds MNN (gcs_core -> neoswarm_core -> MNN::MNN)" as the justification for `-Wl,-Bsymbolic-functions` (:32-34) — no `gcs_core -> neoswarm_core` edge exists in any current CMake file. Configure-scope dependence remains: root `26077d0:CMakeLists.txt:46` `add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/GNUS-NEO-SWARM ...)` — the submodule must be present and its CMake must configure (and builds `neoswarm_*` targets + the F-SWARM-02 mirror). | Pre-existing-unattributed (D-25-era; `src/ffi/CMakeLists.txt` is not in the develop-diff file list). | Comment-level: re-derive or remove the MNN/-Bsymbolic rationale in `src/ffi/CMakeLists.txt:20-34` against the actual current link graph — or re-verify the ELF scenario still holds via the real chain (gcs_core -> gcs_storage -> sgns::GeniusSDK -> ... MNN). Owner-gate: whether `-Bsymbolic-functions` is still needed is a build-behavior question, not schedulable from an audit. | Linux Release build of gcs_ffi + a linked executable, before/after any change — not reproducible today (F-SWARM-04). | None direct; blocks trustworthy maintenance of the link-options block. |
| **F-SWARM-04** | Blocker (infrastructure) | **Every native-build dependency of the audited targets is an UNPINNED filesystem dependency (SuperGenius install trees, GeniusSDK source tree, superproject thirdparty installs), and the workspace cannot configure today** — independently re-verified read-only. This is why the rewired adapter binary has zero executed runtime evidence (feeds A5). | Required at configure/build: `26077d0:src/lib/gcs_storage/CMakeLists.txt:19-23` (`sgns::crdt_globaldb` hard-required), `:27-35` (`sgns::GeniusSDK`/`_shared` hard-required), `:38-40` (`${SUPERGENIUS_BUILD_DIR}/SuperGenius/include`), `:43-48` (`${THIRDPARTY_BUILD_DIR}/{ipfs-pubsub,ipfs-lite-cpp,libp2p,boost}` includes), `:51-53` (`${GENIUSSDK_DIR}/src` — "GeniusSDK.hpp is not installed by the GeniusSDK build; consume it from the source tree"), `:56-60` (wallet-core, evmrelay, MNN), `:61-65` (zkLLVM). Roots: `SUPERGENIUS_BUILD_DIR` = `${PROJECT_SUPER_ROOT}/SuperGenius/build/...` (`26077d0:cmake/CommonBuildParameters.cmake:495`); `GENIUSSDK_DIR`/`SUPERGENIUS_DIR`/`THIRDPARTY_*` are externally supplied -D defines (CI: `26077d0:.github/workflows/cmake.yml:824,829,836`; no setter in tracked CMake). Read-only re-verification 2026-12-04: `../thirdparty/ipfs-pubsub/OSX` exists but is EMPTY (no Debug/); `../thirdparty/wallet-core/OSX` EMPTY; `../SuperGenius/build/OSX/Debug` contains config files but NO `SuperGenius/include` subdir; `find ../thirdparty ../SuperGenius/build -name GeniusAccount.hpp` = ZERO results — matching `4.1-VERIFICATION.md:10` why_human ("install trees ... contain only src/+tmp/ stamps; the SuperGenius old install layout is gone; GeniusAccount.hpp exists in no install tree"). GeniusSDK consumed from an unpinned sibling at develop `b7112e3` (2026-10-02) — no gitlink, no submodule: `GeniusSDK.hpp:22` (`GeniusSDKGetNode`), `GeniusSDK.h:228/248/256/383` (Init/InitWithMnemonic/Shutdown/GetAddress) can change under GCS silently. | Inherited-at-c56bc17 (wiring predates 04.1; none of these CMake files are in the develop-diff). | Owner action, not a code diff: rebuild the thirdparty/SuperGenius install trees (the documented repair), and rule on pinning GeniusSDK/SuperGenius (gitlink or recorded SHA) so builds are reproducible. The audit proposes; the owner ratifies. | A5's named-baseline adjudication consumes this row verbatim; any "full workspace configure + ctest" claim must be gated on the repaired trees. | Blocks: workspace configure, adapter-binary runtime evidence, ELF/link-option verification (F-SWARM-03), CI matrix local reproduction. |
| **F-SWARM-05** | Info | **CoreSession raw surface fully inventoried; confirmed NO unsubscribe anywhere in the surface** — the substrate limitation WR-05 names. Thread/lifecycle contracts GCS relies on are documented at the seam. | Surface (`26077d0:src/lib/gcs_core.hpp`): `Initialize()` :76, `Initialize(pubsub,graphsync)` :88-91, `Shutdown()` :99, `IsRunning()` :106, `AddBroadcastTopic` :114, `AddListenTopic` :122, `Put(k,v)` :131, `Get` :140, `Put(k,v,topics)` :151-152, `PutLocal` :162-164, `QueryKeyValues` :173-174, `RegisterNewElementCallback` :184-187, `Publish` :196-197, `Subscribe` :207-210. No `Unsubscribe`/`RemoveListenTopic`/`RemoveTopic` in the full header (read 1-219). Underlying wraps documented in `26077d0:src/lib/gcs_storage/gcs_global_db.hpp` (`sgns::crdt::GlobalDB::AddBroadcastTopic` :179, `AddListenTopic` :190, `Put` :201/:227, `Get` :214, `PutLocal` :244, `QueryKeyValues` :260, `RegisterNewElementCallback` :276, `GossipPubSub::Publish` :292, `GossipPubSub::Subscribe` :307) and implemented in `gcs_global_db.cpp` (:245-262, :280, :296, :308, :322-329, :351, :369, :390). Consumers: RoomSession registrar seam `26077d0:src/lib/gcs_room_session.cpp:37-38`, JoinTopic phases :129/:134; FFI live funnel `SubscribeLive` `26077d0:src/ffi/gcs_core_ffi.cpp:629-634`; heal funnels RegisterNewElementCallback :893/:937; Messaging `m_session.Publish` `26077d0:src/lib/gcs_messaging.cpp:229`; EntityStore composes Put/Get (`26077d0:src/lib/gcs_entity_store.hpp:5,26,256`). Contracts relied on: callback on CRDT worker thread (gcs_core.hpp:181, gcs_global_db.hpp:279); Subscribe callback on GossipSub strand (gcs_core.hpp:203, gcs_global_db.hpp:313); Subscribe blocks on its future until active (gcs_global_db.hpp:309-310; FFI releases the global lock around it — gcs_core_ffi.cpp:612, the CR-01 seam). `GlobalDB::AddListenTopic` returns void — no failure path (gcs_global_db.cpp:261-262). | Inherited-at-c56bc17 for the surface; consumers at :37-38/:129/:134 and funnels are 04.1 develop-diff relocations (from the FFI rewrite). | None for this audit (inventory). WR-05's correction (joined-check in receive funnels) is A1/A2's adjudication; any true unsubscribe needs an upstream swarm/SuperGenius API — owner-gate scope. | Lib suite (12/12 reproducible per 4.1-VERIFICATION) covers the seam behavior; no-unsubscribe is a type-system fact, not test-provable. | None. |
| **F-SWARM-06** | Info | **SDK lifecycle usage in the FFI is correctly paired in the happy path** (boot flag → atexit/TeardownSessionAndNode → `GeniusSDKShutdown()`), **and the account/signer headers resolve through the missing SuperGenius install tree** (compounding F-SWARM-04). WR-02/WR-03 ties recorded. | Includes: `26077d0:src/ffi/gcs_core_ffi.cpp:31-33` (`GeniusSDK.hpp`, `account/GeniusAccount.hpp`, `account/GeniusSigner.hpp`) — the account headers exist in `../SuperGenius/src/account/` (source) and are expected from `${SUPERGENIUS_BUILD_DIR}/SuperGenius/include` (gcs_storage/CMakeLists.txt:38-40); `../GeniusSDK/src/GeniusSDK.hpp` includes neither (grep = 0), so the FFI TU does not compile without the SuperGenius install tree. `EnsureSdkBooted` :373-422: reuse-if-externally-booted `GeniusSDKGetNode() != nullptr` :375; `GeniusSDKInit(basePath, kDevConfig)` :388; `GeniusSDKInitWithMnemonic` :392; `g_sdkBootedHere = true` :399; `std::atexit` registration :413-420 with the SIGABRT crash rationale :402-412 (SDK's static `shared_ptr<GeniusNode>` destroyed while running). Teardown pairing: `GeniusSDKShutdown()` :307 gated by `sdkBootedHere` :305; ordering rationale (drain AFTER shutdown, IN-06) :321-329. Identity: `GeniusSDKGetAddress().address` :876, :982, :1050, :1059, :1107; `g_inviteAccount` (`std::shared_ptr<sgns::GeniusAccount>`) :94, reset :295, loaded via `GeniusAccount::NewFromMnemonic` :1037-1048; `sgns::GeniusSigner::VerifySignature` :1099 (contract note :1083). Symbol homes (single definitions, no GCS-side mirrors): `GeniusSDKGetNode` ../GeniusSDK `src/GeniusSDK.hpp:22` / `src/GeniusSDK.cpp:228`; `GeniusSDKInit`/`InitWithMnemonic`/`Shutdown`/`GetAddress` ../GeniusSDK `src/GeniusSDK.h:228/248/256/383` / `src/GeniusSDK.cpp:234/286/756/569`; `GeniusAccount`/`GeniusSigner` ../SuperGenius `src/account/`. **None of the consumed symbols is defined in the b2cb9d6 swarm pin.** WR-03 tie: the two later `gcs_init` failure paths skip the pairing (review cites :822-827, :841-848) — adjudicated in A1/A2; substrate fact confirmed here. WR-02 tie: teardown ignores the bounded-drain result (`kExitTeardownDrainTimeout` wait, review cites :267-268) while the atexit hook relies on the SDK's static-destruction contract :402-412. | Mixed: the boot/teardown scaffolding is inherited (pre-baseline); the 04.1 develop-diff rewired `gcs_core_ffi.cpp` (147+/328-) around it without changing the pairing structure. | None for this audit (inventory + cross-refs). | Adapter-binary runtime proof blocked by F-SWARM-04 (this is the named gap A5 carries). | None. |

**Severity rollup: 1 Blocker (infrastructure), 2 Warnings, 3 Info. 6 findings.**

---

## 3. GQHSM Gitlink — Verdict Detail (per the brief's attribution rule)

**VERDICT: RETAIN the b2cb9d6 gitlink.** Justification on its own merits:

1. The pin change is exactly the recorded removal — `git -C GNUS-NEO-SWARM diff --stat 43712056734fc41bccc74fe3f9cd7db8767cb32e..b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3` = `.gitmodules | 3 ---` + `GQHSM | 1 -`. **Nothing else changed between the two pins** — the "beyond the GQHSM removal" hazard check returns empty.
2. Provenance cross-checked against the 261113 quick pair (`.planning/quick/261113-gen-need-to-remove-gnus-neo-swarm-gqhsm-beca/261113-gen-{PLAN,SUMMARY}.md`): submodule removal commit `b2cb9d6` on `gsd/quick-remove-gqhsm` (created from detached HEAD `4371205`), parent commit `ccee37b` bumping the gitlink + removing 3 SUBREPOS rows, no push. Every recorded claim verified against current state (gitlink, .gitmodules, SUBREPOS.md, branch, clean tree).
3. No consumer misses GQHSM: zero references in GCS `src/`+`test/`+build files at 26077d0, zero in the three sibling apps' HEADs, zero in `.planning/SUBREPOS.md`. Remaining mentions are historical records and inherited architecture prose (`docs/architecture/*.md`) — correctly never rewritten.
4. Supersession is real: the C++ successor repo is `Super-Genius/GQHSM-CPP` (261113 PLAN objective); nothing in GCS references either the old C# copy or requires the successor today.

Caveat recorded for synthesis (not a defect of the pin): origin/develop still records `4371205` (`git ls-tree 42c2140 GNUS-NEO-SWARM`), so the removal reaches develop only when this branch merges; the removal branch/commits remain local-only per the 261113 record.

---

## 4. Consumed-Symbol Inventory (GeniusSDK / Swarm / SuperGenius surface GCS touches)

| Symbol / API | GCS call site (GCS@26077d0) | Definition home | Underlying dependency | Hazard notes |
|---|---|---|---|---|
| `GeniusSDKGetNode()` → `GeniusNode*` | `src/lib/gcs_storage/gcs_global_db.cpp:84`; `src/ffi/gcs_core_ffi.cpp:375` | **../GeniusSDK** `src/GeniusSDK.hpp:22` / `GeniusSDK.cpp:228` | GeniusSDK (unpinned) | Sole acquisition door for pubsub+graphsync; nullptr ⇒ `Error::SdkNotInitialized` (hpp :72-74 doc); history: this accessor was added by the swarm debug session `neoswarm-geniussdk-missing.md` (resolved 2026-08-19, Option A) after the originally-assumed API turned out never to exist |
| `GeniusNode::GetPubSub()` | `gcs_global_db.cpp:93` | ../GeniusSDK (via `GeniusNode`) | GeniusSDK | Shared GossipPubSub whose lifetime must outlive GcsGlobalDb (hpp :140-144) — GCS relies on SDK-owned lifetime |
| `GeniusNode::GetGraphsyncNetwork()` | `gcs_global_db.cpp:107` | ../GeniusSDK (via `GeniusNode`) | GeniusSDK | BORROWED, never constructed — one protocol-handler slot per libp2p host (hpp :136-138, :166-169); silent-replacement hazard documented at the seam |
| `GeniusSDKInit(basePath, kDevConfig)` / `GeniusSDKInitWithMnemonic` | `src/ffi/gcs_core_ffi.cpp:388 / :392` (kDevConfig :64) | **../GeniusSDK** `src/GeniusSDK.h:228 / :248`, `GeniusSDK.cpp:234 / :286` | GeniusSDK | Wallet contract: empty mnemonic reuses persisted child wallet (:362-367 comment) |
| `GeniusSDKShutdown()` | `src/ffi/gcs_core_ffi.cpp:307` (gated :305) | **../GeniusSDK** `src/GeniusSDK.h:256`, `GeniusSDK.cpp:756` | GeniusSDK | WR-03: two failure paths unpaired (review :822-827, :841-848); SDK static `shared_ptr<GeniusNode>` destruction contract drives the atexit hook (:402-412) |
| `GeniusSDKGetAddress()` → `.address` | `src/ffi/gcs_core_ffi.cpp:876, 982, 1050, 1059, 1107` | **../GeniusSDK** `src/GeniusSDK.h:383`, `GeniusSDK.cpp:569` | GeniusSDK | Process identity source for actor/address provenance across five arms |
| `GeniusAccount` (incl. `NewFromMnemonic`) | `src/ffi/gcs_core_ffi.cpp:94, 295, 1037-1048` (include :32) | **../SuperGenius** `src/account/GeniusAccount.hpp` | SuperGenius install tree | Header resolves ONLY via `${SUPERGENIUS_BUILD_DIR}/SuperGenius/include` (gcs_storage/CMakeLists.txt:38-40) — absent today (F-SWARM-04); not exported by GeniusSDK.hpp |
| `GeniusSigner::VerifySignature` | `src/ffi/gcs_core_ffi.cpp:1099` (include :33) | **../SuperGenius** `src/account/GeniusSigner.hpp` | SuperGenius install tree | Same missing-install blocker; arg-order contract noted at :1083 |
| `sgns::crdt::GlobalDB` (`New`/`AddListenTopic`/`AddBroadcastTopic`/`Put`/`PutLocal`/`Get`/`QueryKeyValues`/`RegisterNewElementCallback`) | wrapped in `src/lib/gcs_storage/gcs_global_db.cpp:160, 183-184, 245-262, 280, 296, 308, 322-329, 390` | **../SuperGenius** `src/crdt/globaldb/globaldb.hpp` (target `sgns::crdt_globaldb`) | SuperGenius | `AddListenTopic` returns void (no failure path, gcs_global_db.cpp:261-262) — joins cannot fail closed at this layer; `Get` conflates missing with failed (entity_store.hpp:72-73 doc) — CR-01 substrate |
| `sgns::ipfs_pubsub::GossipPubSub::Publish/Subscribe` | wrapped in `gcs_global_db.cpp:351, 369` (consumers: ffi :634 live funnel; messaging :229) | thirdparty `ipfs-pubsub` install (`${THIRDPARTY_BUILD_DIR}/ipfs-pubsub/include`, gcs_storage/CMakeLists.txt:44) | Superproject thirdparty (unpinned) | Subscribe callback on GossipSub strand + blocking future (gcs_global_db.hpp:307-313); **no unsubscribe surfaced** — WR-05 substrate |
| `CoreSession::AddListenTopic/AddBroadcastTopic` (raw topic ops) | `src/lib/gcs_core.hpp:114/:122`; consumed via RoomSession registrar `src/lib/gcs_room_session.cpp:37-38, 129, 134` | GCS-owned wrapper over `crdt::GlobalDB` | SuperGenius | Sticky registration — no removal API anywhere in the chain (F-SWARM-05) |
| `CoreSession::Put/Get/PutLocal/QueryKeyValues/RegisterNewElementCallback/Publish/Subscribe` | `src/lib/gcs_core.hpp:131-210`; consumers: entity_store (hpp :5,26,256), messaging (:229), ffi funnels (:634, :893, :937) | GCS-owned wrappers (mapping table in F-SWARM-05) | SuperGenius + thirdparty | Thread contracts documented at the seam (CRDT worker thread / GossipSub strand) |

**Ownership-hazard summary:** (a) single definitions, no GCS-side mirrors for any SDK symbol — clean; (b) the ONE mirror is the GcsGlobalDb component itself (F-SWARM-02, swarm-side); (c) b2cb9d6-vs-4371205 exposure: zero (nothing but GQHSM changed); (d) the swarm pin owns none of the consumed surface — everything compiles from unpinned siblings/superproject trees (F-SWARM-04).

---

## 5. Build-Time Dependency Shape (feeds A5)

What GCS's audited targets actually require at configure/build time, and where it comes from:

| Requirement (GCS@26077d0 file:line) | Source | Pinned? | Present today (read-only check) |
|---|---|---|---|
| `sgns::crdt_globaldb` target (gcs_storage/CMakeLists.txt:19-23) | ../SuperGenius build/config | NO | Config files exist in `../SuperGenius/build/OSX/Debug`; `SuperGenius/include` layout absent |
| `sgns::GeniusSDK` / `_shared` (:27-35) | ../GeniusSDK build | NO (repo at develop b7112e3) | Not checked further — blocked earlier in the chain |
| `${SUPERGENIUS_BUILD_DIR}/SuperGenius/include` (:38-40) — GeniusAccount.hpp, GeniusSigner.hpp | ../SuperGenius install | NO | ABSENT (find GeniusAccount.hpp = 0 results) |
| `${THIRDPARTY_BUILD_DIR}/{ipfs-pubsub,ipfs-lite-cpp,libp2p,boost}/include` (:43-48) | superproject ../thirdparty | NO | `../thirdparty/ipfs-pubsub/OSX` EMPTY; wallet-core EMPTY |
| `${GENIUSSDK_DIR}/src` (:51-53) — GeniusSDK.hpp from source | ../GeniusSDK source | NO | Present (observed b7112e3) |
| wallet-core / evmrelay / MNN / zkLLVM includes (:56-65) | thirdparty + SuperGenius builds | NO | Not individually probed (chain already blocked) |
| GNUS-NEO-SWARM submodule present + its CMake configures (root CMakeLists.txt:46) | gitlink b2cb9d6 | YES | Present, clean |
| dart_api_dl (ffi/CMakeLists.txt:2-5, vendored) | in-repo src/ffi | YES | Present |

**Infrastructure finding (F-SWARM-04):** exactly one of the native dependencies (the swarm submodule) is version-controlled; all headers/libs that gcs_storage and gcs_ffi actually compile against are filesystem-resolved and unpinned, and the required install trees are absent on this machine — independently confirming `4.1-VERIFICATION.md:10`. The configure blocker is therefore structural, not incidental.

---

## 6. App / Pin Impact Matrix (rows for SYNTHESIS)

| Consumer / pin | Consumes this surface? | Evidence | Impact of b2cb9d6 (vs 4371205) | Impact of unpinned SDK/SG trees |
|---|---|---|---|---|
| GCS `gcs_core`/`gcs_storage`/`gcs_ffi`/tests @26077d0 | No swarm symbols; SDK+SuperGenius via F-SWARM-04/F-SWARM-05 tables | src/CMakeLists.txt:17-43; gcs_storage/CMakeLists.txt:9-65; grep neoswarm = namespace only | None on compiled behavior (nothing links neoswarm targets) | Full exposure — build inputs drift with siblings |
| GCS workspace configure | Requires submodule present + configurable | root CMakeLists.txt:46 | Configures GQHSM-free; mirror F-SWARM-02 still compiles | n/a |
| origin/develop @42c2140 | Records OLD swarm pin 4371205 (WITH GQHSM) | `git ls-tree 42c2140 GNUS-NEO-SWARM` | Merge of this branch advances develop to b2cb9d6 (removal still local-only) | n/a |
| ../apps/genius-tube @HEAD | No GQHSM references; app-surface census is A4's scope | `git grep -l GQHSM HEAD` = 0 | None | n/a |
| ../apps/genius-ai-boss @HEAD | No GQHSM references | `git grep -l GQHSM HEAD` = 0 | None | n/a |
| ../apps/GeniusFunding @HEAD | No GQHSM references | `git grep -l GQHSM HEAD` = 0 | None | n/a |
| GNUS-NEO-SWARM itself @b2cb9d6 | Builds its own GcsGlobalDb mirror + GeniusSDK via C `GeniusSDKGetPubSub()` | src/CMakeLists.txt:14; src/storage/* | n/a | Exposed to GeniusSDK API drift independently of GCS |

---

## 7. Coverage Table

| Brief question (Task 3 action block) | Answer | Evidence pointer |
|---|---|---|
| Read the 261113 quick PLAN/SUMMARY pair | Done; all recorded claims re-verified against current state | Section 3; F-SWARM-01 |
| `git -C GNUS-NEO-SWARM diff --stat 4371205..b2cb9d6` | Exactly `.gitmodules` (3 del) + `GQHSM` gitlink (1 del); nothing else | F-SWARM-01 |
| `.gitmodules` has no GQHSM section at b2cb9d6 | Confirmed — only `[submodule "build"]` | F-SWARM-01 |
| Parent gitlink records b2cb9d6 | Confirmed at 26077d0 (and already at c56bc17; develop still 4371205) | F-SWARM-01 |
| SUBREPOS.md carries no GQHSM row | Confirmed (0 rows; GNUS-NEO-SWARM/ + build/ retained) | F-SWARM-01 |
| Domain verdict on the gitlink (expected RETAIN — justify/refute) | RETAIN, justified on evidence | Section 3 |
| Does anything in GCS or the apps still reference GQHSM (grep develop-diff and src/) | No — src/test/build = 0; develop-diff mentions are .planning records only; 3 sibling apps = 0 | F-SWARM-01 |
| CoreSession raw AddListenTopic/AddBroadcastTopic/Publish/Subscribe/Get/Put inventory + absence of unsubscribe tied to WR-05 | Complete inventory; no unsubscribe confirmed | F-SWARM-05; Section 4 |
| QueryKeyValues/PutLocal/RegisterNewElementCallback/GetAddress usage through gcs_storage | Inventoried with file:line + owners | Section 4 |
| EnsureSdkBooted/GeniusSDKShutdown/GeniusAccount.hpp in gcs_core_ffi.cpp tied to WR-02/WR-03 | Inventoried; pairing structure + gap cross-refs recorded | F-SWARM-06 |
| Owning repo per symbol (swarm vs ../GeniusSDK) — verified by locating definitions | Every consumed symbol located; NONE defined in the swarm pin | Section 4 |
| Ownership hazards: single definitions vs mirrors | SDK symbols single-def; GcsGlobalDb mirrored (swarm side) | F-SWARM-02; Section 4 |
| Thread/lifecycle contracts GCS relies on | Documented (CRDT worker thread; GossipSub strand; blocking Subscribe future; SDK static node destruction) | F-SWARM-05, F-SWARM-06 |
| Anything GCS consumes that b2cb9d6 changed vs 4371205 | Nothing — diff beyond GQHSM removal is empty | F-SWARM-01 |
| Build-time dependency shape + configure blocker as infrastructure finding ( GeniusAccount.hpp per why_human) | Delivered; blocker independently re-verified read-only | F-SWARM-04; Section 5 |
| Inventory what GCS's build requires from the pin (CMakeLists include/link lines) | Delivered — pin contributes configure-scope presence only | F-SWARM-03; Section 5 |
| App/pin impact matrix rows | Delivered | Section 6 |
| UNANSWERED questions | None unanswered; two items deliberately routed to owner gate (see Synthesis) | Section 8 |

---

## 8. Synthesis-Ready Block

### Suggested dispositions (grep-able)

```
DISPOSITION F-SWARM-01 GQHSM-gitlink : RETAIN pin b2cb9d6 — evidence-only, no action; note develop still on 4371205 until merge
DISPOSITION F-SWARM-02 GcsGlobalDb-mirror : WARNING — propose owner ruling to delete GNUS-NEO-SWARM src/storage + test/storage (submodule-repo change, not GCS-schedulable); until ruled, record mirror as dead code in swarm
DISPOSITION F-SWARM-03 stale-linkage-comment : WARNING — comment-level correction in src/ffi/CMakeLists.txt:20-34 (re-derive or drop the MNN/-Bsymbolic rationale); link-option change itself is owner-gate
DISPOSITION F-SWARM-04 unpinned-native-deps : BLOCKER(infra) — owner action: rebuild thirdparty/SuperGenius install trees; rule on pinning GeniusSDK+SuperGenius; feeds A5 minimum-baseline gate
DISPOSITION F-SWARM-05 core-session-inventory : INFO — no action; WR-05 substrate confirmed (no unsubscribe in chain)
DISPOSITION F-SWARM-06 sdk-lifecycle-inventory : INFO — no action; WR-02/WR-03 cross-refs for A1/A2; account headers blocked by F-SWARM-04
```

### RETAIN/REFACTOR/REHOME/DISCARD votes — develop-diff changes in THIS domain (42c2140..26077d0)

The develop-diff's 34 files intersect this domain in exactly two paths:

| Develop-diff change | Vote | Rationale |
|---|---|---|
| `GNUS-NEO-SWARM` gitlink (4371205→b2cb9d6; classified on own merits per brief) | **RETAIN** | Pure hygiene, fully evidenced (Section 3); carries to develop on merge |
| `.planning/SUBREPOS.md` (GQHSM row removals) | **RETAIN** | Documentation of the same removal; matches reality |

All other develop-diff files (src/lib, src/ffi, test) are A1/A2 territory; their swarm/SDK *usage* sites were inventoried here (Sections 4-5) and introduce no new dependency edges beyond the inherited shape.

### Open questions for the owner gate

1. **Mirror deletion ruling (F-SWARM-02):** authorize deleting the swarm's `src/storage/` + `test/storage/` in the GNUS-NEO-SWARM repo (its own branch/commit), or accept a documented-dead mirror?
2. **Pinning ruling (F-SWARM-04):** should GeniusSDK and SuperGenius become pinned (gitlink/submodule or recorded-SHA contract) so GCS native builds are reproducible, at the known cost of submodule-surface growth — or remain filesystem dependencies with the install-tree repair as the only gate?
3. **Stale link-option rationale (F-SWARM-03):** is `-Wl,-Bsymbolic-functions` on Linux still required now that no neoswarm target is linked (i.e., is the MNN double-registry scenario reachable via the real chain gcs_core→gcs_storage→sgns::GeniusSDK)? Behavior-visible only on Linux builds — owner decides whether to verify or drop.

---

## 9. Read-Only Boundary — Post-Audit Confirmation

The only file written by this task is this artifact. No checkout, branch switch, stash, commit, push, fetch, build, configure, or test run occurred in GCS, GNUS-NEO-SWARM, ../GeniusSDK, or ../SuperGenius. Submodule inspected as it stands at b2cb9d6 (all other-revision reads via `git -C GNUS-NEO-SWARM show <sha>:<path>`). Pre-existing dirty files (.idea/*, two VERIFICATION.md files, system/MILESTONES.md) untouched.
