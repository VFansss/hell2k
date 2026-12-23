// SPDX-License-Identifier: MIT

#include "jit_engine.hpp"
#include "jit_arm64.hpp"
#include "jit_wasm.hpp"
#include "psprecomp/interpreter.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>

namespace pspvjit {

const char *version() noexcept { return PSPVJIT_VERSION; }

namespace {

constexpr std::size_t kJitCacheSize = 16384u;
// Yield back to Runtime::run() frequently so high-priority 5.8 ms SAS audio threads can preempt cleanly.
constexpr std::uint32_t kBudgetSteps = 4096u;

enum class SlotState : std::uint8_t { Empty, Counting, Pending, Compiled, Rejected };

struct JitSlot {
    std::uint32_t start_pc{0u};
    std::uint32_t end_pc{0u};
    std::uint32_t first_word{0u};
    std::uint32_t last_word{0u};
    std::uint64_t overlay_tag{0u};
    std::uint32_t hits{0u};
    SlotState state{SlotState::Empty};
    JitBlockFn fn{nullptr};
    int wasm_slot{-1};
    bool target_is_registered{false};
    bool fallthrough_is_registered{false};
    bool has_indirect_branch{false};
    std::uint32_t branch_target{0u};
    std::uint32_t fallthrough_pc{0u};
    JitSlot *chain_target{nullptr};
    JitSlot *chain_fallthrough{nullptr};
};

std::atomic<bool> g_jit_enabled{JitConfig{}.enabled};
std::atomic<std::uint32_t> g_hot_threshold{JitConfig{}.hot_threshold};
std::atomic<std::uint32_t> g_max_blocks{JitConfig{}.max_compiled_blocks};

thread_local std::array<JitSlot, kJitCacheSize> g_slots{};
thread_local JitStats g_stats{};

inline std::uint32_t fast_read32(const std::uint8_t *ram, const psprecomp::GuestMemory &m, std::uint32_t pc) {
    const std::uint32_t off = pc - kMainRamBase;
    if (ram != nullptr && off <= kMainRamSize - 4u && (off & 3u) == 0u) {
        std::uint32_t v = 0u;
        std::memcpy(&v, ram + off, 4u);
        return v;
    }
    return m.load32(pc);
}

inline bool backend_available() noexcept {
#if defined(HELL2K_ENABLE_JIT) && HELL2K_ENABLE_JIT
#if defined(__EMSCRIPTEN__)
    return wasm_jit_available();
#elif defined(__aarch64__) || defined(_M_ARM64)
    return arm64_jit_available();
#else
    return false;
#endif
#else
    return false;
#endif
}

inline const char *active_backend_name() noexcept {
#if defined(HELL2K_ENABLE_JIT) && HELL2K_ENABLE_JIT
#if defined(__EMSCRIPTEN__)
    return wasm_jit_available() ? "wasm-jit" : "interp";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return arm64_jit_available() ? "arm64-jit" : "interp";
#else
    return "interp";
#endif
#else
    return "disabled";
#endif
}

void compile_slot(psprecomp::Runtime &rt, const psprecomp::GuestMemory &mem,
                  const std::uint8_t *ram, std::uint32_t pc, std::uint64_t ov_tag, JitSlot &slot) {
    if (g_stats.compiled_blocks >= g_max_blocks.load(std::memory_order_relaxed)) {
        slot.state = SlotState::Rejected;
        return;
    }

    const auto t0 = std::chrono::steady_clock::now();
    JitBlockIR ir;
    if (!analyze_jit_block(rt, mem, ram, pc, ov_tag, ir)) {
        slot.state = SlotState::Rejected;
        ++g_stats.rejected_blocks;
        return;
    }

    slot.start_pc = ir.start_pc;
    slot.end_pc = ir.end_pc;
    slot.first_word = ir.first_word;
    slot.last_word = ir.last_word;
    slot.overlay_tag = ir.overlay_tag;
    slot.target_is_registered = ir.target_is_registered;
    slot.fallthrough_is_registered = ir.fallthrough_is_registered;
    slot.has_indirect_branch = ir.has_branch && (ir.branch.kind == psprecomp::OpcodeKind::Jr ||
                                                 ir.branch.kind == psprecomp::OpcodeKind::Jalr);
    slot.branch_target = ir.branch_target;
    slot.fallthrough_pc = ir.end_pc;

#if defined(HELL2K_ENABLE_JIT) && HELL2K_ENABLE_JIT
#if defined(__EMSCRIPTEN__)
    std::vector<std::uint8_t> wasm = emit_wasm_block(ir, wasm_jit_memory_spec());
    const int handle = wasm_jit_compile(wasm.data(), wasm.size());
    if (handle >= 0) {
        slot.wasm_slot = handle;
        slot.fn = wasm_jit_get_fn(handle);
        slot.state = SlotState::Compiled;
        ++g_stats.compiled_blocks;
    } else {
        slot.state = SlotState::Rejected;
        ++g_stats.rejected_blocks;
    }
#elif defined(__aarch64__) || defined(_M_ARM64)
    JitBlockFn fn = arm64_jit_compile(ir);
    if (fn != nullptr) {
        slot.fn = fn;
        slot.state = SlotState::Compiled;
        ++g_stats.compiled_blocks;
    } else {
        slot.state = SlotState::Rejected;
        ++g_stats.rejected_blocks;
    }
#else
    slot.state = SlotState::Rejected;
    ++g_stats.rejected_blocks;
#endif
#else
    slot.state = SlotState::Rejected;
#endif

    const auto t1 = std::chrono::steady_clock::now();
    g_stats.compile_ms += std::chrono::duration<double, std::milli>(t1 - t0).count();
}

} // namespace

void configure_jit(const JitConfig &cfg) noexcept {
    g_jit_enabled.store(cfg.enabled, std::memory_order_relaxed);
    g_hot_threshold.store(cfg.hot_threshold, std::memory_order_relaxed);
    g_max_blocks.store(cfg.max_compiled_blocks, std::memory_order_relaxed);
}

JitConfig jit_config() noexcept {
    JitConfig c;
    c.enabled = g_jit_enabled.load(std::memory_order_relaxed);
    c.hot_threshold = g_hot_threshold.load(std::memory_order_relaxed);
    c.max_compiled_blocks = g_max_blocks.load(std::memory_order_relaxed);
    return c;
}

bool jit_enabled() noexcept {
    return g_jit_enabled.load(std::memory_order_relaxed) && backend_available();
}

void set_jit_enabled(bool enabled) noexcept {
    g_jit_enabled.store(enabled, std::memory_order_relaxed);
}

void reset_jit() noexcept {
    g_slots.fill(JitSlot{});
    g_stats = JitStats{};
    g_stats.backend_name = active_backend_name();
#if defined(HELL2K_ENABLE_JIT) && HELL2K_ENABLE_JIT
#if defined(__EMSCRIPTEN__)
    wasm_jit_reset();
#elif defined(__aarch64__) || defined(_M_ARM64)
    arm64_jit_reset();
#endif
#endif
}

JitStats jit_stats() noexcept {
    JitStats s = g_stats;
    s.backend_name = active_backend_name();
    return s;
}

void execute_jit_or_interpret(psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx) {
    if (!jit_enabled()) {
        ++g_stats.interp_fallbacks;
        psprecomp::interpret(rt, ctx);
        return;
    }

    auto &mem = rt.memory();
    std::uint8_t *ram = mem.raw_pointer(kMainRamBase, kMainRamSize);
    if (ram == nullptr) {
        ++g_stats.interp_fallbacks;
        psprecomp::interpret(rt, ctx);
        return;
    }

    const std::uint32_t threshold = g_hot_threshold.load(std::memory_order_relaxed);
    // Compute the overlay fingerprint ONCE per entry (overlays only swap via HLE file/DMA calls).
    const std::uint64_t ov_tag = compute_overlay_tag(ram);
    std::uint32_t dispatches = 0u;
    bool check_registered = false;
    JitSlot *chained_slot = nullptr;

    while (dispatches < kBudgetSteps) {
        const std::uint32_t pc = ctx.pc;
        if (check_registered) {
            if (pc < kOverlayMinPc && rt.has_function(pc)) return;
            check_registered = false;
        }

        // Fast direct-chained path for static BOOT.BIN compiled blocks (skips hash + RAM read).
        if (chained_slot != nullptr && chained_slot->state == SlotState::Compiled &&
            chained_slot->start_pc == pc && pc < kOverlayMinPc) {
            JitSlot &slot = *chained_slot;
            chained_slot = nullptr;
            ++g_stats.jit_hits;
            ++dispatches;
            std::uint32_t next_pc = 0u;
            if (slot.fn != nullptr) {
                next_pc = slot.fn(&ctx, ram);
            }
#if defined(__EMSCRIPTEN__) && defined(HELL2K_ENABLE_JIT) && HELL2K_ENABLE_JIT
            else if (slot.wasm_slot >= 0) {
                next_pc = wasm_jit_call(slot.wasm_slot, &ctx, ram);
            }
#endif
            if (next_pc == 0u) {
                ++g_stats.jit_bailouts;
                if (!psprecomp::interpret_one_block(rt, ctx)) return;
                ++dispatches;
                continue;
            }
            ctx.pc = next_pc;
            if (next_pc == slot.branch_target) {
                if (slot.target_is_registered) return;
                if (slot.chain_target != nullptr) chained_slot = slot.chain_target;
            } else if (next_pc == slot.fallthrough_pc) {
                if (slot.fallthrough_is_registered) return;
                if (slot.chain_fallthrough != nullptr) chained_slot = slot.chain_fallthrough;
            } else if (slot.has_indirect_branch) {
                check_registered = true;
            }
            continue;
        }
        chained_slot = nullptr;

        const std::uint32_t ram_off = pc - kMainRamBase;
        if ((pc & 3u) != 0u || ram_off > kMainRamSize - 8u) {
            ++g_stats.interp_fallbacks;
            psprecomp::interpret(rt, ctx);
            return;
        }

        JitSlot &slot = g_slots[(pc >> 2u) & (kJitCacheSize - 1u)];
        const std::uint32_t w0 = fast_read32(ram, mem, pc);

        const bool matches = (slot.start_pc == pc && slot.first_word == w0 &&
                              (pc < kOverlayMinPc || slot.overlay_tag == ov_tag));

        if (!matches) {
            slot = JitSlot{};
            slot.start_pc = pc;
            slot.first_word = w0;
            slot.overlay_tag = ov_tag;
            slot.state = SlotState::Counting;
            slot.hits = 1u;
        } else if (slot.state == SlotState::Counting) {
            if (++slot.hits >= threshold) {
                compile_slot(rt, mem, ram, pc, ov_tag, slot);
            }
        }

        if (slot.state == SlotState::Compiled) {
            ++g_stats.jit_hits;
            ++dispatches;
            std::uint32_t next_pc = 0u;
            if (slot.fn != nullptr) {
                next_pc = slot.fn(&ctx, ram);
            }
#if defined(__EMSCRIPTEN__) && defined(HELL2K_ENABLE_JIT) && HELL2K_ENABLE_JIT
            else if (slot.wasm_slot >= 0) {
                next_pc = wasm_jit_call(slot.wasm_slot, &ctx, ram);
            }
#endif
            if (next_pc == 0u) {
                // Slow-memory bailout (VRAM / scratchpad / unaligned): ctx.pc points at the exact op.
                ++g_stats.jit_bailouts;
                if (!psprecomp::interpret_one_block(rt, ctx)) return;
                ++dispatches;
                continue;
            }
            ctx.pc = next_pc;
            if (next_pc == slot.branch_target) {
                if (slot.target_is_registered) return;
                if (next_pc < kOverlayMinPc) {
                    JitSlot *cand = &g_slots[(next_pc >> 2u) & (kJitCacheSize - 1u)];
                    if (cand->state == SlotState::Compiled && cand->start_pc == next_pc) {
                        slot.chain_target = cand;
                        chained_slot = cand;
                    }
                }
            } else if (next_pc == slot.fallthrough_pc) {
                if (slot.fallthrough_is_registered) return;
                if (next_pc < kOverlayMinPc) {
                    JitSlot *cand = &g_slots[(next_pc >> 2u) & (kJitCacheSize - 1u)];
                    if (cand->state == SlotState::Compiled && cand->start_pc == next_pc) {
                        slot.chain_fallthrough = cand;
                        chained_slot = cand;
                    }
                }
            } else if (slot.has_indirect_branch) {
                check_registered = true;
            }
            continue;
        }

        // Cold or rejected block: execute ONE basic block in the fast interpreter and stay in
        // the JIT dispatch loop so inner loops & called functions are counted and compiled!
        ++g_stats.interp_fallbacks;
        if (!psprecomp::interpret_one_block(rt, ctx)) return;
        ++dispatches;
    }
}

} // namespace pspvjit
