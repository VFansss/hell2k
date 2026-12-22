// SPDX-License-Identifier: MIT

#include "jit_arm64.hpp"
#include "psprecomp/allegrex_context.hpp"

#include <cstddef>
#include <cstring>

#if defined(__aarch64__) || defined(_M_ARM64)
#if defined(__APPLE__)
#include <pthread.h>
#include <sys/mman.h>
#elif !defined(_WIN32)
#include <sys/mman.h>
#include <unistd.h>
#endif
#endif

namespace pspvjit {

namespace {

using K = psprecomp::OpcodeKind;
using Ctx = psprecomp::AllegrexContext;

constexpr std::uint32_t kOffGpr   = static_cast<std::uint32_t>(offsetof(Ctx, gpr));
constexpr std::uint32_t kOffHi    = static_cast<std::uint32_t>(offsetof(Ctx, hi));
constexpr std::uint32_t kOffLo    = static_cast<std::uint32_t>(offsetof(Ctx, lo));
constexpr std::uint32_t kOffPc    = static_cast<std::uint32_t>(offsetof(Ctx, pc));
constexpr std::uint32_t kOffFpr   = static_cast<std::uint32_t>(offsetof(Ctx, fpr));
constexpr std::uint32_t kOffFcr31 = static_cast<std::uint32_t>(offsetof(Ctx, fcr31));

// Register allocation (pure leaf function, zero stack frame!):
//   X0 = ctx_ptr (preserved until return)
//   X1 = ram_ptr (preserved)
//   W2..W6 (X2..X6) = scratch
//   W7 = branch condition / indirect target
//   W9 = self-loop trip counter
constexpr std::uint32_t R_CTX  = 0u;
constexpr std::uint32_t R_RAM  = 1u;
constexpr std::uint32_t R_T0   = 2u;
constexpr std::uint32_t R_T1   = 3u;
constexpr std::uint32_t R_T2   = 4u;
constexpr std::uint32_t R_COND = 7u;
constexpr std::uint32_t R_TRIP = 9u;
constexpr std::uint32_t R_ZR   = 31u;

// AArch64 condition codes
constexpr std::uint32_t CC_EQ = 0x0u;
constexpr std::uint32_t CC_NE = 0x1u;
constexpr std::uint32_t CC_CC = 0x3u; // < unsigned
constexpr std::uint32_t CC_VS = 0x6u; // unordered (FPU)
constexpr std::uint32_t CC_HI = 0x8u; // > unsigned
constexpr std::uint32_t CC_GE = 0xAu; // >= signed
constexpr std::uint32_t CC_LT = 0xBu; // < signed
constexpr std::uint32_t CC_GT = 0xCu; // > signed
constexpr std::uint32_t CC_LE = 0xDu; // <= signed

struct A64Buf {
    std::vector<std::uint32_t> code;

    std::size_t pos() const noexcept { return code.size(); }
    void emit(std::uint32_t w) { code.push_back(w); }

