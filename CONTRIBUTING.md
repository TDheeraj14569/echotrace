# Contributing to EchoTrace

Thank you for contributing to EchoTrace. This guide documents local build workflows, testing standards, and extension points.

---

## 1. Local Development Setup

### Requirements
- **C++:** CMake `>= 3.21`, Ninja (or Visual Studio 2022 / Make), and GCC `>= 13` / Clang `>= 16` / MSVC supporting C++20.
- **Node.js:** Node `>= 22` (tested on Node `22` and `24`) and `npm`.

All C/C++ dependencies live under `third_party/` (see `third_party/MANIFEST.json`), so CMake builds run completely offline once cloned.

### Build & Test Commands

```bash
# C++20 Debug build + full CTest suite (unit, integration, adversarial, CLI)
cmake --preset debug
cmake --build --preset debug --parallel
ctest --preset debug --output-on-failure

# C++20 Release build & benchmark
cmake --preset release
cmake --build --preset release --parallel
./build/release/bin/echotrace benchmark --files 60 --lines 60 --seed 42
```

On Windows PowerShell:
```powershell
.\build.ps1 tests    # Configure/build Debug and execute all CTest targets
.\build.ps1 cli      # Build Release echotrace.exe
.\build.ps1 bench    # Build and run Release benchmark harness
.\build.ps1 clean    # Clean generated build/ artifacts
```

Backend & Frontend verification:
```bash
cd web/backend && npm ci && npm test
cd ../frontend && npm ci && npm run typecheck && npm test && npm run build
```

---

## 2. Engineering & Verification Standards

- **C++ Warning & Sanitizers:** All C++ code compiles warning-free under `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wnon-virtual-dtor -Wold-style-cast -Wcast-align` (or `/W4 /permissive-` on MSVC). Linux CI additionally validates the `sanitizer` preset with Clang (`CC=clang CXX=clang++`, `-fsanitize=address,undefined`), tests Node `22` and `24` against the Release binary, and verifies the multi-stage Docker build + authenticated runtime smoke test alongside Windows MSVC Debug/Release CI (note macOS presets support local builds without a hosted macOS CI runner).
- **Deterministic Outputs:** Scoring, region reconstruction, clustering, and seeded benchmarks must remain deterministic under fixed seeds (`Threads::Threads` multi-threaded runs must produce identical similarity scores and canonical match ordering compared to 1-thread runs).
- **No Unwired Logic:** Every new CLI flag, parser capability, or backend endpoint requires end-to-end tests exercising the real integrated pipeline (`tests/evaluation/test_independent_eval.cpp` provides independent ground-truth validation separate from synthetic benchmarks).

---

## 3. Adding a New Language Adapter

1. Vendor the pinned Tree-sitter grammar commit under `third_party/` and register its isolated static library target in `cmake/ThirdParty.cmake` + commit/SHA-256 metadata in `third_party/MANIFEST.json` and `THIRD_PARTY_NOTICES.md`.
2. Add the language enum & extension mappings in `include/echotrace/core/language.hpp` and `src/core/language.cpp`.
3. Implement `LanguageAdapter` under `src/languages/<lang>_adapter.cpp` (token extraction, canonical AST emission, function/method extraction) and register it in `src/languages/adapter_registry.cpp`.
4. Add extension entries to `web/backend/src/validation.js` and `web/frontend/src/utils/format.ts`.
5. Add unit, adversarial (malformed/Unicode syntax), and cross-language exclusion tests under `tests/`.
