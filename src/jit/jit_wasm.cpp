// SPDX-License-Identifier: MIT

#include "jit_wasm.hpp"
#include "psprecomp/allegrex_context.hpp"

#include <cstddef>
#include <cstring>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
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

// Local indices in emitted `run(ctx: i32, ram: i32) -> i32`:
constexpr std::uint32_t L_CTX   = 0u;
constexpr std::uint32_t L_RAM   = 1u;
constexpr std::uint32_t L_ADDR  = 2u; // i32
constexpr std::uint32_t L_TMP   = 3u; // i32
constexpr std::uint32_t L_TMP2  = 4u; // i32
constexpr std::uint32_t L_TRIP  = 5u; // i32
constexpr std::uint32_t L_BR    = 6u; // i32 (dedicated branch cond / indirect target)
constexpr std::uint32_t L_TMP64 = 7u; // i64
constexpr std::uint32_t L_FTMP  = 8u; // f32
constexpr std::uint32_t L_FTMP2 = 9u; // f32

struct WasmBuf {
    std::vector<std::uint8_t> b;

    void u8(std::uint8_t v) { b.push_back(v); }
    void bytes(const void *p, std::size_t n) {
        const auto *s = static_cast<const std::uint8_t *>(p);
        b.insert(b.end(), s, s + n);
    }
    void str(const char *s) {
        const std::size_t n = std::strlen(s);
        uleb(static_cast<std::uint32_t>(n));
        bytes(s, n);
    }
    void uleb(std::uint32_t v) {
        do {
            std::uint8_t byte = static_cast<std::uint8_t>(v & 0x7Fu);
            v >>= 7u;
            if (v != 0u) byte |= 0x80u;
            u8(byte);
        } while (v != 0u);
    }
    void sleb(std::int32_t v) {
        bool more = true;
        while (more) {
            std::uint8_t byte = static_cast<std::uint8_t>(v & 0x7F);
            v >>= 7;
            if ((v == 0 && (byte & 0x40u) == 0u) || (v == -1 && (byte & 0x40u) != 0u)) {
                more = false;
            } else {
                byte |= 0x80u;
            }
            u8(byte);
        }
    }
    void section(std::uint8_t id, const WasmBuf &payload) {
        u8(id);
        uleb(static_cast<std::uint32_t>(payload.b.size()));
        bytes(payload.b.data(), payload.b.size());
    }

    // Common WASM opcodes
    void local_get(std::uint32_t idx) { u8(0x20); uleb(idx); }
    void local_set(std::uint32_t idx) { u8(0x21); uleb(idx); }
    void local_tee(std::uint32_t idx) { u8(0x22); uleb(idx); }
    void i32_const(std::int32_t v)    { u8(0x41); sleb(v); }
    void i32_const_u(std::uint32_t v) { u8(0x41); sleb(static_cast<std::int32_t>(v)); }
    void i32_load(std::uint32_t align_log2, std::uint32_t off)   { u8(0x28); uleb(align_log2); uleb(off); }
    void f32_load(std::uint32_t align_log2, std::uint32_t off)   { u8(0x2A); uleb(align_log2); uleb(off); }
    void i32_load8_s(std::uint32_t off)  { u8(0x2C); uleb(0); uleb(off); }
    void i32_load8_u(std::uint32_t off)  { u8(0x2D); uleb(0); uleb(off); }
    void i32_load16_s(std::uint32_t off) { u8(0x2E); uleb(1); uleb(off); }
    void i32_load16_u(std::uint32_t off) { u8(0x2F); uleb(1); uleb(off); }
    void i32_store(std::uint32_t align_log2, std::uint32_t off)  { u8(0x36); uleb(align_log2); uleb(off); }
    void f32_store(std::uint32_t align_log2, std::uint32_t off)  { u8(0x38); uleb(align_log2); uleb(off); }
    void i32_store8(std::uint32_t off)   { u8(0x3A); uleb(0); uleb(off); }
    void i32_store16(std::uint32_t off)  { u8(0x3B); uleb(1); uleb(off); }
    void op(std::uint8_t opcode)         { u8(opcode); }

