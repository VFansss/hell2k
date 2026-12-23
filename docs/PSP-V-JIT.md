# PSP-V-JIT

PSP-V-JIT (`psp-v-jit`) is an MIT-licensed dynamic recompiler for PSP Allegrex code. It lives in [`src/jit/`](../src/jit), builds as the `pspvjit` static library, and links to `psprecomp_core`. The library compiles frequently executed guest basic blocks to WebAssembly in the browser or AArch64 machine code on native ARM64 hosts. Unsupported instructions and cold blocks use the PSPRecomp interpreter. A host may also dispatch functions it has recompiled ahead of time.

## Scope and versioning

- The library handles CPU decoding, block analysis, code emission, and dispatch. The host supplies guest memory, game loading, graphics, audio, input, and PSP system calls. Game-specific hooks, save formats, and multiplayer belong in the host or game profile.
- ARM64 and Emscripten are the execution backends. Native x86-64 runs the interpreter and can still build and test both code emitters.
- [`src/jit/VERSION.txt`](../src/jit/VERSION.txt) records the JIT release date in `YYYYMMDD` format. The runtime exposes this value through `pspvjit::version()` and prints it beside the backend in diagnostics. It has a separate version from the host application. Use the source commit to distinguish builds made on the same day.

## Verification matrix

| JIT version | Game or fixture | Backend and environment | Evidence |
| --- | --- | --- | --- |
| Unversioned predecessor, 2026-12-21 | WTF: Work Time Fun, USA v1.01 (`ULUS-10172`) | Native ARM64, OnePlus Nord 2 | Pendemonium verified at 60 FPS with clean audio in the historical development notes. |
| Unversioned predecessor, 2026-12-21 | WTF: Work Time Fun, USA v1.01 (`ULUS-10172`) | WebAssembly JIT, Chrome and Firefox on Android | Menus and gameplay verified historically. Firefox had lower rendering throughput. |
| `20261222` | WTF: Work Time Fun, USA v1.01 (`ULUS-10172`) | Windows x86-64 headless, interpreter fallback | Booted the local game and ran 360 frames. Diagnostics reported the date version and the interpreter backend. |
| `20261222` | Synthetic Allegrex blocks | WebAssembly executed in Node.js/V8 | The regression suite checks loops, RAM, scalar FPU state, indirect branches, and slow-memory and delay-slot fallbacks. |
| `20261222` | Synthetic Allegrex blocks | ARM64 emitter exercised by the native C++ suite | Verifies emission for representative blocks. Running emitted ARM64 instructions requires an ARM64 host. |

The `20261222` public-profile Android ARM64 APK and zero-preload WebAssembly artifact both built and carry the JIT date in their compiled code. The Android verification was a build and package check.

The historical game runs are recorded in [LEARNINGS.md](LEARNINGS.md#12-decoupled-dynamic-mips-jit-engine-srcjit-featurejit-engine-2026-12-21). The current release's synthetic cases establish instruction-level regression coverage. They do not establish end-to-end compatibility for additional games. Record each new playtest with the JIT date, source commit, game revision, device, backend, and scenes covered.

## Integration pitfalls

- **Code overlays.** Work Time Fun replaces minigame code in the same guest memory window at `0x09F19200`. The dispatcher treats the region at and above `0x09F00000` specially, and the cache tag samples bytes at two fixed offsets. That assumption belongs to the current integration. Before using the JIT for a title that changes code elsewhere, wire cache invalidation to that title's code loading or the host's executable-memory changes. Call `pspvjit::reset_jit()` when replacing the guest session.
- **Memory and MIPS delay slots.** The fast path covers ordinary PSP main RAM. Accesses outside it return to the interpreter. If a slow access occurs in a branch delay slot, execution must resume at the branch so its control flow is replayed. Keep the existing V8 regression for that case.
- **WebAssembly memory and tables.** Generated modules must import memory with the same sharedness and compatible limits as the Emscripten runtime. The host must expose `wasmMemory` and `wasmTable` and permit table growth. Exercise the browser path with cross-origin isolation enabled when using pthreads.
- **ARM64 executable memory.** Keep the host's executable-memory permissions and instruction-cache synchronization intact. Android can require a write-then-execute fallback, and Apple Silicon uses the JIT write-protection API. A successful cross-compile confirms ABI and linking, with runtime verification carried out on hardware.
- **Cache settings.** `JitConfig` defaults (256 executions before compiling, 16,384 blocks) are the engine's initial settings. Until 2026-12-23 a default-constructed `JitConfig` held older values (64 and 4,096), so passing one to `configure_jit()` shrank the cache. In copies older than that, start from `jit_config()`.
- **Comparable benchmarks.** Use the same game revision, scene, input, platform, render scale, and build settings. Compare JIT on/off and correctness before comparing frame times. See [build and benchmark flags](../BUILDING.md#psp-v-jit-build-and-benchmark-flags) for the controls.
- **Windows header lookup.** Keep the date file named `VERSION.txt`. A file named `VERSION` in the public include directory can shadow the C++ standard header `<version>` on a case-insensitive filesystem.
