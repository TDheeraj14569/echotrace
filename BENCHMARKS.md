# EchoTrace Benchmarks & Evaluation (`v2.0.0`)

All figures on this page are measured directly from the compiled **Release** C++20 binary (`echotrace.exe` / `echotrace_bench.exe`) using the deterministic benchmark suite (`src/analysis/benchmark.cpp`). No numbers are synthetic placeholders or extrapolated across configurations.

---

## Test Environment

- **CPU / Hardware Concurrency:** Windows `x86_64` (16 logical hardware threads reported by `std::thread::hardware_concurrency()`)
- **Compiler & Flags:** MinGW GCC 16.1.0 (`CMAKE_BUILD_TYPE=Release`, `-O3 -DNDEBUG`, C++20, static linking `-static`)
- **Parser Engine:** Vendored Tree-sitter `0.27.2` with 7 static language grammars (C, C++, Python, Java, JavaScript, TypeScript/TSX)
- **Scoring Configuration:** `similarity=hybrid` (`0.5 * token + 0.5 * ast`), `k=5`, `window=4`, `threshold=35.00%`, `seed=42`

---

## Reproducible Commands

```bash
# Release CLI benchmark (customizable parameters)
./build/release/bin/echotrace benchmark --files 40 --lines 60 --seed 42 --threshold 35 --similarity hybrid --format text
./build/release/bin/echotrace benchmark --files 60 --lines 60 --seed 42 --threshold 35 --similarity hybrid --format json
./build/release/bin/echotrace benchmark --files 100 --lines 80 --seed 42 --threshold 35 --similarity hybrid --format text
./build/release/bin/echotrace benchmark --files 200 --lines 100 --seed 42 --threshold 35 --similarity hybrid --format text

# Standalone benchmark runner binary (default: 60 files, 60 lines/file, seed=42)
./build/release/bin/echotrace_bench
```

Or on Windows PowerShell:

```powershell
.\build.ps1 bench
```

---

## 1. Synthetic Labeled Detection Quality

Each synthetic corpus splits equally across all 6 supported languages (`C++`, `C`, `Python`, `Java`, `JavaScript`, `TypeScript`), generating positive clone clusters under controlled transformations (Type 1 formatting/comments, Type 2 identifier renaming & literal changes, Type 3 inserted/deleted statements, modified expressions, reordered functions) alongside cross-language negative pairs and unrelated same-language programs (19 orthogonal domain idioms; cyclic Steiner Triple System $\text{STS}(19)$ combinations for corpora exceeding 19 negative files per language).

| Corpus Size | Corpus Bytes | Tokens | AST Symbols | TP | FP | TN | FN | Precision | Recall | F1 | Negative Avg Sim |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 20 files (`lines=40`) | 7,632 B | 2,184 | 2,925 | 6 | 0 | 19 | 0 | 100.00% | 100.00% | 100.00% | 3.13% |
| 40 files (`lines=60`) | 16,315 B | 4,651 | 6,180 | 36 | 0 | 84 | 0 | 100.00% | 100.00% | 100.00% | 3.84% |
| 60 files (`lines=60`) | 18,961 B | 5,549 | 7,331 | 36 | 0 | 234 | 0 | 100.00% | 100.00% | 100.00% | 2.59% |
| 100 files (`lines=80`) | 25,447 B | 7,708 | 10,090 | 36 | 0 | 754 | 0 | 100.00% | 100.00% | 100.00% | 4.11% |
| 200 files (`lines=100`) | 85,824 B | 27,771 | 36,472 | 36 | 42 | 3,157 | 0 | 46.15% | 100.00% | 63.16% | 12.53% |

### Per-Category Detection Breakdown (`files=60, lines=60, seed=42`)