    void load_gpr(std::uint8_t r) {
        if (r == 0u) {
            i32_const(0);
        } else {
            local_get(L_CTX);
            i32_load(2u, kOffGpr + static_cast<std::uint32_t>(r) * 4u);
        }
    }
    void begin_store_gpr(std::uint8_t r) {
        if (r != 0u) local_get(L_CTX);
    }
    void end_store_gpr(std::uint8_t r) {
        if (r != 0u) i32_store(2u, kOffGpr + static_cast<std::uint32_t>(r) * 4u);
        else op(0x1A); // drop
    }
    void load_fpr(std::uint8_t f) {
        local_get(L_CTX);
        f32_load(2u, kOffFpr + static_cast<std::uint32_t>(f) * 4u);
    }
    void load_fpr_i32(std::uint8_t f) {
        local_get(L_CTX);
        i32_load(2u, kOffFpr + static_cast<std::uint32_t>(f) * 4u);
    }

    // Emits Main-RAM bounds + alignment check; on failure stores op_pc to ctx->pc and returns 0.
    // Leaves (ram + ram_offset) on stack in L_ADDR.
    void emit_ram_addr_check(std::uint8_t rs, std::int32_t imm, std::uint32_t size, std::uint32_t align_mask,
                             std::uint32_t op_pc) {
        // addr = (gpr[rs] + imm) - kMainRamBase
        load_gpr(rs);
        if (imm != 0) {
            i32_const(imm);
            op(0x6A); // i32.add
        }
        i32_const_u(kMainRamBase);
        op(0x6B); // i32.sub
        local_tee(L_ADDR);

        // if (addr > kMainRamSize - size || (addr & align_mask) != 0) -> bailout
        i32_const_u(kMainRamSize - size);
        op(0x4B); // i32.gt_u
        if (align_mask != 0u) {
            local_get(L_ADDR);
            i32_const_u(align_mask);
            op(0x71); // i32.and
            op(0x45); // i32.eqz
            op(0x45); // i32.eqz (i.e. != 0)
            op(0x72); // i32.or
        }
        u8(0x04); u8(0x40); // if (void)
        local_get(L_CTX);
        i32_const_u(op_pc);
        i32_store(2u, kOffPc);
        i32_const(0);
        op(0x0F); // return 0
        u8(0x0B); // end if

        // L_ADDR = L_RAM + L_ADDR
        local_get(L_RAM);
        local_get(L_ADDR);
        op(0x6A); // i32.add
        local_set(L_ADDR);
    }
};

