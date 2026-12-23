// Empty generated-function registry for Zero-Build Pure Interpreter mode.
// Contains zero game code; all MIPS instructions execute through patch 0010's
// runtime interpreter while sharing the exact same HLE host and WebGL2 GE.

#include "psprecomp/runtime.hpp"

namespace psprecomp {

// tools/publish_check.py looks for this text in every program before it is published. This file is linked
// only when no recompiled game code is, so a program without the text must stay private.
void register_generated_functions(Runtime &) {
    static const char *volatile marker = "HELL2K-NO-GAME-CODE";
    (void)marker;
}

} // namespace psprecomp
