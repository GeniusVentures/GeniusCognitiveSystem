# GCS-level source tree: storage, api server, FFI.
# Built as part of the parent GeniusCogntiveSystem build (root CMakeLists add_subdirectory(src)).

add_library(gcs_core
        lib/gcs_core.cpp
        lib/gcs_entity_store.cpp
        lib/gcs_crypto.cpp
        lib/gcs_messaging.cpp
        lib/gcs_membership.cpp
        lib/gcs_room_session.cpp
        lib/gcs_room_session_codec.cpp
)

# D-39 (04.1-05 Task 4): the lib-to-FFI include fence. gcs_core deliberately
# exports NO src-root include path: its own TUs compile with same-directory
# quoted includes plus the interface dirs of its links (gcs_storage exposes
# src/lib; gcs_proto the generated dir), so "ffi/..." cannot resolve from
# inside the library. Consumers that legitimately need the src root declare it
# themselves — gcs_ffi exports src/ PUBLIC for itself and the FFI tests, and
# the gcs_test macro adds it for lib-only test targets. The
# gcs_fence_negative_compile ctest row enforces the fence on every ctest lane.

target_link_libraries(gcs_core PUBLIC
    spdlog::spdlog
    fmt::fmt
    OpenSSL::Crypto
)

# gcs_proto — protobuf wire contract (D-26/D-29); leaf target, must precede ffi.
add_subdirectory(proto)

add_subdirectory(lib/gcs_storage)

# gcs_storage — hard required (project Conditional Compilation rule: missing required
# libraries fail at configure time, never degrade to a stub).
if(TARGET gcs_storage)
    target_link_libraries(gcs_core PUBLIC gcs_storage)
else()
    message(FATAL_ERROR "gcs_storage target not found — src/lib/gcs_storage must be configured before gcs_core")
endif()

# gcs_proto — hard required (02-01): gcs_entity_store's record types come from
# the generated gcs_chat.pb.h; PUBLIC because the entity-store headers expose
# SpaceRecord/RoomRecord in public signatures (test consumers link gcs_core only).
if(TARGET gcs_proto)
    target_link_libraries(gcs_core PUBLIC gcs_proto)
else()
    message(FATAL_ERROR "gcs_proto target not found — src/proto must be configured before gcs_core links entity records")
endif()

# gcs_ffi — SHARED library exposing the topic pub/sub C ABI (D-02); after proto
# (gcs_ffi links gcs_proto) and gcs_core.
add_subdirectory(ffi)

# Flutter/Dart app — always configured; skips itself with a warning only
# when dart/flutter are absent from PATH (e.g. C++-only CI runners).
add_subdirectory(app)