void emit_op(WasmBuf &w, const JitOp &op, std::uint32_t bail_pc) {
    switch (op.kind) {
    case K::Nop:
        break;
    case K::Addiu:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs);
        w.i32_const(op.imm);
        w.op(0x6A); // i32.add
        w.end_store_gpr(op.rt);
        break;
    case K::Addu:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x6A);
        w.end_store_gpr(op.rd);
        break;
    case K::Subu:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x6B);
        w.end_store_gpr(op.rd);
        break;
    case K::Lui:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.i32_const_u(static_cast<std::uint32_t>(op.imm) << 16u);
        w.end_store_gpr(op.rt);
        break;
    case K::Ori:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs); w.i32_const_u(static_cast<std::uint32_t>(op.imm) & 0xFFFFu); w.op(0x72);
        w.end_store_gpr(op.rt);
        break;
    case K::Andi:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs); w.i32_const_u(static_cast<std::uint32_t>(op.imm) & 0xFFFFu); w.op(0x71);
        w.end_store_gpr(op.rt);
        break;
    case K::Xori:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs); w.i32_const_u(static_cast<std::uint32_t>(op.imm) & 0xFFFFu); w.op(0x73);
        w.end_store_gpr(op.rt);
        break;
    case K::Or:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x72);
        w.end_store_gpr(op.rd);
        break;
    case K::And:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x71);
        w.end_store_gpr(op.rd);
        break;
    case K::Xor:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x73);
        w.end_store_gpr(op.rd);
        break;
    case K::Nor:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x72); w.i32_const(-1); w.op(0x73);
        w.end_store_gpr(op.rd);
        break;
    case K::Sll:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.i32_const(op.sa); w.op(0x74);
        w.end_store_gpr(op.rd);
        break;
    case K::Srl:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.i32_const(op.sa); w.op(0x76);
        w.end_store_gpr(op.rd);
        break;
    case K::Sra:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.i32_const(op.sa); w.op(0x75);
        w.end_store_gpr(op.rd);
        break;
    case K::Sllv:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.load_gpr(op.rs); w.op(0x74);
        w.end_store_gpr(op.rd);
        break;
    case K::Srlv:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.load_gpr(op.rs); w.op(0x76);
        w.end_store_gpr(op.rd);
        break;
    case K::Srav:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.load_gpr(op.rs); w.op(0x75);
        w.end_store_gpr(op.rd);
        break;
    case K::Slt:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x48); // i32.lt_s
        w.end_store_gpr(op.rd);
        break;
    case K::Sltu:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rs); w.load_gpr(op.rt); w.op(0x49); // i32.lt_u
        w.end_store_gpr(op.rd);
        break;
    case K::Slti:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs); w.i32_const(op.imm); w.op(0x48);
        w.end_store_gpr(op.rt);
        break;
    case K::Sltiu:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs); w.i32_const(op.imm); w.op(0x49);
        w.end_store_gpr(op.rt);
        break;
    case K::Movz:
        if (op.rd == 0u) break;
        w.load_gpr(op.rt); w.op(0x45); // i32.eqz
        w.u8(0x04); w.u8(0x40);
        w.begin_store_gpr(op.rd); w.load_gpr(op.rs); w.end_store_gpr(op.rd);
        w.u8(0x0B);
        break;
    case K::Movn:
        if (op.rd == 0u) break;
        w.load_gpr(op.rt);
        w.u8(0x04); w.u8(0x40);
        w.begin_store_gpr(op.rd); w.load_gpr(op.rs); w.end_store_gpr(op.rd);
        w.u8(0x0B);
        break;
    case K::Seb:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.i32_const(24); w.op(0x74); w.i32_const(24); w.op(0x75);
        w.end_store_gpr(op.rd);
        break;
    case K::Seh:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.load_gpr(op.rt); w.i32_const(16); w.op(0x74); w.i32_const(16); w.op(0x75);
        w.end_store_gpr(op.rd);
        break;
    case K::Ext: {
        if (op.rt == 0u) break;
        const std::uint32_t size = static_cast<std::uint32_t>(op.rd) + 1u;
        const std::uint32_t mask = size >= 32u ? 0xFFFFFFFFu : ((1u << size) - 1u);
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rs);
        if (op.sa != 0u) { w.i32_const(op.sa); w.op(0x76); }
        w.i32_const_u(mask); w.op(0x71);
        w.end_store_gpr(op.rt);
        break;
    }
    case K::Ins: {
        if (op.rt == 0u) break;
        const std::uint32_t pos = op.sa;
        const std::uint32_t size = op.rd >= pos ? (static_cast<std::uint32_t>(op.rd) - pos + 1u) : 1u;
        const std::uint32_t mask = size >= 32u ? 0xFFFFFFFFu : ((1u << size) - 1u);
        w.begin_store_gpr(op.rt);
        w.load_gpr(op.rt); w.i32_const_u(~(mask << pos)); w.op(0x71);
        w.load_gpr(op.rs); w.i32_const_u(mask); w.op(0x71);
        if (pos != 0u) { w.i32_const(static_cast<std::int32_t>(pos)); w.op(0x74); }
        w.op(0x72);
        w.end_store_gpr(op.rt);
        break;
    }
    case K::Max:
        if (op.rd == 0u) break;
        w.load_gpr(op.rs); w.local_set(L_TMP);
        w.load_gpr(op.rt); w.local_set(L_TMP2);
        w.begin_store_gpr(op.rd);
        w.local_get(L_TMP); w.local_get(L_TMP2);
        w.local_get(L_TMP); w.local_get(L_TMP2); w.op(0x4A); // i32.gt_s
        w.op(0x1B); // select
        w.end_store_gpr(op.rd);
        break;
    case K::Min:
        if (op.rd == 0u) break;
        w.load_gpr(op.rs); w.local_set(L_TMP);
        w.load_gpr(op.rt); w.local_set(L_TMP2);
        w.begin_store_gpr(op.rd);
        w.local_get(L_TMP); w.local_get(L_TMP2);
        w.local_get(L_TMP); w.local_get(L_TMP2); w.op(0x48); // i32.lt_s
        w.op(0x1B); // select
        w.end_store_gpr(op.rd);
        break;
    case K::Mult:
        w.load_gpr(op.rs); w.op(0xAC); // i64.extend_i32_s
        w.load_gpr(op.rt); w.op(0xAC);
        w.op(0x7E); // i64.mul
        w.local_tee(L_TMP64);
        w.op(0xA7); // i32.wrap_i64
        w.local_set(L_TMP);
        w.local_get(L_CTX); w.local_get(L_TMP); w.i32_store(2u, kOffLo);
        w.local_get(L_CTX);
        w.local_get(L_TMP64); w.u8(0x42); w.sleb(32); w.op(0x88); w.op(0xA7); // i64.shr_u 32 -> i32
        w.i32_store(2u, kOffHi);
        break;
    case K::Multu:
        w.load_gpr(op.rs); w.op(0xAD); // i64.extend_i32_u
        w.load_gpr(op.rt); w.op(0xAD);
        w.op(0x7E);
        w.local_tee(L_TMP64);
        w.op(0xA7);
        w.local_set(L_TMP);
        w.local_get(L_CTX); w.local_get(L_TMP); w.i32_store(2u, kOffLo);
        w.local_get(L_CTX);
        w.local_get(L_TMP64); w.u8(0x42); w.sleb(32); w.op(0x88); w.op(0xA7);
        w.i32_store(2u, kOffHi);
        break;
    case K::Mflo:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.local_get(L_CTX); w.i32_load(2u, kOffLo);
        w.end_store_gpr(op.rd);
        break;
    case K::Mfhi:
        if (op.rd == 0u) break;
        w.begin_store_gpr(op.rd);
        w.local_get(L_CTX); w.i32_load(2u, kOffHi);
        w.end_store_gpr(op.rd);
        break;

    // Memory ops (Main RAM fast path, bailout on VRAM/scratchpad/unaligned)
    case K::Lw:
        w.emit_ram_addr_check(op.rs, op.imm, 4u, 3u, bail_pc);
        if (op.rt != 0u) {
            w.begin_store_gpr(op.rt);
            w.local_get(L_ADDR); w.i32_load(2u, 0u);
            w.end_store_gpr(op.rt);
        }
        break;
    case K::Sw:
        w.emit_ram_addr_check(op.rs, op.imm, 4u, 3u, bail_pc);
        w.local_get(L_ADDR); w.load_gpr(op.rt); w.i32_store(2u, 0u);
        break;
    case K::Lbu:
        w.emit_ram_addr_check(op.rs, op.imm, 1u, 0u, bail_pc);
        if (op.rt != 0u) {
            w.begin_store_gpr(op.rt);
            w.local_get(L_ADDR); w.i32_load8_u(0u);
            w.end_store_gpr(op.rt);
        }
        break;
    case K::Lb:
        w.emit_ram_addr_check(op.rs, op.imm, 1u, 0u, bail_pc);
        if (op.rt != 0u) {
            w.begin_store_gpr(op.rt);
            w.local_get(L_ADDR); w.i32_load8_s(0u);
            w.end_store_gpr(op.rt);
        }
        break;
    case K::Lhu:
        w.emit_ram_addr_check(op.rs, op.imm, 2u, 1u, bail_pc);
        if (op.rt != 0u) {
            w.begin_store_gpr(op.rt);
            w.local_get(L_ADDR); w.i32_load16_u(0u);
            w.end_store_gpr(op.rt);
        }
        break;
    case K::Lh:
        w.emit_ram_addr_check(op.rs, op.imm, 2u, 1u, bail_pc);
        if (op.rt != 0u) {
            w.begin_store_gpr(op.rt);
            w.local_get(L_ADDR); w.i32_load16_s(0u);
            w.end_store_gpr(op.rt);
        }
        break;
    case K::Sb:
        w.emit_ram_addr_check(op.rs, op.imm, 1u, 0u, bail_pc);
        w.local_get(L_ADDR); w.load_gpr(op.rt); w.i32_store8(0u);
        break;
    case K::Sh:
        w.emit_ram_addr_check(op.rs, op.imm, 2u, 1u, bail_pc);
        w.local_get(L_ADDR); w.load_gpr(op.rt); w.i32_store16(0u);
        break;

    // Scalar FPU ops
    case K::Lwc1:
        w.emit_ram_addr_check(op.rs, op.imm, 4u, 3u, bail_pc);
        w.local_get(L_CTX); w.local_get(L_ADDR); w.i32_load(2u, 0u);
        w.i32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.rt) * 4u);
        break;
    case K::Swc1:
        w.emit_ram_addr_check(op.rs, op.imm, 4u, 3u, bail_pc);
        w.local_get(L_ADDR); w.load_fpr_i32(op.rt); w.i32_store(2u, 0u);
        break;
    case K::Mfc1:
        if (op.rt == 0u) break;
        w.begin_store_gpr(op.rt);
        w.load_fpr_i32(op.rd);
        w.end_store_gpr(op.rt);
        break;
    case K::Mtc1:
        w.local_get(L_CTX); w.load_gpr(op.rt);
        w.i32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.rd) * 4u);
        break;
    case K::AddS:
        w.local_get(L_CTX); w.load_fpr(op.rd); w.load_fpr(op.rt); w.op(0x92);
        w.f32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::SubS:
        w.local_get(L_CTX); w.load_fpr(op.rd); w.load_fpr(op.rt); w.op(0x93);
        w.f32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::MulS:
        w.local_get(L_CTX); w.load_fpr(op.rd); w.load_fpr(op.rt); w.op(0x94);
        w.f32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::DivS:
        w.local_get(L_CTX); w.load_fpr(op.rd); w.load_fpr(op.rt); w.op(0x95);
        w.f32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::MovS:
        w.local_get(L_CTX); w.load_fpr_i32(op.rd);
        w.i32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::AbsS:
        w.local_get(L_CTX); w.load_fpr_i32(op.rd); w.i32_const_u(0x7FFFFFFFu); w.op(0x71);
        w.i32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::NegS:
        w.local_get(L_CTX); w.load_fpr_i32(op.rd); w.i32_const_u(0x80000000u); w.op(0x73);
        w.i32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::CvtSW:
        w.local_get(L_CTX); w.load_fpr_i32(op.rd); w.op(0xB2); // f32.convert_i32_s
        w.f32_store(2u, kOffFpr + static_cast<std::uint32_t>(op.sa) * 4u);
        break;
    case K::FpuCompare: {
        const std::uint32_t cc = op.word & 0xFu;
        w.load_fpr(op.rd); w.local_set(L_FTMP);
        w.load_fpr(op.rt); w.local_set(L_FTMP2);
        w.i32_const(0);
        if ((cc & 1u) != 0u) {
            // unordered: (fs != fs) || (ft != ft)
            w.local_get(L_FTMP); w.local_get(L_FTMP); w.op(0x5C);
            w.local_get(L_FTMP2); w.local_get(L_FTMP2); w.op(0x5C);
            w.op(0x72); w.op(0x72);
        }
        if ((cc & 2u) != 0u) {
            w.local_get(L_FTMP); w.local_get(L_FTMP2); w.op(0x5B); // f32.eq
            w.op(0x72);
        }
        if ((cc & 4u) != 0u) {
            w.local_get(L_FTMP); w.local_get(L_FTMP2); w.op(0x5D); // f32.lt
            w.op(0x72);
        }
        w.local_set(L_TMP);
        // fcr31 = (fcr31 & ~(1<<23)) | (cond << 23)
        w.local_get(L_CTX);
        w.local_get(L_CTX); w.i32_load(2u, kOffFcr31); w.i32_const_u(~(1u << 23u)); w.op(0x71);
        w.local_get(L_TMP); w.i32_const(23); w.op(0x74);
        w.op(0x72);
        w.i32_store(2u, kOffFcr31);
        break;
    }
    default:
        break;
    }
}

