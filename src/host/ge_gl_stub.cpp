// Headless no-op GeGl stub for native builds without OpenGL ES 3 / EGL.
// Software GE rendering runs directly in Ge when no GL backend is attached.

#include "ge_gl.hpp"

namespace pspweb {

GeGl::GeGl(psprecomp::GuestMemory &memory) : memory_(memory) {}
GeGl::~GeGl() = default;

bool GeGl::init() { return false; }
bool GeGl::is_gpu_target(std::uint32_t, std::uint32_t, std::uint32_t) const { return false; }
bool GeGl::prepare_vram_read(std::uint32_t, std::uint32_t) { return false; }
void GeGl::set_state(const GlDrawState &) {}
void GeGl::triangle(const GlVertex &, const GlVertex &, const GlVertex &) {}
void GeGl::flush() {}
void GeGl::forget_texture(const void *) {}
void GeGl::before_transfer(const TransferRect &, const TransferRect &) {}
void GeGl::after_transfer(const TransferRect &) {}
void GeGl::present(std::uint32_t, std::uint32_t, std::uint32_t, GLuint, int, int) {}
void GeGl::invalidate_textures() {}
void GeGl::set_top_banner(const std::uint8_t *, int, int) {}
int GeGl::set_render_scale(int) { return 1; }
int GeGl::max_render_scale() const { return 1; }
void GeGl::report_targets() const {}

} // namespace pspweb
