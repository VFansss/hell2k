// SPDX-License-Identifier: MIT
// PSP-V-JIT dynamic Allegrex CPU engine for WebAssembly and ARM64.

#pragma once

#include "jit_block.hpp"
#include "psprecomp/runtime.hpp"

#include <cstddef>
#include <cstdint>

namespace pspvjit {

[[nodiscard]] const char *version() noexcept;

// Compiled JIT block signature (shared by both WASM and ARM64 backends):
//   Returns next guest PC, or 0 on slow-memory bailout (with ctx->pc set to the faulting op).
using JitBlockFn = std::uint32_t (*)(void *ctx_ptr, std::uint8_t *ram_ptr);

// These defaults are also the engine's initial settings. 4096 blocks filled up during boot and menus.
struct JitConfig {
    bool enabled = true;
    std::uint32_t hot_threshold = 256u;
    std::uint32_t max_compiled_blocks = 16384u;
};

struct JitStats {
    std::uint64_t compiled_blocks{0u};
    std::uint64_t rejected_blocks{0u};
    std::uint64_t jit_hits{0u};
    std::uint64_t jit_bailouts{0u};
    std::uint64_t interp_fallbacks{0u};
    double compile_ms{0.0};
    const char *backend_name{"none"};
};

// Runtime toggle & configuration (thread-safe for startup/benchmark A/B switching).
void configure_jit(const JitConfig &cfg) noexcept;
[[nodiscard]] JitConfig jit_config() noexcept;
[[nodiscard]] bool jit_enabled() noexcept;
void set_jit_enabled(bool enabled) noexcept;

// Flush all compiled blocks (e.g., on reset or benchmark A/B run).
void reset_jit() noexcept;

// Current diagnostic counters.
[[nodiscard]] JitStats jit_stats() noexcept;

// Main entry point wired as psprecomp::set_runtime_missing_code_handler (or called from overlay dispatch).
// Executes hot MIPS basic blocks via the active JIT backend (WASM on Emscripten, ARM64 on AArch64),
// transparently falling back to psprecomp::interpret for cold/unsupported blocks.
void execute_jit_or_interpret(psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx);

} // namespace pspvjit
