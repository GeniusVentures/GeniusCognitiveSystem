# Deferred Items — Phase 04.1

## Workspace build-state drift blocks any fresh GCS configure (found 2026-11-30, plan 04.1-04)

Out of scope for 04.1-04 (environment, not code). Evidence gathered while trying to
run the plan's `ninja -C build/OSX/Debug` gate from a clean worktree at base `c56bc17`:

1. **`thirdparty/build/OSX/Debug` lost several install trees on 2026-11-09**
   (dirs now contain only `src/`+`tmp/` stamps): `protobuf`, `libp2p`, `ipfs-pubsub`,
   `ipfs-lite-cpp`, `cares`, `rocksdb`, `libssh2`, `wallet-core`, `shaderc`, and an
   empty `MNN/include` + `MNN/lib`. `cmake/CommonBuildParameters.cmake`'s
   `find_package(Protobuf/MNN CONFIG REQUIRED)` therefore fails configure.
   Complete substitutes exist on disk (`protobuf_host` install in Debug is universal
   and complete; `OSX/Release/MNN` is complete/universal; other wiped packages have
   Release installs) but the Debug tree itself is broken for any fresh configure —
   including the user's own main checkout.
2. **SuperGenius was rebuilt (Nov 9) with a new per-target build layout** and its old
   install tree `SuperGenius/build/OSX/Debug/SuperGenius/{include,lib/cmake/...}` is
   gone. `cmake/CommonBuildParameters.cmake:512-535` still points
   `SuperGenius_DIR`/`ProofSystem_DIR`/`SGProcessingManager_DIR`/`evmrelay_DIR` at the
   old layout. The new tree has `*Config.cmake` files at the build root but NO
   `*Targets.cmake` exports yet, so the old-layout paths cannot be repointed either.
   `account/GeniusAccount.hpp` (included by `gcs_core_ffi.cpp`) now exists only in
   the SuperGenius source tree, not in any install tree.
3. **Consequence:** `ninja -C build/OSX/Debug`, `ctest`, and the clang-tidy gate
   (no clang-tidy binary installed anywhere on this machine, and no compile DB
   without configure) could not be run for 04.1-04. What WAS run instead: both
   changed TUs compiled clean (0 warnings) against the recorded flags with the
   missing includes remapped to their surviving equivalents; the full Flutter suite
   passed (81 passed / 1 native test skipped by design); all grep acceptance
   criteria pass exactly.

**Suggested owner action:** rebuild/install the thirdparty OSX/Debug packages (or
restore them), finish or re-export the SuperGenius package configs, then re-run the
C++ regression for phase 04.1 (`ctest --test-dir build/OSX/Debug`) before treating
CPLX-01/02/03 as verified at the suite level.

## gcs_core_ffi.cpp is a pre-existing clang-format outlier

The repo `.clang-format` sets `PointerAlignment: Right`, but the checked-in
`src/ffi/gcs_core_ffi.cpp` (and `test/test_gcs_ffi.cpp`) use Left-attached
pointers/references and 8-space switch-case labels throughout. `clang-format
--dry-run --Werror` fails on the HEAD copy of both files (violations from line 3).
A whole-file reformat would bury this plan's surgical diff, so 04.1-04 kept the
file's local style; the two new tests ARE clang-format-clean per
`git-clang-format`. A dedicated style-only commit (whole-file `clang-format -i`) is
the clean way to close this if wanted.
