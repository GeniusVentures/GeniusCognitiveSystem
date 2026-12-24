# GCS-root test tree (01-04): GTest discovery + gcs_test macro + smoke-test
# registration. Mirrors the GNUS-NEO-SWARM test CMakeLists (GTest discovery
# block copied verbatim; the helper macro carries the gcs_ name here; no
# external test-data-dir define is needed for these smoke tests).
#
# Wired by cmake/CommonBuildParameters.cmake's add_subdirectory(${PROJECT_ROOT}/test
# ...) hook, gated on BUILD_TESTS (binary dir gcs_test — NEO-SWARM's own
# CommonBuildParameters already claims ${CMAKE_BINARY_DIR}/test).

find_package(GTest QUIET)

if(NOT GTest_FOUND)
    find_path(GTEST_INCLUDE_DIR gtest/gtest.h
        PATHS ${THIRDPARTY_BUILD_DIR}/GTest/include
              ${CMAKE_SOURCE_DIR}/../thirdparty/GTest/googletest/include
    )
    find_library(GTEST_LIB gtest
        PATHS ${THIRDPARTY_BUILD_DIR}/GTest/lib
    )
    find_library(GTEST_MAIN_LIB gtest_main
        PATHS ${THIRDPARTY_BUILD_DIR}/GTest/lib
    )
    if(GTEST_INCLUDE_DIR AND GTEST_LIB)
        add_library(GTest::GTest UNKNOWN IMPORTED)
        set_target_properties(GTest::GTest PROPERTIES
            IMPORTED_LOCATION ${GTEST_LIB}
            INTERFACE_INCLUDE_DIRECTORIES ${GTEST_INCLUDE_DIR}
        )
        add_library(GTest::Main UNKNOWN IMPORTED)
        set_target_properties(GTest::Main PROPERTIES
            IMPORTED_LOCATION ${GTEST_MAIN_LIB}
        )
        set(GTest_FOUND TRUE)
    endif()
endif()

if(NOT GTest_FOUND)
    message(WARNING "GTest not found — skipping tests")
    return()
endif()

enable_testing()

