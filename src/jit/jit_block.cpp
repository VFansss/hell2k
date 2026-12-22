// SPDX-License-Identifier: MIT

#include "jit_block.hpp"

#include <cstring>

namespace pspvjit {

namespace {
using K = psprecomp::OpcodeKind;

bool is_likely_branch(K kind) noexcept {
    return kind == K::Beql || kind == K::Bnel || kind == K::Blezl || kind == K::Bgtzl || kind == K::Bltzl ||
           kind == K::Bgezl || kind == K::Bltzall || kind == K::Bgezall || kind == K::Bc1fl || kind == K::Bc1tl;
}

bool is_link_branch(K kind) noexcept {
    return kind == K::Bltzal || kind == K::Bgezal || kind == K::Bltzall || kind == K::Bgezall;
}

bool is_mem_op(K kind) noexcept {
    switch (kind) {
    case K::Lw: case K::Sw: case K::Lb: case K::Lbu:
    case K::Lh: case K::Lhu: case K::Sb: case K::Sh:
    case K::Lwc1: case K::Swc1:
        return true;
    default:
        return false;
    }
}

JitOp make_op(std::uint32_t pc, const psprecomp::DecodedInstruction &d) noexcept {
    JitOp op{};
    op.pc = pc;
    op.kind = d.kind;
    op.rs = static_cast<std::uint8_t>(d.rs);
    op.rt = static_cast<std::uint8_t>(d.rt);
    op.rd = static_cast<std::uint8_t>(d.rd);
    op.sa = static_cast<std::uint8_t>(d.sa);
    op.imm = static_cast<std::int32_t>(d.immediate);
    op.word = d.word;
    return op;
}

std::uint32_t read_code_word(const std::uint8_t *ram, const psprecomp::GuestMemory &mem, std::uint32_t addr) {
    const std::uint32_t off = addr - kMainRamBase;
    if (ram != nullptr && off <= kMainRamSize - 4u && (off & 3u) == 0u) {
        std::uint32_t v = 0u;
        std::memcpy(&v, ram + off, 4u);
        return v;
    }
    return mem.load32(addr);
}
} // namespace

bool can_jit_body_op(K kind) noexcept {
    switch (kind) {
    case K::Nop:
    case K::Addiu: case K::Addu: case K::Subu: case K::Lui:
    case K::Ori: case K::Andi: case K::Xori:
    case K::Or: case K::And: case K::Xor: case K::Nor:
    case K::Sll: case K::Srl: case K::Sra:
    case K::Sllv: case K::Srlv: case K::Srav:
    case K::Slt: case K::Sltu: case K::Slti: case K::Sltiu:
    case K::Movz: case K::Movn:
    case K::Seb: case K::Seh: case K::Ext: case K::Ins:
    case K::Max: case K::Min:
    case K::Mult: case K::Multu: case K::Mflo: case K::Mfhi:
    case K::Lw: case K::Sw: case K::Lb: case K::Lbu:
    case K::Lh: case K::Lhu: case K::Sb: case K::Sh:
    case K::Lwc1: case K::Swc1: case K::Mfc1: case K::Mtc1:
    case K::AddS: case K::SubS: case K::MulS: case K::DivS:
    case K::MovS: case K::AbsS: case K::NegS: case K::CvtSW:
    case K::FpuCompare:
        return true;
    default:
        return false;
    }
}

bool can_jit_branch_op(K kind) noexcept {
    switch (kind) {
    case K::J: case K::Jal: case K::Jr: case K::Jalr:
    case K::Beq: case K::Bne: case K::Blez: case K::Bgtz:
    case K::Bltz: case K::Bgez: case K::Bltzal: case K::Bgezal:
    case K::Beql: case K::Bnel: case K::Blezl: case K::Bgtzl:
    case K::Bltzl: case K::Bgezl: case K::Bltzall: case K::Bgezall:
    case K::Bc1f: case K::Bc1t: case K::Bc1fl: case K::Bc1tl:
        return true;
    default:
        return false;
    }
}

std::uint64_t compute_overlay_tag(const std::uint8_t *ram) noexcept {
    if (ram == nullptr) return 0u;
    constexpr std::uint32_t kOvOff = 0x09F19200u - kMainRamBase;
    std::uint64_t a = 0u, b = 0u;
    std::memcpy(&a, ram + kOvOff, 8u);
    std::memcpy(&b, ram + kOvOff + 64u, 8u);
    return a ^ (b * 0x9E3779B97F4A7C15ull);
}

bool analyze_jit_block(psprecomp::Runtime &rt, const psprecomp::GuestMemory &mem,
                       const std::uint8_t *ram, std::uint32_t start_pc,
                       std::uint64_t overlay_tag, JitBlockIR &out) {
    out = JitBlockIR{};
    out.start_pc = start_pc;
    out.overlay_tag = overlay_tag;
    out.body.reserve(16u);

    if ((start_pc & 3u) != 0u || !mem.contains(start_pc, 8u)) return false;

    std::uint32_t pc = start_pc;
    out.first_word = read_code_word(ram, mem, start_pc);

    while (out.body.size() < kMaxJitBlockOps) {
        if (pc != start_pc && rt.has_function(pc)) break;
        if (!mem.contains(pc, 8u)) break;
        const std::uint32_t w = read_code_word(ram, mem, pc);
        const auto d = psprecomp::decode_allegrex(w);

        if (d.has_delay_slot()) {
            if (!can_jit_branch_op(d.kind)) break;
            const std::uint32_t sw = read_code_word(ram, mem, pc + 4u);
            const auto slot = psprecomp::decode_allegrex(sw);
            if (slot.is_control_flow() || !can_jit_body_op(slot.kind)) break;
            // Avoid slow-memory bailout inside link-branch/jalr delay slots (where link_reg may alias rs).
            if (is_mem_op(slot.kind) && (d.kind == K::Jalr || is_link_branch(d.kind))) break;

            // Superblock inlining: follow direct unconditional `J` jumps into the same JIT block
            // (avoiding tiny 2-4 op blocks and cutting C++ dispatch round-trips dramatically).
            if (d.kind == K::J && !is_mem_op(slot.kind) && out.body.size() + 4u < kMaxJitBlockOps) {
                const std::uint32_t j_target = ((pc + 4u) & 0xF0000000u) | (d.target << 2u);
                if (j_target != start_pc && j_target != pc && !rt.has_function(j_target) && mem.contains(j_target, 8u)) {
                    if (slot.kind != K::Nop) {
                        out.body.push_back(make_op(pc + 4u, slot));
                    }
                    out.last_word = sw;
                    pc = j_target;
                    continue;
                }
            }

            out.has_branch = true;
            out.branch = make_op(pc, d);
            out.delay_slot = make_op(pc + 4u, slot);
            out.branch_is_likely = is_likely_branch(d.kind);
            out.branch_is_link = is_link_branch(d.kind);
            if (d.kind == K::J || d.kind == K::Jal) {
                out.branch_target = ((pc + 4u) & 0xF0000000u) | (d.target << 2u);
                out.target_is_registered = rt.has_function(out.branch_target);
            } else if (d.kind != K::Jr && d.kind != K::Jalr) {
                out.branch_target = pc + 4u + static_cast<std::uint32_t>(static_cast<std::int32_t>(d.immediate) * 4);
                out.target_is_registered = rt.has_function(out.branch_target);
                out.fallthrough_is_registered = rt.has_function(pc + 8u);
                out.is_self_loop = (out.branch_target == start_pc && !out.target_is_registered && !out.branch_is_link);
            }
            out.last_word = sw;
            out.end_pc = pc + 8u;
            return (out.body.size() + 1u) >= kMinJitBlockOps;
        }

        if (!can_jit_body_op(d.kind)) break;
        out.body.push_back(make_op(pc, d));
        out.last_word = w;
        pc += 4u;
    }

    out.end_pc = pc;
    out.fallthrough_is_registered = rt.has_function(pc);
    return out.body.size() >= kMinJitBlockOps;
}

} // namespace pspvjit
