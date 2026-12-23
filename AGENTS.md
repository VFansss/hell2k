# AGENTS.md — `hell2k` Engineering Guidelines

## 1. Non-Negotiable Legal & Hygiene Rules
- **Zero copyrighted material in git, releases, or GitHub Pages:** NEVER commit or publish ISOs, `BOOT.BIN`, `EBOOT.BIN`, `.prx`, extracted assets (`data_en.pkb`, `.pmf`, `.sgb`), generated C++ (`work/generated/`), or binaries linked with generated game code.
- **Always run `py build.py chain check-all`** (legal check, C++, Python and server tests) before committing.
- **PRIVATE builds** (`build/private/`) contain game data or code made from it: never publish, upload or share them. Run `build.py check legal <path>` on anything before it is uploaded.
- **Preserve upstream copyright and license headers** in every adapted file. Keep [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) up to date.
- **Clean-room MIT boundary for upstream sharing:** Original *Work Time Fun* tools and documentation (`tools/iso_extract.py`, `tools/rpk_extract.py`, `src/host/hell2k_hle.cpp`, `docs/LEARNINGS.md`) are kept clean-room MIT so they can be shared upstream with `sp00nznet/wtf-psp-recomp`.
- **Language:** Use **English** for all repository files (docs, comments, README, scripts, commit messages).

## 2. Native Cross-Platform Toolchain (Zero WSL2)
- All orchestration lives in stdlib-only Python 3 ([build.py](build.py)) + CMake (`CMakePresets.json`) + Ninja.
- Commands are `build.py <category> <command>`. Workflows call the same commands: change both together, with [BUILDING.md](BUILDING.md).
- Never require WSL2 or Bash scripts. Every command must work natively on Windows, macOS, and Linux.

## 3. Living Knowledge Base
- Read [docs/LEARNINGS.md](docs/LEARNINGS.md) at the start of every session before investigating addresses, imports, or build issues.
- Record every confirmed address, HLE finding, trap, or architecture decision in [docs/LEARNINGS.md](docs/LEARNINGS.md) in the same commit that discovered it.

## 4. Reference Repositories (`.references/`)
- `.references/` is gitignored and **strictly read-only**: never modify, format, directly import from, or commit anything inside it.
- Consult `.references/NOTES.md` first before designing architectures, HLEs, backends, or CI from scratch.
- Adapt patterns cleanly to `hell2k`'s conventions; never blindly copy.

## 5. Testing & Incremental Commits
- Write unit/regression tests alongside every new module (`tests/test_*.py` for Python tools, `tests/test_host.cpp` for C++ host/HLE/interpreter).
- Make focused, verified commits using Conventional Commits (`feat(...): ...`, `fix(...): ...`, `docs(...): ...`).

## 6. Versioning Policy (`VERSION`)
- **Single source of truth:** Root [`VERSION`](VERSION) (`MAJOR.MINOR.PATCH`, optional `-prerelease` suffix) drives CMake (`HELL2K_VERSION`), Android (`versionName` / `versionCode`), runtime UI/diagnostics, and release tag validation.
- **Minor bump (`0.X.0`):** Every feature branch merged into `master`/`main` MUST increment the **minor** version and reset `patch` to `0`.
- **Patch bump (`0.X.Y`):** Small fixes and bugfixes increment only the **patch** version.
- **Major bump (`X.0.0`):** Only the repository owner increments the **major** version manually — agents must NEVER bump `MAJOR`.
- **Release tags:** Any `v*` release tag must match `v$(cat VERSION)` (enforced by `.github/workflows/release.yml`).