# Helper macro. Options:
#   OWN_MAIN — the source provides main() (gcs_exit_main.hpp) instead of
#   linking GTest::Main. Used by SDK-node-booting tests whose detached
#   retry stragglers must never see static destruction (see header).
macro(gcs_test name sources libs)
    set( _GCS_TEST_OPTIONS "" )
    foreach( _arg IN ITEMS ${ARGN} )
        list( APPEND _GCS_TEST_OPTIONS ${_arg} )
    endforeach()
    add_executable(${name} ${sources})
    # GTest::Main must precede ${libs}: SuperGenius static libs PUBLIC-export
    # Boost::unit_test_framework, whose archive defines main(). If it precedes
    # gtest_main, ld pulls unit_test_main.o and init_unit_test_suite goes undefined.
    if( OWN_MAIN IN_LIST _GCS_TEST_OPTIONS )
        target_link_libraries(${name} PRIVATE
            GTest::GTest
            ${libs}
        )
    else()
        target_link_libraries(${name} PRIVATE
            GTest::GTest
            GTest::Main
            ${libs}
        )
    endif()
    add_test(NAME ${name} COMMAND ${name})
    # 04.1-05 Task 4 (D-39): lib-only test TUs resolve "lib/..." includes
    # directly — the src root left gcs_core's interface when the lib-to-FFI
    # include fence landed (see src/CMakeLists.txt).
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
    # Windows: two DLLs the test exes import live outside their output dir
    # (gcs_test/Release) and Windows has no build-tree rpath:
    #   - vulkan-1.dll: every test links the SuperGenius static chain, which
    #     pulls the vendored Vulkan loader; hosted CI runners (windows-2022
    #     fallback) ship no Vulkan runtime, and without the DLL next to the exe
    #     the process dies with 0xc0000135 before main() runs (run 35904291986,
    #     all 7 tests). Ported from SuperGenius cmake/functions.cmake addtest();
    #     VULKAN_RUNTIME_DLL is resolved in cmake/CommonBuildParameters.cmake.
    #   - gcs_ffi.dll: the FFI tests link the dylib, which the linker places in
    #     gcs_src/ffi/Release, not next to the tests.
    # copy_if_different makes repeat builds no-ops.
    if(WIN32)
        if(VULKAN_RUNTIME_DLL)
            add_custom_command(TARGET ${name} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${VULKAN_RUNTIME_DLL}" "$<TARGET_FILE_DIR:${name}>/vulkan-1.dll")
        endif()
        if("${libs}" MATCHES "(^|;)gcs_ffi(;|$)")
            add_custom_command(TARGET ${name} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:gcs_ffi>" "$<TARGET_FILE_DIR:${name}>")
        endif()
    endif()
endmacro()

# 04.1-05 Task 4 (D-39): the lib-to-FFI include fence, enforced as a ctest row
# on every lane. gcs_fence_negative_compile.cpp is compiled the way a gcs_core
# TU is compiled (gcs_core's own include paths only — it links gcs_core
# PRIVATE, so gcs_ffi's src-root export and the gcs_test macro path above are
# never applied) and the compile MUST FAIL. The test builds exactly that
# target and inverts the result: green = the fence holds; red = "ffi/..." is
# reachable from inside the library again. EXCLUDE_FROM_ALL keeps it out of
# the normal build; only the ctest row materializes it.
if(TARGET gcs_core)
    add_executable(gcs_fence_negative_compile EXCLUDE_FROM_ALL
        gcs_fence_negative_compile.cpp
    )
    # The project's legacy directory-level include of the src root
    # (cmake/CommonBuildParameters.cmake "Project include root") is baked into
    # every target's INCLUDE_DIRECTORIES at creation and would defeat the
    # fence — clear it so this TU sees ONLY gcs_core's own interface paths
    # (from the PRIVATE link below: src/lib via gcs_storage, the generated
    # proto dir, the third-party dirs) and never the src root.
    set_target_properties(gcs_fence_negative_compile PROPERTIES INCLUDE_DIRECTORIES "")
    target_link_libraries(gcs_fence_negative_compile PRIVATE gcs_core)
    add_test(NAME gcs_fence_negative_compile
             COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}
                     --target gcs_fence_negative_compile --config $<CONFIG>)
    set_tests_properties(gcs_fence_negative_compile PROPERTIES WILL_FAIL TRUE)
else()
    message(STATUS "gcs_core target absent — skipping the D-39 fence check (standalone configure)")
endif()

# Moved GlobalDB lifecycle test (01-01) — exercises the GcsGlobalDb component
# directly; links the root-repo gcs_storage target (D-25 moved the component
# out of the submodule). Target name is test_gcs_storage (not test_gcs_global_db):
# the submodule's own test tree still registers a test_gcs_global_db executable,
# and duplicate target names are a CMake configure error (CMP0002) whenever both
# test trees configure in one build. Same source file, same gcs_storage linkage.
gcs_test(test_gcs_storage    test_gcs_global_db.cpp  "gcs_storage;neoswarm_common;sgns::crdt_globaldb")
# SDK-wiring regression (2026-08-27 handler-clobber bug): separate binary —
# GeniusSDKInit/Shutdown toggle a process-global node, which must not leak into
# the option-C tests above. Links gcs_storage (PUBLIC: GeniusSDK_shared +
# SuperGenius/GeniusSDK include dirs); skips when the node cannot boot.
gcs_test(test_gcs_global_db_sdk test_gcs_global_db_sdk.cpp "gcs_storage;neoswarm_common;sgns::crdt_globaldb" OWN_MAIN)
# CORE-05 substrate smoke (01-04 Task 2): CoreSession lifecycle + topic + Put/Get
# round-trip over an injected port-0 GossipPubSub.
gcs_test(test_gcs_core_smoke test_gcs_core_smoke.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 2 entity catalog (02-01 Task 3): EntityStore create/update/derived-join/
# tombstone/restart over the same injected-pubsub seam (same libs as the smoke
# test — EntityStore lives in gcs_core).
gcs_test(test_gcs_entities test_gcs_entities.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 3 crypto adapter (03-04 Task 1/2): pure unit tests over the stateless
# OpenSSL adapter — no pubsub/DB fixture, links gcs_core (which carries the
# OpenSSL::Crypto link line after Task 2).
gcs_test(test_gcs_crypto test_gcs_crypto.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 3 Messaging component (03-04 Task 1/3): injected-pubsub send/receive/
# history/dedupe + encrypted/plaintext both-path coverage over gcs::Messaging.
gcs_test(test_gcs_messaging test_gcs_messaging.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 3 two-node integration (03-06): live cross-node delivery, converged
# histories, at-rest opacity, and restart replay over the REAL GossipSub
# transport (two nodes in one process, ../SuperGenius multinode pattern).
gcs_test(test_gcs_messaging_multinode test_gcs_messaging_multinode.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 4 Membership component (04-03 Task 2): member roster + five-tier
# permission matrix + capability-token invite mint/redeem (write-at-redeem) +
# D-03 Super Admin demotion guard + D-07 dormant-until-approved, over the same
# injected-pubsub seam (Membership lives in gcs_core).
gcs_test(test_gcs_membership test_gcs_membership.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 4.1 RoomSession service (04.1-03): lib-only unit suite over the injected
# topic registrar — the joined-topic registry, derived joins/leave/eviction, and
# the send/create/update denials. D-33: links gcs_core WITHOUT gcs_ffi, so the
# rules must pass inside src/lib rather than through adapter code.
gcs_test(test_gcs_room_session test_gcs_room_session.cpp "gcs_core;gcs_storage;neoswarm_common")
# Phase 4 two-node integration (04-03 Task 3): remote member-list convergence
# (P6) over the REAL GossipSub transport — mint on A, redeem on B, both rosters
# converge through the CRDT heal callback wired per node.
gcs_test(test_gcs_membership_multinode test_gcs_membership_multinode.cpp "gcs_core;gcs_storage;neoswarm_common")
# FFI ABI smoke (01-04 Task 3): config-bytes gcs_init failure classes, arg
# validation, shutdown-null. Also links gcs_proto so the test can serialize a
# gcs::chat::GcsConfig via gcs_chat.pb.h (D-29 codec-tagged init bytes).
gcs_test(test_gcs_ffi        test_gcs_ffi.cpp        "gcs_ffi;gcs_proto;fmt::fmt" OWN_MAIN)
# 04.1-05 Task 2 (CR-02): the adapter regressions wire-seed real-signed member
# records through the adapter session, so the test TU includes
# account/GeniusSigner.hpp from the GeniusSDK source tree (the same path
# gcs_storage consumes). Those C++ symbols come from the gcs_ffi dylib's
# exports — gcs_core is NOT linked here (it would embed a second SuperGenius
# static chain and trip the MNN duplicate registry on ELF Debug lanes).
# fmt::fmt is the one leaf library linked: the TU instantiates fmt through
# the lib headers with spdlog in header-only mode (this target links no
# spdlog target), and its x86_64 Debug slice references fmt symbols the
# dylib does not export.
# The CR-02 adapter regressions include lib headers (CoreSession seeding,
# EntityStore/Membership construction, the shared member-payload builder),
# whose vendored common/ headers and the CoreSession chain need the same
# third-party include dirs gcs_storage exports for exactly this purpose.
# gcs_storage is NOT linked (that would embed the SuperGenius static chain
# into the exe — the documented ELF-Debug MNN duplicate-registry hazard);
# the interface DIRECTORIES are declared instead, mirroring
# src/lib/gcs_storage/CMakeLists.txt plus gcs_core's spdlog/fmt/OpenSSL
# includes. The C++ symbols themselves resolve from the gcs_ffi dylib's
# exports.
target_include_directories(test_gcs_ffi PRIVATE
    "${GENIUSSDK_DIR}/src"
    "${THIRDPARTY_BUILD_DIR}/boost/build/include"
    "${THIRDPARTY_BUILD_DIR}/ipfs-pubsub/include"
    "${THIRDPARTY_BUILD_DIR}/ipfs-lite-cpp/include"
    "${THIRDPARTY_BUILD_DIR}/libp2p/include"
    "${THIRDPARTY_BUILD_DIR}/wallet-core/include"
    "${THIRDPARTY_BUILD_DIR}/spdlog/include"
    "${THIRDPARTY_BUILD_DIR}/fmt/include"
    "${THIRDPARTY_BUILD_DIR}/openssl/build/include"
    "${SUPERGENIUS_BUILD_DIR}/SuperGenius/include"
    "${SUPERGENIUS_BUILD_DIR}/SuperGenius/include/evmrelay"
    "${MNN_INCLUDE_DIR}"
)
# CR-01 regression (01 code review): two init/send/shutdown cycles against the
# SAME db_path — session A's persisted records must survive session B. Own
# binary for the same reason as test_gcs_global_db_sdk (GeniusSDKInit toggles
# a process-global node). gcs_ffi is listed FIRST: the node this test boots via
# the dylib's exported GeniusSDKInit must be the node gcs_init (inside the
# dylib) sees — the dylib must win symbol resolution over the SDK archives
# dragged in transitively by gcs_storage (used only for the verification-side
# injected-pubsub store). src/ffi is added for the vendored Dart API_DL
# headers the fake post hook installs through the exported Dart_InitializeApiDL.
gcs_test(test_gcs_ffi_sdk    test_gcs_ffi_sdk.cpp    "gcs_ffi;gcs_storage;neoswarm_common;gcs_proto" OWN_MAIN)
target_include_directories(test_gcs_ffi_sdk PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/ffi"
)
# MSVC only: this binary links gcs_ffi (whose DLL embeds and exports
# GeniusSDKInit/GeniusSDKShutdown) AND gcs_storage, whose PUBLIC chain
# drags the static GeniusSDK.lib defining the same symbols -> LNK2005
# (run 35810498890, first Windows configure that got past zlib). /FORCE:MULTIPLE
# keeps the FIRST definition — gcs_ffi is listed first in target_link_libraries,
# so the DLL's exports win, which is exactly the documented Linux-side intent
# ("the dylib must win symbol resolution over the SDK archives"). Scoped to
# this binary only; other link combinations are unaffected.
if(MSVC)
    target_link_options(test_gcs_ffi_sdk PRIVATE /FORCE:MULTIPLE)
endif()
# Live-app regression (2026-09-19 UAT bug): a lone Flutter app reaches gcs_init
# with NO GeniusSDK node in the process — gcs_init must boot the embedded node
# itself (empty-mnemonic child-wallet path). This binary never boots the SDK
# directly; the cold-boot path IS the test. Same gcs_ffi-first linkage and
# process-global-node isolation as test_gcs_ffi_sdk; skips only when a direct
# SDK probe proves the environment cannot boot a node at all.
gcs_test(test_gcs_ffi_coldboot test_gcs_ffi_coldboot.cpp "gcs_ffi;gcs_storage;neoswarm_common;gcs_proto" OWN_MAIN)
target_include_directories(test_gcs_ffi_coldboot PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/ffi"
)
# Same MSVC dual-definition situation as test_gcs_ffi_sdk above.
if(MSVC)
    target_link_options(test_gcs_ffi_coldboot PRIVATE /FORCE:MULTIPLE)
endif()