    void ret() { emit(0xD65F03C0u); }
    void mov_imm32(std::uint32_t rd, std::uint32_t imm) {
        emit(0x52800000u | ((imm & 0xFFFFu) << 5u) | rd); // MOVZ Wd, #lo16
        if ((imm >> 16u) != 0u) {
            emit(0x72A00000u | (((imm >> 16u) & 0xFFFFu) << 5u) | rd); // MOVK Wd, #hi16, LSL #16
        }
    }
    void ldr_w_off(std::uint32_t rt, std::uint32_t rn, std::uint32_t byte_off) {
        emit(0xB9400000u | (((byte_off >> 2u) & 0xFFFu) << 10u) | (rn << 5u) | rt);
    }
    void str_w_off(std::uint32_t rt, std::uint32_t rn, std::uint32_t byte_off) {
        emit(0xB9000000u | (((byte_off >> 2u) & 0xFFFu) << 10u) | (rn << 5u) | rt);
    }
    void ldr_s_off(std::uint32_t st, std::uint32_t rn, std::uint32_t byte_off) {
        emit(0xBD400000u | (((byte_off >> 2u) & 0xFFFu) << 10u) | (rn << 5u) | st);
    }
    void str_s_off(std::uint32_t st, std::uint32_t rn, std::uint32_t byte_off) {
        emit(0xBD000000u | (((byte_off >> 2u) & 0xFFFu) << 10u) | (rn << 5u) | st);
    }
    void ldr_w_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)  { emit(0xB8606800u | (rm << 16u) | (rn << 5u) | rt); }
    void str_w_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)  { emit(0xB8206800u | (rm << 16u) | (rn << 5u) | rt); }
    void ldrb_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)   { emit(0x38606800u | (rm << 16u) | (rn << 5u) | rt); }
    void ldrsb_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)  { emit(0x38E06800u | (rm << 16u) | (rn << 5u) | rt); }
    void strb_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)   { emit(0x38206800u | (rm << 16u) | (rn << 5u) | rt); }
    void ldrh_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)   { emit(0x78606800u | (rm << 16u) | (rn << 5u) | rt); }
    void ldrsh_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)  { emit(0x78E06800u | (rm << 16u) | (rn << 5u) | rt); }
    void strh_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm)   { emit(0x78206800u | (rm << 16u) | (rn << 5u) | rt); }

    void add_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) { emit(0x0B000000u | (rm << 16u) | (rn << 5u) | rd); }
    void sub_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) { emit(0x4B000000u | (rm << 16u) | (rn << 5u) | rd); }
    void cmp_w(std::uint32_t rn, std::uint32_t rm)                   { emit(0x6B00001Fu | (rm << 16u) | (rn << 5u)); }
    void and_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) { emit(0x0A000000u | (rm << 16u) | (rn << 5u) | rd); }
    void orr_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) { emit(0x2A000000u | (rm << 16u) | (rn << 5u) | rd); }
    void eor_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) { emit(0x4A000000u | (rm << 16u) | (rn << 5u) | rd); }
    void mvn_w(std::uint32_t rd, std::uint32_t rm)                   { emit(0x2A2003E0u | (rm << 16u) | rd); }
    void lslv_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm){ emit(0x1AC02000u | (rm << 16u) | (rn << 5u) | rd); }
    void lsrv_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm){ emit(0x1AC02400u | (rm << 16u) | (rn << 5u) | rd); }
    void asrv_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm){ emit(0x1AC02800u | (rm << 16u) | (rn << 5u) | rd); }
    void sxtb_w(std::uint32_t rd, std::uint32_t rn)                  { emit(0x13001C00u | (rn << 5u) | rd); }
    void sxth_w(std::uint32_t rd, std::uint32_t rn)                  { emit(0x13003C00u | (rn << 5u) | rd); }
    void smull_x(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm){ emit(0x9B207C00u | (rm << 16u) | (rn << 5u) | rd); }
    void umull_x(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm){ emit(0x9BA07C00u | (rm << 16u) | (rn << 5u) | rd); }
    void lsr_x_imm(std::uint32_t rd, std::uint32_t rn, std::uint32_t sh) {
        emit(0xD340FC00u | ((sh & 63u) << 16u) | (rn << 5u) | rd); // UBFM Xd, Xn, #sh, #63
    }
    void cset_w(std::uint32_t rd, std::uint32_t cc) { emit(0x1A9F07E0u | (((cc ^ 1u) & 0xFu) << 12u) | rd); }
    void csel_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm, std::uint32_t cc) {
        emit(0x1A800000u | (rm << 16u) | ((cc & 0xFu) << 12u) | (rn << 5u) | rd);
    }
    void b_cond(std::uint32_t cc, std::int32_t delta_words) {
        emit(0x54000000u | ((static_cast<std::uint32_t>(delta_words) & 0x7FFFFu) << 5u) | (cc & 0xFu));
    }
    void cbz_w(std::uint32_t rt, std::int32_t delta_words) {
        emit(0x34000000u | ((static_cast<std::uint32_t>(delta_words) & 0x7FFFFu) << 5u) | rt);
    }
    void cbnz_w(std::uint32_t rt, std::int32_t delta_words) {
        emit(0x35000000u | ((static_cast<std::uint32_t>(delta_words) & 0x7FFFFu) << 5u) | rt);
    }
    void patch_b19(std::size_t at, std::size_t target) {
        const std::int32_t delta = static_cast<std::int32_t>(target) - static_cast<std::int32_t>(at);
        code[at] = (code[at] & ~0x00FFFFE0u) | ((static_cast<std::uint32_t>(delta) & 0x7FFFFu) << 5u);
    }

    // Scalar FPU
    void fadd_s(std::uint32_t d, std::uint32_t n, std::uint32_t m) { emit(0x1E202800u | (m << 16u) | (n << 5u) | d); }
    void fsub_s(std::uint32_t d, std::uint32_t n, std::uint32_t m) { emit(0x1E203800u | (m << 16u) | (n << 5u) | d); }
    void fmul_s(std::uint32_t d, std::uint32_t n, std::uint32_t m) { emit(0x1E200800u | (m << 16u) | (n << 5u) | d); }
    void fdiv_s(std::uint32_t d, std::uint32_t n, std::uint32_t m) { emit(0x1E201800u | (m << 16u) | (n << 5u) | d); }
    void scvtf_sw(std::uint32_t d, std::uint32_t n)                { emit(0x1E220000u | (n << 5u) | d); }
    void fcmp_s(std::uint32_t n, std::uint32_t m)                  { emit(0x1E202000u | (m << 16u) | (n << 5u)); }

    void load_gpr(std::uint32_t dst, std::uint8_t r) {
        if (r == 0u) mov_imm32(dst, 0u);
        else ldr_w_off(dst, R_CTX, kOffGpr + static_cast<std::uint32_t>(r) * 4u);
    }
    void store_gpr(std::uint8_t r, std::uint32_t src) {
        if (r != 0u) str_w_off(src, R_CTX, kOffGpr + static_cast<std::uint32_t>(r) * 4u);
    }

    // Computes (gpr[rs] + imm - kMainRamBase) into W2 (zero-extended into X2!).
    // If out of Main RAM bounds or misaligned, stores op_pc into ctx->pc, sets W0 = 0, and RETs!
    void emit_ram_check(std::uint8_t rs, std::int32_t imm, std::uint32_t size, std::uint32_t align_mask,
                        std::uint32_t op_pc) {
        load_gpr(R_T0, rs);
        if (imm != 0) {
            mov_imm32(R_T1, static_cast<std::uint32_t>(imm));
            add_w(R_T0, R_T0, R_T1);
        }
        mov_imm32(R_T1, kMainRamBase);
        sub_w(R_T0, R_T0, R_T1); // W2 = ram_off (writing W2 zero-extends X2!)

        mov_imm32(R_T1, kMainRamSize - size);
        cmp_w(R_T0, R_T1);
        const std::size_t br_oob = pos();
        b_cond(CC_HI, 0);

        std::size_t br_align = 0u;
        if (align_mask != 0u) {
            mov_imm32(R_T1, align_mask);
            and_w(R_T1, R_T0, R_T1);
            br_align = pos();
            cbnz_w(R_T1, 0);
        }

        const std::size_t br_ok = pos();
        emit(0x14000000u); // B ok (patched below)

        // Bailout slow path: ctx->pc = op_pc; return 0;
        const std::size_t bail = pos();
        patch_b19(br_oob, bail);
        if (align_mask != 0u) patch_b19(br_align, bail);
        mov_imm32(R_T1, op_pc);
        str_w_off(R_T1, R_CTX, kOffPc);
        mov_imm32(0u, 0u);
        ret();

        const std::size_t ok = pos();
        const std::int32_t delta = static_cast<std::int32_t>(ok) - static_cast<std::int32_t>(br_ok);
        code[br_ok] = 0x14000000u | (static_cast<std::uint32_t>(delta) & 0x3FFFFFFu);
    }
};

