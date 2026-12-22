# SPDX-License-Identifier: MIT
"""End-to-end WebAssembly JIT verification test.

Dumps real .wasm blocks emitted by src/jit/jit_wasm.cpp (via hell2k_tests --dump-jit-wasm)
and validates + executes them inside Node.js V8 WebAssembly, verifying bit-exact MIPS
register, FPU, FCR31, PC, RAM, and slow-memory bailout semantics.
"""
from __future__ import annotations

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def _find_test_exe() -> Path | None:
    for rel in (
        "build/win-x64-headless/hell2k_tests.exe",
        "build/win-x64-headless/hell2k_tests",
        "build/native/hell2k_tests.exe",
        "build/native/hell2k_tests",
    ):
        p = ROOT / rel
        if p.is_file():
            return p
    return None


NODE_VERIFY_JS = r"""
const fs = require('fs');
const path = require('path');

const dir = process.argv[1];
const assertEq = (actual, expected, msg) => {
  if (actual !== expected) {
    throw new Error(`${msg}: expected ${expected}, got ${actual}`);
  }
};

// Allocate 1 WASM page (64 KiB):
//   ctx at byte 0   (AllegrexContext: gpr[32]@0, hi@128, lo@132, pc@136, fpr[32]@140, fcr31@268)
//   ram at byte 4096 (simulates guest main RAM starting at 0x08000000)
const mem = new WebAssembly.Memory({ initial: 1 });
const u32 = new Uint32Array(mem.buffer);
const f32 = new Float32Array(mem.buffer);
const CTX = 0;
const RAM = 4096;

function loadBlock(name) {
  const bytes = fs.readFileSync(path.join(dir, name));
  if (!WebAssembly.validate(bytes)) {
    throw new Error(`WebAssembly.validate failed for ${name}`);
  }
  const mod = new WebAssembly.Module(bytes);
  const inst = new WebAssembly.Instance(mod, { env: { memory: mem } });
  return inst.exports.run;
}

// 1. Self-loop sum 1..10 = 55
{
  const run = loadBlock('loop_sum.wasm');
  u32.fill(0, 0, 256);
  u32[2] = 0;   // $v0 = 0
  u32[4] = 10;  // $a0 = 10
  u32[34] = 0x08901000; // pc
  const nextPc = run(CTX, RAM) >>> 0;
  assertEq(nextPc, 0x08901010, 'loop_sum return next_pc == 0x08901010');
  assertEq(u32[2], 55, 'loop_sum $v0 == 55');
  assertEq(u32[4], 0, 'loop_sum $a0 == 0');
}

// 2. ALU + RAM load/store + scalar FPU + c.lt.s + jr $ra
{
  const run = loadBlock('alu_mem_fpu.wasm');
  u32.fill(0, 0, 256);
  u32[4] = 0x08000100;  // $a0 -> ram + 0x100
  u32[5] = 0x12345670;  // $a1
  u32[31] = 0x08909990; // $ra
  f32[35 + 0] = 3.5;    // $f0 (offset 140 = 35*4)
  f32[35 + 1] = 2.0;    // $f1
  f32[35 + 3] = 1.25;   // $f3
  const nextPc = run(CTX, RAM) >>> 0;
  assertEq(nextPc, 0x08909990, 'alu_mem_fpu return next_pc == 0x08909990');
  assertEq(u32[(RAM + 0x100) >> 2], 0x12345670, 'sw wrote RAM');
  assertEq(u32[2], 0x12345677, 'lw + addiu 7 == 0x12345677');
  assertEq(f32[35 + 2], 7.0, 'mul.s $f2 == 7.0');
  assertEq(f32[35 + 4], 8.25, 'add.s $f4 == 8.25');
  assertEq((u32[67] & (1 << 23)) !== 0, true, 'c.lt.s set FCR31 condition bit (offset 268 = 67*4)');

  // 3. Slow-memory bailout test (address outside Main RAM -> VRAM 0x04000000)
  u32[4] = 0x04000000;
  u32[34] = 0xDEADBEEF;
  const bail = run(CTX, RAM);
  assertEq(bail, 0, 'VRAM store cleanly bails out to interpreter');
  assertEq(u32[34], 0x08902000, 'bailout sets ctx->pc to faulting sw instruction');
}

// 4. Delay-slot VRAM bailout must rewind ctx->pc to the branch PC (0x08904004), NOT delay slot (0x08904008)!
{
  const run = loadBlock('delay_bail.wasm');
  u32.fill(0, 0, 256);
  u32[4] = 5;          // $a0 = 5
  u32[5] = 0xCAFEBABE; // $a1
  u32[6] = 0x04000000; // $a2 = VRAM (triggers bailout in delay slot)
  const bail = run(CTX, RAM);
  assertEq(bail, 0, 'delay-slot VRAM store bails out');
  assertEq(u32[34], 0x08904004, 'delay-slot bailout rewinds ctx->pc to branch PC so branch is not lost');
}

console.log('jit_wasm V8 verification passed');
"""


class TestJitWasmExecution(unittest.TestCase):
    def test_emitted_wasm_blocks_execute_bit_exact_in_v8(self) -> None:
        exe = _find_test_exe()
        if exe is None:
            self.skipTest("hell2k_tests binary not built yet")
        node = shutil.which("node")
        if node is None:
            self.skipTest("node not installed")

        with tempfile.TemporaryDirectory() as tmp:
            res = subprocess.run(
                [str(exe), "--dump-jit-wasm", tmp],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, f"hell2k_tests failed:\n{res.stdout}\n{res.stderr}")
            v8 = subprocess.run(
                [node, "-e", NODE_VERIFY_JS, tmp],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(v8.returncode, 0, f"V8 WASM JIT check failed:\n{v8.stdout}\n{v8.stderr}")
            self.assertIn("jit_wasm V8 verification passed", v8.stdout)


if __name__ == "__main__":
    unittest.main()
