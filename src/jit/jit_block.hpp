// SPDX-License-Identifier: MIT
// Clean-room MIPS Allegrex basic-block analyzer for the portable PSPRecomp JIT engine.
// Zero game-specific dependencies — reusable across any PSPRecomp project.

#pragma once

#include "psprecomp/decoder.hpp"
#include "psprecomp/guest_memory.hpp"
#include "psprecomp/runtime.hpp"

#include <cstdint>
#include <vector>

namespace pspjit {

inline constexpr std::uint32_t kMainRamBase = 0x08000000u;
inline constexpr std::uint32_t kMainRamSize = 0x02000000u;
inline constexpr std::uint32_t kOverlayMinPc = 0x09F00000u;
inline constexpr std::size_t kMaxJitBlockOps = 64u;
inline constexpr std::size_t kMinJitBlockOps = 2u;

struct JitOp {
    std::uint32_t pc{0u};
    psprecomp::OpcodeKind kind{psprecomp::OpcodeKind::Nop};
    std::uint8_t rs{0u};
    std::uint8_t rt{0u};
    std::uint8_t rd{0u};
    std::uint8_t sa{0u};
    std::int32_t imm{0};
    std::uint32_t word{0u};
};

struct JitBlockIR {
    std::uint32_t start_pc{0u};
    std::uint32_t end_pc{0u};
    std::uint32_t first_word{0u};
    std::uint32_t last_word{0u};
    std::uint64_t overlay_tag{0u};
    std::vector<JitOp> body;
    bool has_branch{false};
    bool branch_is_likely{false};
    bool branch_is_link{false};
    bool is_self_loop{false};
    bool target_is_registered{false};
    bool fallthrough_is_registered{false};
    std::uint32_t branch_target{0u};
    JitOp branch{};
    JitOp delay_slot{};
};

// Returns true if `kind` can be lowered directly by the portable JIT backends (WASM & ARM64).
[[nodiscard]] bool can_jit_body_op(psprecomp::OpcodeKind kind) noexcept;

// Returns true if `kind` is a branch/jump terminator supported by the portable JIT backends.
[[nodiscard]] bool can_jit_branch_op(psprecomp::OpcodeKind kind) noexcept;

// Fast 128-bit fingerprint of the PSP overlay window (0x09F19200) for O(1) cache invalidation.
[[nodiscard]] std::uint64_t compute_overlay_tag(const std::uint8_t *ram) noexcept;

// Extracts a JIT-compilable MIPS Allegrex basic block starting at `start_pc`.
// Returns false if fewer than kMinJitBlockOps supported instructions are available.
[[nodiscard]] bool analyze_jit_block(psprecomp::Runtime &rt, const psprecomp::GuestMemory &mem,
                                     const std::uint8_t *ram, std::uint32_t start_pc,
                                     std::uint64_t overlay_tag, JitBlockIR &out);

} // namespace pspjit
