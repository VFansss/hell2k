// SPDX-License-Identifier: MIT
// Minimal Desktop OpenGL 3.3 Core function loader implementation.

#include "gl_desktop.hpp"

#include <iostream>
#include <string_view>

#define HELL2K_GL_DEF(type, name) type hell2k_##name = nullptr;
HELL2K_GL_FUNCS(HELL2K_GL_DEF)
#undef HELL2K_GL_DEF

namespace {
void APIENTRY clear_depthf_fallback(GLfloat d) {
    glClearDepth(static_cast<GLdouble>(d));
}
} // namespace

bool hell2k_load_desktop_gl(void *(*loader)(const char *)) noexcept {
    if (!loader) return false;
    bool ok = true;
#define HELL2K_GL_LOAD(type, name) \
    hell2k_##name = reinterpret_cast<type>(loader(#name)); \
    if (!hell2k_##name) { \
        if (std::string_view(#name) != "glClearDepthf") { \
            std::cerr << "[hell2k-gl] missing OpenGL entry point: " #name "\n"; \
            ok = false; \
        } \
    }
    HELL2K_GL_FUNCS(HELL2K_GL_LOAD)
#undef HELL2K_GL_LOAD

    if (!hell2k_glClearDepthf) {
        hell2k_glClearDepthf = &clear_depthf_fallback;
    }
    return ok;
}
