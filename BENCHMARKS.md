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

Each synthetic corpus splits equally across all 6 supported languages (`C++`, `C`, `Python`, `Java`, `JavaScript`, `TypeScript`), generating positive clone clusters under controlled transformations (Type 1 formatting/comments, Type 2 identifier renaming & literal changes, Type 3 inserted/deleted statements, modified expressions, reordered functions) alongside cross-language negative pairs and unrelated same-language programs (19 orthogonal domain idioms; cyclic Steiner Triple System $\text{STS}(19)$ base blocks $\{0,1,4\}, \{0,2,9\}, \{0,5,11\} \pmod{19}$ followed by deterministically shuffled unique triples for corpora exceeding 19 negative files per language).

| Corpus Size | Corpus Bytes | Tokens | AST Symbols | TP | FP | TN | FN | Precision | Recall | F1 | Negative Avg Sim |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 20 files (`lines=40`) | 7,667 B | 2,163 | 2,999 | 6 | 0 | 19 | 0 | 100.00% | 100.00% | 100.00% | 4.40% |
| 40 files (`lines=60`) | 16,316 B | 4,621 | 6,410 | 36 | 0 | 84 | 0 | 100.00% | 100.00% | 100.00% | 3.83% |
| 60 files (`lines=60`) | 19,052 B | 5,534 | 7,645 | 36 | 0 | 234 | 0 | 100.00% | 100.00% | 100.00% | 3.84% |
| 100 files (`lines=80`) | 25,112 B | 7,548 | 10,421 | 36 | 0 | 754 | 0 | 100.00% | 100.00% | 100.00% | 4.29% |
| 200 files (`lines=100`) | 88,850 B | 27,918 | 38,458 | 72 | 48 | 3,115 | 0 | 60.00% | 100.00% | 75.00% | 11.83% |

### Per-Category Detection Breakdown (`files=60, lines=60, seed=42`)

| Category | Detected / Total | Detection Rate | Average Similarity |
| :--- | :--- | :--- | :--- |
| `formatting_comments` | 2 / 2 | 100.00% | 100.00% |
| `formatting_comments+renamed_identifiers` | 1 / 1 | 100.00% | 100.00% |
| `renamed_identifiers` | 2 / 2 | 100.00% | 100.00% |
| `literal_changes` | 2 / 2 | 100.00% | 100.00% |
| `literal_changes+renamed_identifiers` | 1 / 1 | 100.00% | 100.00% |
| `reordered_functions` | 3 / 3 | 100.00% | 96.17% |
| `renamed_identifiers+reordered_functions` | 1 / 1 | 100.00% | 95.89% |
| `formatting_comments+reordered_functions` | 2 / 2 | 100.00% | 94.25% |
| `deleted_statements+literal_changes` | 1 / 1 | 100.00% | 91.75% |
| `deleted_statements+reordered_functions` | 1 / 1 | 100.00% | 90.58% |
| `deleted_statements` | 3 / 3 | 100.00% | 87.73% |
| `inserted_statements+literal_changes` | 2 / 2 | 100.00% | 85.71% |
| `inserted_statements+renamed_identifiers` | 1 / 1 | 100.00% | 85.71% |
| `inserted_statements` | 3 / 3 | 100.00% | 83.59% |
| `modified_expressions` | 3 / 3 | 100.00% | 80.18% |
| `formatting_comments+modified_expressions` | 1 / 1 | 100.00% | 78.32% |
| `modified_expressions+reordered_functions` | 2 / 2 | 100.00% | 77.92% |
| `deleted_statements+modified_expressions` | 2 / 2 | 100.00% | 76.24% |
| `deleted_statements+inserted_statements` | 2 / 2 | 100.00% | 71.51% |
| `inserted_statements+modified_expressions` | 1 / 1 | 100.00% | 64.02% |
| `unrelated_negative` (False Positive Rate) | 0 / 234 | 0.00% | 3.84% |

### Multi-Seed Variance (`seeds 7, 42, 99`, `lines=60`)

| Corpus Size | Seed 7 (F1 / FP) | Seed 42 (F1 / FP) | Seed 99 (F1 / FP) | Indexed Total Time Spread (1t) | Indexed Total Time Spread (16t) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 60 files | 100.00% / 0 FP | 100.00% / 0 FP | 100.00% / 0 FP | 4.10 – 6.40 ms | 6.71 – 7.20 ms |
| 200 files | 73.85% / 51 FP | 75.00% / 48 FP | 78.26% / 40 FP | 92.93 – 113.58 ms | 65.80 – 86.25 ms |

---

## 2. Pipeline Stage Timings & Indexed vs. Exhaustive Scaling (`seed=42`)

