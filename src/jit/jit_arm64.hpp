// SPDX-License-Identifier: MIT
// Portable ARM64 (AArch64) dynamic JIT emitter for MIPS Allegrex basic blocks.
// Runs natively on Android arm64-v8a, macOS Apple Silicon, and Linux ARM64;
// encoding is also compiled and unit-tested on x86_64 hosts.

#pragma once

#include "jit_block.hpp"
#include "jit_engine.hpp"

#include <cstdint>
#include <vector>

namespace pspvjit {

// Emits raw 32-bit AArch64 machine code words for `ir` (leaf function: X0=ctx, X1=ram -> W0=next_pc).
[[nodiscard]] std::vector<std::uint32_t> emit_arm64_block(const JitBlockIR &ir);

#if defined(__aarch64__) || defined(_M_ARM64)
[[nodiscard]] bool arm64_jit_available() noexcept;
[[nodiscard]] JitBlockFn arm64_jit_compile(const JitBlockIR &ir) noexcept;
void arm64_jit_reset() noexcept;
#endif

} // namespace pspvjit