void emit_branch_cond(WasmBuf &w, const JitOp &br) {
    switch (br.kind) {
    case K::Beq: case K::Beql:
        w.load_gpr(br.rs); w.load_gpr(br.rt); w.op(0x46); break; // i32.eq
    case K::Bne: case K::Bnel:
        w.load_gpr(br.rs); w.load_gpr(br.rt); w.op(0x47); break; // i32.ne
    case K::Blez: case K::Blezl:
        w.load_gpr(br.rs); w.i32_const(0); w.op(0x4C); break;    // i32.le_s
    case K::Bgtz: case K::Bgtzl:
        w.load_gpr(br.rs); w.i32_const(0); w.op(0x4A); break;    // i32.gt_s
    case K::Bltz: case K::Bltzl: case K::Bltzal: case K::Bltzall:
        w.load_gpr(br.rs); w.i32_const(0); w.op(0x48); break;    // i32.lt_s
    case K::Bgez: case K::Bgezl: case K::Bgezal: case K::Bgezall:
        w.load_gpr(br.rs); w.i32_const(0); w.op(0x4E); break;    // i32.ge_s
    case K::Bc1f: case K::Bc1fl:
        w.local_get(L_CTX); w.i32_load(2u, kOffFcr31); w.i32_const_u(1u << 23u); w.op(0x71); w.op(0x45); break;
    case K::Bc1t: case K::Bc1tl:
        w.local_get(L_CTX); w.i32_load(2u, kOffFcr31); w.i32_const_u(1u << 23u); w.op(0x71); w.op(0x45); w.op(0x45); break;
    default:
        w.i32_const(0); break;
    }
}

} // namespace

