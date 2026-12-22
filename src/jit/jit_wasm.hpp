// SPDX-License-Identifier: MIT
// Portable WebAssembly binary JIT emitter for MIPS Allegrex basic blocks.
// Emits standard MVP .wasm modules (validated by WebAssembly.validate on all browsers & Node.js).

#pragma once

#include "jit_block.hpp"
#include "jit_engine.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pspvjit {

struct WasmMemorySpec {
    bool shared = false;
    std::uint32_t min_pages = 1u;
    std::uint32_t max_pages = 0u; // required when shared == true
};

// Emits a complete, valid WebAssembly binary module exporting `run(ctx: i32, ram: i32) -> i32`.
// Works on ALL host platforms (including native desktop tests & Node.js verification).
[[nodiscard]] std::vector<std::uint8_t> emit_wasm_block(const JitBlockIR &ir,
                                                        const WasmMemorySpec &mem_spec = {});

#if defined(__EMSCRIPTEN__)
[[nodiscard]] bool wasm_jit_available() noexcept;
[[nodiscard]] WasmMemorySpec wasm_jit_memory_spec() noexcept;
[[nodiscard]] int wasm_jit_compile(const std::uint8_t *bytes, std::size_t size) noexcept;
[[nodiscard]] JitBlockFn wasm_jit_get_fn(int handle) noexcept;
[[nodiscard]] std::uint32_t wasm_jit_call(int handle, void *ctx_ptr, std::uint8_t *ram_ptr) noexcept;
void wasm_jit_reset() noexcept;
#endif

} // namespace pspvjit