| Files | Run Mode | Indexing (ms) | Comparison (ms) | Fragments (ms) | Graph (ms) | Total (ms) | Evaluated / Pruned Pairs |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 20 | Exhaustive (1 thread) | 0.00 | 0.11 | 0.36 | 0.04 | **0.77** | 25 / 0 |
| 20 | Indexed (1 thread) | 0.57 | 0.09 | 0.43 | 0.04 | **1.48** | 21 / 4 |
| 20 | Indexed (16 threads) | 0.30 | 2.14 | 1.31 | 0.05 | **4.08** | 21 / 4 |
| 40 | Exhaustive (1 thread) | 0.00 | 0.38 | 1.59 | 0.11 | **2.47** | 120 / 0 |
| 40 | Indexed (1 thread) | 0.58 | 0.33 | 3.24 | 0.13 | **4.61** | 103 / 17 |
| 40 | Indexed (16 threads) | 0.78 | 1.62 | 2.58 | 0.13 | **5.44** | 103 / 17 |
| 60 | Exhaustive (1 thread) | 0.00 | 0.72 | 2.40 | 0.20 | **3.81** | 270 / 0 |
| 60 | Indexed (1 thread) | 0.75 | 0.51 | 2.22 | 0.20 | **4.10** | 202 / 68 |
| 60 | Indexed (16 threads) | 0.69 | 2.02 | 3.70 | 0.21 | **7.20** | 202 / 68 |
| 100 | Exhaustive (1 thread) | 0.00 | 1.93 | 4.99 | 0.61 | **8.24** | 790 / 0 |
| 100 | Indexed (1 thread) | 1.10 | 1.91 | 6.47 | 0.60 | **10.74** | 597 / 193 |
| 100 | Indexed (16 threads) | 0.99 | 2.57 | 6.62 | 0.78 | **11.60** | 597 / 193 |
| 200 | Exhaustive (1 thread) | 0.01 | 15.47 | 94.11 | 4.66 | **115.73** | 3,235 / 0 |
| 200 | Indexed (1 thread) | 8.86 | 15.03 | 87.81 | 3.40 | **116.36** | 3,233 / 2 |
| 200 | Indexed (16 threads) | 7.68 | 17.82 | 44.36 | 4.20 | **75.67** | 3,233 / 2 |

*Scale sanity check (`echotrace analyze`, `seed`-independent synthetic files, `--threshold 70 --top 50`): `300` identical boilerplate files (`44,850` matching pairs) completed in `648.3 ms`, and `2,500` normalized matching C++ files (`3,123,750` matching pairs) completed in `32,413.2 ms`.*

---

## 3. Independent Handcrafted Evaluation Corpus (`echotrace_eval_tests`)

Separately from `src/analysis/benchmark.cpp`, `tests/evaluation/test_independent_eval.cpp` evaluates a handcrafted multi-language corpus across **all 6 languages (`C++`, `Python`, `JavaScript`, `Java`, `C`, `TypeScript`/`TSX`)** containing 6 independent clone groups, `>= 18` hard same-language negative programs (distinct loops/recursion/branching/domain idioms), and threshold sensitivity assertions (`25%`, `35%`, `50%`). Direct CTest execution (`echotrace_eval_tests`) passed (`1/1` passed, `0` failed).

---

## 4. Observations & Limitations

1. **Multithreading vs. Small Corpora:** For small corpora (`<= 100` files, sub-15 ms total runtime), thread-pool wakeup and synchronization overhead (`~1.5–3 ms`) exceeds sequential compute time. Once comparison + matched-region reconstruction scales to larger workloads (`200` files / 3,235 pairs), 16 threads accelerate total execution (`75.67 ms` vs `116.36 ms` sequential at `lines=100`). Setting `--threads 0` adapts workers to workload size.
2. **Indexed Pruning & Recall Preservation:** On orthogonal submission corpora (`100` files), inverted fingerprint indexing pruned **193 of 790** same-language candidate pairs (`24.4%`) with **100.00% recall** (`36 TP, 0 FP, 0 FN`), while keeping default `max_df_ratio = 0.0` so mass-copy clusters (`85/100` identical submissions) never lose recall silently.
3. **Why Precision drops at 200 synthetic files:** When `files=200` scales negative submissions past 19 per language via cyclic Steiner Triple System $\text{STS}(19)$ combinations over 19 domain idioms, a small fraction of pairs sharing one longer algorithmic idiom exceed the `35%` similarity threshold (`48` out of `3,163` negative pairs = `1.52%` false-positive rate).
4. **Correctness Reference:** `Exhaustive` and `Indexed` mode results agree cleanly on all pairs sharing $\ge 1$ fingerprint (verified across unit and integration tests).