std::vector<std::uint8_t> emit_wasm_block(const JitBlockIR &ir, const WasmMemorySpec &mem_spec) {
    WasmBuf mod;
    // Magic + Version 1
    static constexpr std::uint8_t kMagic[8] = {0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00};
    mod.bytes(kMagic, 8u);

    // Section 1: Type [(i32, i32) -> i32]
    {
        WasmBuf s;
        s.uleb(1u);
        s.u8(0x60); s.uleb(2u); s.u8(0x7F); s.u8(0x7F); s.uleb(1u); s.u8(0x7F);
        mod.section(1u, s);
    }
    // Section 2: Import (env.memory)
    {
        WasmBuf s;
        s.uleb(1u);
        s.str("env"); s.str("memory"); s.u8(0x02);
        if (mem_spec.shared) {
            s.u8(0x03); s.uleb(mem_spec.min_pages); s.uleb(mem_spec.max_pages);
        } else {
            s.u8(0x00); s.uleb(mem_spec.min_pages);
        }
        mod.section(2u, s);
    }
    // Section 3: Function [type 0]
    {
        WasmBuf s;
        s.uleb(1u); s.uleb(0u);
        mod.section(3u, s);
    }
    // Section 7: Export ["run" -> func 0]
    {
        WasmBuf s;
        s.uleb(1u); s.str("run"); s.u8(0x00); s.uleb(0u);
        mod.section(7u, s);
    }
    // Section 10: Code
    {
        WasmBuf body;
        // 3 local groups: 5x i32 (addr, tmp, tmp2, trip, br), 1x i64 (tmp64), 2x f32 (ftmp, ftmp2)
        body.uleb(3u);
        body.uleb(5u); body.u8(0x7F);
        body.uleb(1u); body.u8(0x7E);
        body.uleb(2u); body.u8(0x7D);

        if (ir.is_self_loop) {
            body.i32_const(256);
            body.local_set(L_TRIP);
            body.u8(0x03); body.u8(0x40); // loop (void)
        }

        for (const auto &op : ir.body) {
            emit_op(body, op, op.pc);
        }

        if (!ir.has_branch) {
            body.i32_const_u(ir.end_pc);
        } else {
            const JitOp &br = ir.branch;
            if (br.kind == K::J || br.kind == K::Jal) {
                if (br.kind == K::Jal) {
                    body.begin_store_gpr(31u);
                    body.i32_const_u(br.pc + 8u);
                    body.end_store_gpr(31u);
                }
                emit_op(body, ir.delay_slot, br.pc);
                body.i32_const_u(ir.branch_target);
            } else if (br.kind == K::Jr || br.kind == K::Jalr) {
                body.load_gpr(br.rs);
                body.local_set(L_BR);
                if (br.kind == K::Jalr) {
                    const std::uint8_t link_reg = (br.rd == 0u) ? 31u : br.rd;
                    body.begin_store_gpr(link_reg);
                    body.i32_const_u(br.pc + 8u);
                    body.end_store_gpr(link_reg);
                }
                emit_op(body, ir.delay_slot, br.pc);
                body.local_get(L_BR);
            } else {
                // Conditional branch
                if (ir.branch_is_link) {
                    body.begin_store_gpr(31u);
                    body.i32_const_u(br.pc + 8u);
                    body.end_store_gpr(31u);
                }
                emit_branch_cond(body, br);
                body.local_set(L_BR);
                if (ir.branch_is_likely) {
                    body.local_get(L_BR);
                    body.u8(0x04); body.u8(0x40); // if (taken)
                    emit_op(body, ir.delay_slot, br.pc);
                    body.u8(0x0B);
                } else {
                    emit_op(body, ir.delay_slot, br.pc);
                }
                if (ir.is_self_loop) {
                    // if (taken && --trip > 0) br 0 (loop!)
                    body.local_get(L_BR);
                    body.u8(0x04); body.u8(0x40);
                    body.local_get(L_TRIP); body.i32_const(1); body.op(0x6B); body.local_tee(L_TRIP);
                    body.i32_const(0); body.op(0x4A); // > 0
                    body.u8(0x0D); body.uleb(1u); // br_if 1 (loop is depth 1 inside if)
                    body.i32_const_u(ir.branch_target);
                    body.op(0x0F); // return start_pc when trip exhausted
                    body.u8(0x0B); // end if
                    body.u8(0x0B); // end loop
                    body.i32_const_u(br.pc + 8u);
                } else {
                    body.i32_const_u(ir.branch_target);
                    body.i32_const_u(br.pc + 8u);
                    body.local_get(L_BR);
                    body.op(0x1B); // select
                }
            }
        }
        body.u8(0x0B); // end function

        WasmBuf s;
        s.uleb(1u);
        s.uleb(static_cast<std::uint32_t>(body.b.size()));
        s.bytes(body.b.data(), body.b.size());
        mod.section(10u, s);
    }
    return mod.b;
}