| Category | Detected / Total | Detection Rate | Average Similarity |
| :--- | :--- | :--- | :--- |
| `formatting_comments` (Type 1) | 3 / 3 | 100.00% | 100.00% |
| `renamed_identifiers` (Type 2) | 4 / 4 | 100.00% | 96.29% |
| `literal_changes` (Type 2) | 5 / 5 | 100.00% | 92.32% |
| `reordered_functions` (Type 3) | 6 / 6 | 100.00% | 95.42% |
| `deleted_statements` (Type 3) | 6 / 6 | 100.00% | 84.07% |
| `modified_expressions` (Type 3) | 6 / 6 | 100.00% | 78.96% |
| `inserted_statements` (Type 3) | 6 / 6 | 100.00% | 74.88% |
| `unrelated_negative` (False Positive Rate) | 0 / 234 | 0.00% | 2.59% |

---

## 2. Pipeline Stage Timings & Indexed vs. Exhaustive Scaling

| Files | Run Mode | Indexing (ms) | Comparison (ms) | Fragments (ms) | Graph (ms) | Total (ms) | Evaluated / Pruned Pairs |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 20 | Exhaustive (1 thread) | 0.00 | 0.06 | 0.32 | 0.05 | **0.55** | 25 / 0 |
| 20 | Indexed (1 thread) | 0.19 | 0.04 | 0.26 | 0.03 | **0.64** | 19 / 6 |
| 20 | Indexed (16 threads) | 0.17 | 2.12 | 1.72 | 0.05 | **4.24** | 19 / 6 |
| 40 | Exhaustive (1 thread) | 0.00 | 0.24 | 1.42 | 0.12 | **2.03** | 120 / 0 |
| 40 | Indexed (1 thread) | 0.45 | 0.21 | 1.70 | 0.26 | **2.86** | 105 / 15 |
| 40 | Indexed (16 threads) | 0.43 | 1.71 | 2.62 | 0.16 | **5.17** | 105 / 15 |
| 60 | Exhaustive (1 thread) | 0.00 | 0.55 | 2.34 | 0.32 | **3.79** | 270 / 0 |
| 60 | Indexed (1 thread) | 0.68 | 0.37 | 3.18 | 0.33 | **4.96** | 204 / 66 |
| 60 | Indexed (16 threads) | 0.64 | 1.86 | 3.24 | 0.29 | **6.37** | 204 / 66 |
| 100 | Exhaustive (1 thread) | 0.00 | 1.25 | 4.67 | 0.87 | **7.68** | 790 / 0 |
| 100 | Indexed (1 thread) | 0.95 | 0.86 | 4.11 | 0.93 | **7.53** | 570 / 220 |
| 100 | Indexed (16 threads) | 1.00 | 1.61 | 5.57 | 0.72 | **9.56** | 570 / 220 |
| 200 | Exhaustive (1 thread) | 0.00 | 12.68 | 54.55 | 3.47 | **73.55** | 3,235 / 0 |
| 200 | Indexed (1 thread) | 4.40 | 12.83 | 52.39 | 2.92 | **74.77** | 3,228 / 7 |
| 200 | Indexed (16 threads) | 4.13 | 5.55 | 32.75 | 3.04 | **47.48** | 3,228 / 7 |

### Observations & Limitations

1. **Multithreading vs. Small Corpora:** For small corpora (`<= 100` files, sub-10ms total runtime), thread-pool wakeup and synchronization overhead (`~1.5–3 ms`) exceeds sequential compute time. Once comparison + matched-region reconstruction scales cleanly above `~100+` files (e.g., 200 files / 3,235 pairs), 16 threads accelerate execution (`47.48 ms` vs `73.55 ms` sequential). Setting `--threads 0` adapts workers to workload size automatically.
2. **Indexed Pruning Effectiveness:** On orthogonal submission corpora (`100` files), inverted fingerprint indexing pruned **220 of 790** same-language candidate pairs (`27.8%`) with **zero loss of recall (100.00%)**.
3. **Why Precision drops at 200 synthetic files:** When `files=200` produces ~29 negative files per language using 3-function combinations over 19 shared domain idioms (`STS(19)`), pairs sharing a longer idiom (e.g., modular exponentiation alongside short 2-line helpers) can exceed the `35%` similarity threshold (42 out of 3,199 negative pairs = `1.31%` false-positive rate).
4. **Correctness Reference:** `Exhaustive` and `Indexed` mode results agree cleanly on all pairs sharing $\ge 1$ fingerprint (tested explicitly in `tests/integration/`).
