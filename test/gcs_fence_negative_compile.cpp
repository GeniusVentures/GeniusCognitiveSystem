/**
 * @file       gcs_fence_negative_compile.cpp
 * @brief      D-39 (04.1-05 Task 4) — the lib-to-FFI include fence probe.
 * @details    This scratch translation unit is compiled the way a gcs_core
 *             translation unit is compiled (gcs_core's own include paths
 *             only) and MUST FAIL TO COMPILE: the FFI header must be
 *             unresolvable from inside the library. The registered ctest row
 *             builds this target with WILL_FAIL semantics, so the fence
 *             holds exactly when the test passes; a reopened fence lets this
 *             compile succeed and turns the lane red.
 * @copyright  (c) 2026 GNUS.AI
 */

#include "ffi/gcs_core.h"

int main()
{
    return 0;
}