#if defined(__EMSCRIPTEN__)

EM_JS(int, js_wasm_jit_available, (), {
    return (typeof WebAssembly === 'object' && typeof WebAssembly.Module === 'function' &&
            typeof wasmMemory !== 'undefined') ? 1 : 0;
});

EM_JS(int, js_wasm_jit_mem_is_shared, (), {
    return (typeof SharedArrayBuffer !== 'undefined' && wasmMemory.buffer instanceof SharedArrayBuffer) ? 1 : 0;
});

EM_JS(int, js_wasm_jit_mem_pages, (), {
    return (wasmMemory.buffer.byteLength >>> 16) | 0;
});

EM_JS(int, js_wasm_jit_compile, (const std::uint8_t *ptr, int len), {
    try {
        if (!Module._pspJitFns) Module._pspJitFns = [];
        if (!Module._pspJitTableIdx) Module._pspJitTableIdx = [];
        var bytes = HEAPU8.slice(ptr, ptr + len);
        var mod = new WebAssembly.Module(bytes);
        var inst = new WebAssembly.Instance(mod, { env: { memory: wasmMemory } });
        var fn = inst.exports.run;
        var handle = Module._pspJitFns.length;
        Module._pspJitFns.push(fn);
        var tblIdx = 0;
        if (typeof wasmTable !== 'undefined' && wasmTable && typeof wasmTable.grow === 'function') {
            try {
                tblIdx = wasmTable.grow(1);
                wasmTable.set(tblIdx, fn);
            } catch (e) {
                tblIdx = 0;
            }
        }
        Module._pspJitTableIdx.push(tblIdx);
        return handle;
    } catch (e) {
        return -1;
    }
});

