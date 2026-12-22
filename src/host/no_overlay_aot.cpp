// SPDX-License-Identifier: MIT
// Fallback stub used in Pure Interpreter builds and unit tests when no AOT overlays are linked.

#include "overlay_dispatch.hpp"

namespace hell2k {
const OverlayAotEntry *overlay_aot_entries(std::size_t &count_out) noexcept {
    count_out = 0u;
    return nullptr;
}
} // namespace hell2k