void emit_a64_op(A64Buf &a, const JitOp &op, std::uint32_t bail_pc) {
    switch (op.kind) {
    case K::Nop: break;
    case K::Addiu:
        if (op.rt == 0u) break;
        a.load_gpr(R_T0, op.rs);
        a.mov_imm32(R_T1, static_cast<std::uint32_t>(op.imm));
        a.add_w(R_T0, R_T0, R_T1);
        a.store_gpr(op.rt, R_T0);
        break;
    case K::Addu:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.add_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Subu:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.sub_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Lui:
        if (op.rt == 0u) break;
        a.mov_imm32(R_T0, static_cast<std::uint32_t>(op.imm) << 16u);
        a.store_gpr(op.rt, R_T0);
        break;
    case K::Ori:
        if (op.rt == 0u) break;
        a.load_gpr(R_T0, op.rs); a.mov_imm32(R_T1, static_cast<std::uint32_t>(op.imm) & 0xFFFFu);
        a.orr_w(R_T0, R_T0, R_T1); a.store_gpr(op.rt, R_T0);
        break;
    case K::Andi:
        if (op.rt == 0u) break;
        a.load_gpr(R_T0, op.rs); a.mov_imm32(R_T1, static_cast<std::uint32_t>(op.imm) & 0xFFFFu);
        a.and_w(R_T0, R_T0, R_T1); a.store_gpr(op.rt, R_T0);
        break;
    case K::Xori:
        if (op.rt == 0u) break;
        a.load_gpr(R_T0, op.rs); a.mov_imm32(R_T1, static_cast<std::uint32_t>(op.imm) & 0xFFFFu);
        a.eor_w(R_T0, R_T0, R_T1); a.store_gpr(op.rt, R_T0);
        break;
    case K::Or:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.orr_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::And:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.and_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Xor:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.eor_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Nor:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.orr_w(R_T0, R_T0, R_T1); a.mvn_w(R_T0, R_T0);
        a.store_gpr(op.rd, R_T0);
        break;
    case K::Sll:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.mov_imm32(R_T1, op.sa); a.lslv_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Srl:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.mov_imm32(R_T1, op.sa); a.lsrv_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Sra:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.mov_imm32(R_T1, op.sa); a.asrv_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Sllv:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.load_gpr(R_T1, op.rs); a.lslv_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Srlv:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.load_gpr(R_T1, op.rs); a.lsrv_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Srav:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.load_gpr(R_T1, op.rs); a.asrv_w(R_T0, R_T0, R_T1); a.store_gpr(op.rd, R_T0);
        break;
    case K::Slt:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.cmp_w(R_T0, R_T1); a.cset_w(R_T0, CC_LT);
        a.store_gpr(op.rd, R_T0);
        break;
    case K::Sltu:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.cmp_w(R_T0, R_T1); a.cset_w(R_T0, CC_CC);
        a.store_gpr(op.rd, R_T0);
        break;
    case K::Slti:
        if (op.rt == 0u) break;
        a.load_gpr(R_T0, op.rs); a.mov_imm32(R_T1, static_cast<std::uint32_t>(op.imm));
        a.cmp_w(R_T0, R_T1); a.cset_w(R_T0, CC_LT); a.store_gpr(op.rt, R_T0);
        break;
    case K::Sltiu:
        if (op.rt == 0u) break;
        a.load_gpr(R_T0, op.rs); a.mov_imm32(R_T1, static_cast<std::uint32_t>(op.imm));
        a.cmp_w(R_T0, R_T1); a.cset_w(R_T0, CC_CC); a.store_gpr(op.rt, R_T0);
        break;
    case K::Movz:
        if (op.rd == 0u) break;
        a.load_gpr(R_T1, op.rt);
        {
            const std::size_t skip = a.pos();
            a.cbnz_w(R_T1, 0);
            a.load_gpr(R_T0, op.rs);
            a.store_gpr(op.rd, R_T0);
            a.patch_b19(skip, a.pos());
        }
        break;
    case K::Movn:
        if (op.rd == 0u) break;
        a.load_gpr(R_T1, op.rt);
        {
            const std::size_t skip = a.pos();
            a.cbz_w(R_T1, 0);
            a.load_gpr(R_T0, op.rs);
            a.store_gpr(op.rd, R_T0);
            a.patch_b19(skip, a.pos());
        }
        break;
    case K::Seb:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.sxtb_w(R_T0, R_T0); a.store_gpr(op.rd, R_T0);
        break;
    case K::Seh:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rt); a.sxth_w(R_T0, R_T0); a.store_gpr(op.rd, R_T0);
        break;
    case K::Ext: {
        if (op.rt == 0u) break;
        const std::uint32_t size = static_cast<std::uint32_t>(op.rd) + 1u;
        const std::uint32_t mask = size >= 32u ? 0xFFFFFFFFu : ((1u << size) - 1u);
        a.load_gpr(R_T0, op.rs);
        if (op.sa != 0u) { a.mov_imm32(R_T1, op.sa); a.lsrv_w(R_T0, R_T0, R_T1); }
        a.mov_imm32(R_T1, mask); a.and_w(R_T0, R_T0, R_T1); a.store_gpr(op.rt, R_T0);
        break;
    }
    case K::Ins: {
        if (op.rt == 0u) break;
        const std::uint32_t pos = op.sa;
        const std::uint32_t size = op.rd >= pos ? (static_cast<std::uint32_t>(op.rd) - pos + 1u) : 1u;
        const std::uint32_t mask = size >= 32u ? 0xFFFFFFFFu : ((1u << size) - 1u);
        a.load_gpr(R_T0, op.rt); a.mov_imm32(R_T1, ~(mask << pos)); a.and_w(R_T0, R_T0, R_T1);
        a.load_gpr(R_T2, op.rs); a.mov_imm32(R_T1, mask); a.and_w(R_T2, R_T2, R_T1);
        if (pos != 0u) { a.mov_imm32(R_T1, pos); a.lslv_w(R_T2, R_T2, R_T1); }
        a.orr_w(R_T0, R_T0, R_T2); a.store_gpr(op.rt, R_T0);
        break;
    }
    case K::Max:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.cmp_w(R_T0, R_T1);
        a.csel_w(R_T0, R_T0, R_T1, CC_GT); a.store_gpr(op.rd, R_T0);
        break;
    case K::Min:
        if (op.rd == 0u) break;
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.cmp_w(R_T0, R_T1);
        a.csel_w(R_T0, R_T0, R_T1, CC_LT); a.store_gpr(op.rd, R_T0);
        break;
    case K::Mult:
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.smull_x(R_T2, R_T0, R_T1);
        a.str_w_off(R_T2, R_CTX, kOffLo);
        a.lsr_x_imm(R_T2, R_T2, 32u);
        a.str_w_off(R_T2, R_CTX, kOffHi);
        break;
    case K::Multu:
        a.load_gpr(R_T0, op.rs); a.load_gpr(R_T1, op.rt); a.umull_x(R_T2, R_T0, R_T1);
        a.str_w_off(R_T2, R_CTX, kOffLo);
        a.lsr_x_imm(R_T2, R_T2, 32u);
        a.str_w_off(R_T2, R_CTX, kOffHi);
        break;
    case K::Mflo:
        if (op.rd == 0u) break;
        a.ldr_w_off(R_T0, R_CTX, kOffLo); a.store_gpr(op.rd, R_T0);
        break;
    case K::Mfhi:
        if (op.rd == 0u) break;
        a.ldr_w_off(R_T0, R_CTX, kOffHi); a.store_gpr(op.rd, R_T0);
        break;

    // Memory ops
    case K::Lw:
        a.emit_ram_check(op.rs, op.imm, 4u, 3u, bail_pc);
        if (op.rt != 0u) { a.ldr_w_reg(R_T1, R_RAM, R_T0); a.store_gpr(op.rt, R_T1); }
        break;
    case K::Sw:
        a.emit_ram_check(op.rs, op.imm, 4u, 3u, bail_pc);
        a.load_gpr(R_T1, op.rt); a.str_w_reg(R_T1, R_RAM, R_T0);
        break;
    case K::Lbu:
        a.emit_ram_check(op.rs, op.imm, 1u, 0u, bail_pc);
        if (op.rt != 0u) { a.ldrb_reg(R_T1, R_RAM, R_T0); a.store_gpr(op.rt, R_T1); }
        break;
    case K::Lb:
        a.emit_ram_check(op.rs, op.imm, 1u, 0u, bail_pc);
        if (op.rt != 0u) { a.ldrsb_reg(R_T1, R_RAM, R_T0); a.store_gpr(op.rt, R_T1); }
        break;
    case K::Lhu:
        a.emit_ram_check(op.rs, op.imm, 2u, 1u, bail_pc);
        if (op.rt != 0u) { a.ldrh_reg(R_T1, R_RAM, R_T0); a.store_gpr(op.rt, R_T1); }
        break;
    case K::Lh:
        a.emit_ram_check(op.rs, op.imm, 2u, 1u, bail_pc);
        if (op.rt != 0u) { a.ldrsh_reg(R_T1, R_RAM, R_T0); a.store_gpr(op.rt, R_T1); }
        break;
    case K::Sb:
        a.emit_ram_check(op.rs, op.imm, 1u, 0u, bail_pc);
        a.load_gpr(R_T1, op.rt); a.strb_reg(R_T1, R_RAM, R_T0);
        break;
    case K::Sh:
        a.emit_ram_check(op.rs, op.imm, 2u, 1u, bail_pc);
        a.load_gpr(R_T1, op.rt); a.strh_reg(R_T1, R_RAM, R_T0);
        break;

    // Scalar FPU
    case K::Lwc1:
        a.emit_ram_check(op.rs, op.imm, 4u, 3u, bail_pc);
        a.ldr_w_reg(R_T1, R_RAM, R_T0);
        a.str_w_off(R_T1, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        break;
    case K::Swc1:
        a.emit_ram_check(op.rs, op.imm, 4u, 3u, bail_pc);
        a.ldr_w_off(R_T1, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        a.str_w_reg(R_T1, R_RAM, R_T0);
        break;
    case K::Mfc1:
        if (op.rt == 0u) break;
        a.ldr_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.store_gpr(op.rt, R_T0);
        break;
    case K::Mtc1:
        a.load_gpr(R_T0, op.rt);
        a.str_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        break;
    case K::AddS:
        a.ldr_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.ldr_s_off(1u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        a.fadd_s(0u, 0u, 1u);
        a.str_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::SubS:
        a.ldr_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.ldr_s_off(1u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        a.fsub_s(0u, 0u, 1u);
        a.str_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::MulS:
        a.ldr_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.ldr_s_off(1u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        a.fmul_s(0u, 0u, 1u);
        a.str_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::DivS:
        a.ldr_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.ldr_s_off(1u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        a.fdiv_s(0u, 0u, 1u);
        a.str_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::MovS:
        a.ldr_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.str_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::AbsS:
        a.ldr_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.mov_imm32(R_T1, 0x7FFFFFFFu); a.and_w(R_T0, R_T0, R_T1);
        a.str_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::NegS:
        a.ldr_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.mov_imm32(R_T1, 0x80000000u); a.eor_w(R_T0, R_T0, R_T1);
        a.str_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::CvtSW:
        a.ldr_w_off(R_T0, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.scvtf_sw(0u, R_T0);
        a.str_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::FpuCompare: {
        const std::uint32_t cc = op.word & 0xFu;
        a.ldr_s_off(0u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        a.ldr_s_off(1u, R_CTX, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        a.fcmp_s(0u, 1u);
        a.mov_imm32(R_T0, 0u);
        if ((cc & 1u) != 0u) { a.cset_w(R_T1, CC_VS); a.orr_w(R_T0, R_T0, R_T1); }
        if ((cc & 2u) != 0u) { a.cset_w(R_T1, CC_EQ); a.orr_w(R_T0, R_T0, R_T1); }
        if ((cc & 4u) != 0u) { a.cset_w(R_T1, CC_LT); a.orr_w(R_T0, R_T0, R_T1); }
        a.ldr_w_off(R_T2, R_CTX, kOffFcr31);
        a.mov_imm32(R_T1, ~(1u << 23u)); a.and_w(R_T2, R_T2, R_T1);
        a.mov_imm32(R_T1, 23u); a.lslv_w(R_T0, R_T0, R_T1);
        a.orr_w(R_T2, R_T2, R_T0);
        a.str_w_off(R_T2, R_CTX, kOffFcr31);
        break;
    }
    default: break;
    }
}

void emit_a64_branch_cond(A64Buf &a, const JitOp &br) {
    switch (br.kind) {
    case K::Beq: case K::Beql:
        a.load_gpr(R_T0, br.rs); a.load_gpr(R_T1, br.rt); a.cmp_w(R_T0, R_T1); a.cset_w(R_COND, CC_EQ); break;
    case K::Bne: case K::Bnel:
        a.load_gpr(R_T0, br.rs); a.load_gpr(R_T1, br.rt); a.cmp_w(R_T0, R_T1); a.cset_w(R_COND, CC_NE); break;
    case K::Blez: case K::Blezl:
        a.load_gpr(R_T0, br.rs); a.cmp_w(R_T0, R_ZR); a.cset_w(R_COND, CC_LE); break;
    case K::Bgtz: case K::Bgtzl:
        a.load_gpr(R_T0, br.rs); a.cmp_w(R_T0, R_ZR); a.cset_w(R_COND, CC_GT); break;
    case K::Bltz: case K::Bltzl: case K::Bltzal: case K::Bltzall:
        a.load_gpr(R_T0, br.rs); a.cmp_w(R_T0, R_ZR); a.cset_w(R_COND, CC_LT); break;
    case K::Bgez: case K::Bgezl: case K::Bgezal: case K::Bgezall:
        a.load_gpr(R_T0, br.rs); a.cmp_w(R_T0, R_ZR); a.cset_w(R_COND, CC_GE); break;
    case K::Bc1f: case K::Bc1fl:
        a.ldr_w_off(R_T0, R_CTX, kOffFcr31); a.mov_imm32(R_T1, 1u << 23u); a.and_w(R_T0, R_T0, R_T1);
        a.cmp_w(R_T0, R_ZR); a.cset_w(R_COND, CC_EQ); break;
    case K::Bc1t: case K::Bc1tl:
        a.ldr_w_off(R_T0, R_CTX, kOffFcr31); a.mov_imm32(R_T1, 1u << 23u); a.and_w(R_T0, R_T0, R_T1);
        a.cmp_w(R_T0, R_ZR); a.cset_w(R_COND, CC_NE); break;
    default:
        a.mov_imm32(R_COND, 0u); break;
    }
}

} // namespace

std::vector<std::uint32_t> emit_arm64_block(const JitBlockIR &ir) {
    A64Buf a;
    a.code.reserve(ir.body.size() * 6u + 32u);

    std::size_t loop_head = 0u;
    if (ir.is_self_loop) {
        a.mov_imm32(R_TRIP, 256u);
        loop_head = a.pos();
    }

    for (const auto &op : ir.body) {
        emit_a64_op(a, op, op.pc);
    }

    if (!ir.has_branch) {
        a.mov_imm32(0u, ir.end_pc);
        a.ret();
        return a.code;
    }

    const JitOp &br = ir.branch;
    if (br.kind == K::J || br.kind == K::Jal) {
        if (br.kind == K::Jal) {
            a.mov_imm32(R_T0, br.pc + 8u);
            a.store_gpr(31u, R_T0);
        }
        emit_a64_op(a, ir.delay_slot, br.pc);
        a.mov_imm32(0u, ir.branch_target);
        a.ret();
    } else if (br.kind == K::Jr || br.kind == K::Jalr) {
        a.load_gpr(R_COND, br.rs);
        if (br.kind == K::Jalr) {
            a.mov_imm32(R_T0, br.pc + 8u);
            a.store_gpr(br.rd == 0u ? 31u : br.rd, R_T0);
        }
        emit_a64_op(a, ir.delay_slot, br.pc);
        a.orr_w(0u, R_ZR, R_COND); // MOV W0, W7
        a.ret();
    } else {
        if (ir.branch_is_link) {
            a.mov_imm32(R_T0, br.pc + 8u);
            a.store_gpr(31u, R_T0);
        }
        emit_a64_branch_cond(a, br);
        if (ir.branch_is_likely) {
            const std::size_t skip = a.pos();
            a.cbz_w(R_COND, 0);
            emit_a64_op(a, ir.delay_slot, br.pc);
            a.patch_b19(skip, a.pos());
        } else {
            emit_a64_op(a, ir.delay_slot, br.pc);
        }
        if (ir.is_self_loop) {
            const std::size_t not_taken = a.pos();
            a.cbz_w(R_COND, 0);
            a.mov_imm32(R_T0, 1u);
            a.sub_w(R_TRIP, R_TRIP, R_T0);
            a.cbnz_w(R_TRIP, static_cast<std::int32_t>(loop_head) - static_cast<std::int32_t>(a.pos()));
            a.mov_imm32(0u, ir.branch_target);
            a.ret();
            a.patch_b19(not_taken, a.pos());
            a.mov_imm32(0u, br.pc + 8u);
            a.ret();
        } else {
            a.mov_imm32(R_T0, ir.branch_target);
            a.mov_imm32(R_T1, br.pc + 8u);
            a.cmp_w(R_COND, R_ZR);
            a.csel_w(0u, R_T0, R_T1, CC_NE);
            a.ret();
        }
    }
    return a.code;
}

#if defined(__aarch64__) || defined(_M_ARM64)
namespace {

constexpr std::size_t kArenaBytes = 16u * 1024u * 1024u; // 16 MiB executable code cache

struct Arm64Arena {
    std::uint8_t *base{nullptr};
    std::size_t used{0u};
    bool is_rwx{false};
    bool init_attempted{false};

    bool ensure_init() noexcept {
        if (init_attempted) return base != nullptr;
        init_attempted = true;
#if defined(__APPLE__)
        void *p = mmap(nullptr, kArenaBytes, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_JIT, -1, 0);
        if (p != MAP_FAILED) {
            base = static_cast<std::uint8_t *>(p);
            is_rwx = true;
            return true;
        }
#elif !defined(_WIN32)
        // Try RWX first (fast on Android/Linux where permitted); fall back to W^X mprotect.
        void *p = mmap(nullptr, kArenaBytes, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p != MAP_FAILED) {
            base = static_cast<std::uint8_t *>(p);
            is_rwx = true;
            return true;
        }
        p = mmap(nullptr, kArenaBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p != MAP_FAILED) {
            // Test whether mprotect to PROT_READ|PROT_EXEC is permitted (SELinux execmem check).
            if (mprotect(p, 4096u, PROT_READ | PROT_EXEC) == 0) {
                (void)mprotect(p, 4096u, PROT_READ | PROT_WRITE);
                base = static_cast<std::uint8_t *>(p);
                is_rwx = false;
                return true;
            }
            munmap(p, kArenaBytes);
        }
#endif
        return false;
    }

    JitBlockFn commit(const std::vector<std::uint32_t> &words) noexcept {
        if (!ensure_init() || words.empty()) return nullptr;
        const std::size_t bytes = words.size() * 4u;
        const std::size_t aligned_used = (used + 15u) & ~std::size_t(15u);
        if (aligned_used + bytes > kArenaBytes) return nullptr;
        std::uint8_t *dst = base + aligned_used;
#if defined(__APPLE__)
        pthread_jit_write_protect_np(0);
        std::memcpy(dst, words.data(), bytes);
        pthread_jit_write_protect_np(1);
#elif !defined(_WIN32)
        if (!is_rwx) {
            const std::size_t page = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
            const std::uintptr_t p0 = reinterpret_cast<std::uintptr_t>(dst) & ~(page - 1u);
            const std::uintptr_t p1 = (reinterpret_cast<std::uintptr_t>(dst) + bytes + page - 1u) & ~(page - 1u);
            if (mprotect(reinterpret_cast<void *>(p0), p1 - p0, PROT_READ | PROT_WRITE) != 0) return nullptr;
            std::memcpy(dst, words.data(), bytes);
            if (mprotect(reinterpret_cast<void *>(p0), p1 - p0, PROT_READ | PROT_EXEC) != 0) return nullptr;
        } else {
            std::memcpy(dst, words.data(), bytes);
        }
#endif
        __builtin___clear_cache(reinterpret_cast<char *>(dst), reinterpret_cast<char *>(dst + bytes));
        used = aligned_used + bytes;
        return reinterpret_cast<JitBlockFn>(dst);
    }

    void reset() noexcept { used = 0u; }
};

Arm64Arena g_arm64_arena;

} // namespace

bool arm64_jit_available() noexcept { return g_arm64_arena.ensure_init(); }

JitBlockFn arm64_jit_compile(const JitBlockIR &ir) noexcept {
    const auto words = emit_arm64_block(ir);
    return g_arm64_arena.commit(words);
}

void arm64_jit_reset() noexcept { g_arm64_arena.reset(); }
#endif

} // namespace pspvjit