EM_JS(int, js_wasm_jit_table_idx, (int handle), {
    return (Module._pspJitTableIdx && handle >= 0 && handle < Module._pspJitTableIdx.length)
        ? (Module._pspJitTableIdx[handle] | 0) : 0;
});

EM_JS(std::uint32_t, js_wasm_jit_call, (int handle, void *ctx_ptr, std::uint8_t *ram_ptr), {
    return Module._pspJitFns[handle](ctx_ptr, ram_ptr) >>> 0;
});

EM_JS(void, js_wasm_jit_reset, (), {
    Module._pspJitFns = [];
    Module._pspJitTableIdx = [];
});

bool wasm_jit_available() noexcept {
    return js_wasm_jit_available() != 0;
}

WasmMemorySpec wasm_jit_memory_spec() noexcept {
    WasmMemorySpec spec{};
    spec.shared = (js_wasm_jit_mem_is_shared() != 0);
    const std::uint32_t pages = static_cast<std::uint32_t>(js_wasm_jit_mem_pages());
    spec.min_pages = pages > 0u ? pages : 1u;
    spec.max_pages = spec.shared ? spec.min_pages : 0u;
    return spec;
}

int wasm_jit_compile(const std::uint8_t *bytes, std::size_t size) noexcept {
    return js_wasm_jit_compile(bytes, static_cast<int>(size));
}

JitBlockFn wasm_jit_get_fn(int handle) noexcept {
    const int idx = js_wasm_jit_table_idx(handle);
    if (idx <= 0) return nullptr;
    return reinterpret_cast<JitBlockFn>(static_cast<std::uintptr_t>(idx));
}

std::uint32_t wasm_jit_call(int handle, void *ctx_ptr, std::uint8_t *ram_ptr) noexcept {
    return js_wasm_jit_call(handle, ctx_ptr, ram_ptr);
}

void wasm_jit_reset() noexcept {
    js_wasm_jit_reset();
}

#endif

} // namespace pspvjit
