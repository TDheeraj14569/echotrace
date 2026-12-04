# EchoTrace

**Explainable Code-Clone Detection and Provenance Analysis Platform**

EchoTrace is a deterministic static-analysis platform written in C++20 with vendored Tree-sitter parsers, an Express + SQLite backend service, and a React + TypeScript investigation workbench. It identifies identical, renamed, and structurally modified source code across multi-file submissions, subtracts instructor starter templates, reconstructs verified matching source regions, extracts function-level clones, and builds a clusterable similarity relationship graph.

> **Analytical Scope:** EchoTrace reports deterministic lexical, AST, and graph similarities. Similarity scores identify candidate shared code regions to assist human inspection and **do not establish plagiarism, authorship, or copying direction**. EchoTrace supports Type 1, Type 2, and Type 3 syntactic/structural clone detection (not Type 4 semantic-only equivalence).

---

## Key Capabilities

- **Real Tree-sitter AST Parsing (7 Languages):**
  - **C** (`.c`), **C++** (`.cpp`, `.cc`, `.cxx`, `.hpp`, `.hh`, `.hxx`), **Headers** (`.h`, configurable via `--header-language c|cpp`, defaulting to C)
  - **Python** (`.py`, `.pyw`)
  - **Java** (`.java`)
  - **JavaScript** (`.js`, `.jsx`)
  - **TypeScript** (`.ts`, `.tsx`)
  - Cross-language pairs are excluded from matching by default. Files with syntax recovery errors are flagged with `incomplete` parse status and diagnostics rather than crashing or silently masquerading as clean parses.
- **Dual-Channel Scoring & Normalization:**
  - **Token channel:** identifier/literal canonical normalization + redundant-parenthesis suppression (`--no-normalize` to inspect literal comparison).
  - **Canonical AST channel:** Tree-sitter preorder traversal over structural syntax nodes + parenthesized redundancy unwrapping.
  - **Scoring modes:** `--similarity token | ast | hybrid` (configurable weights `--weights W_TOK,W_AST`), combining set Jaccard and IDF-weighted Jaccard overlap.
- **64-bit Winnowing + Inverted Fingerprint Index:**
  - Dual 64-bit rolling hashes (Mersenne prime $2^{61}-1$ + $2^{64}$ + SplitMix64 finalizer).
  - `--mode indexed` candidate retrieval alongside `--mode exhaustive` exact reference mode.
- **Baseline / Starter Code Suppression (`--baseline` / web baseline dropzone):**
  - Parses starter/template files per language and removes matching token and AST fingerprints before pairwise scoring.
- **Explainable Matched-Region Reconstruction & Function Matching:**
  - Anchors shared fingerprints, verifies exact tokens, extends bidirectionally, merges bounded gaps (`<= 4` token gaps), computes directional source coverage (`coverage_a`, `coverage_b`), classifies Type 1 / Type 2 / Type 3 pairs, and matches individual extracted AST functions/methods.
- **Clone Relationship Graph:**
  - Builds undirected similarity graphs with connected components, greedy modularity clustering, degree/weighted centrality, isolated-node tracking, and interactive Cytoscape.js visualization.
- **Standalone CLI & Full Web Platform:**
  - CLI outputs Text, CSV, Schema `2.0.0` JSON, and XSS-escaped self-contained HTML reports (`--format text|csv|json|html`), plus reproducible synthetic benchmarking (`echotrace benchmark`).
  - Express + SQLite backend with WAL persistence, non-destructive corruption checks, bounded analysis worker queue, child-process cancellation, collision-safe `fileId` storage, security headers (`helmet`), strict path-traversal guards, and optional `ECHOTRACE_API_KEY`.
  - React + TypeScript frontend featuring multi-file/folder workspace upload, baseline template upload, live status polling with cancel support, virtualized all-files Similarity Matrix, UTF-8 byte-accurate Side-by-Side Source Compare with region navigator, Cytoscape.js Graph inspector, History, and interactive Benchmark Lab.

---

## Quick Start

### Prerequisites

- C++20 compiler: GCC 13+ / Clang 16+ / MSVC 19.3x+
- CMake >= 3.21 and Ninja (or Visual Studio / Make)
- Node.js >= 20 (tested on Node 22 and Node 24)

All C/C++ third-party dependencies (`tree-sitter` + 7 grammar packages + `nlohmann/json`) are vendored under `third_party/` and require zero external C++ downloads.

### 1. Build and Test the C++20 Engine

#### Linux / macOS (CMake Presets)

```bash
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release --output-on-failure
```

#### Windows PowerShell (`build.ps1`)

```powershell
# Build Release CLI engine (build\release\bin\echotrace.exe)
.\build.ps1 cli

# Build Debug suite and run full CTest unit, integration, adversarial, and CLI checks
.\build.ps1 tests

# Build and run synthetic evaluation benchmark
.\build.ps1 bench
```

### 2. Run the Web Platform Locally

```bash
# Terminal 1: Express + SQLite backend (http://localhost:3001)
cd web/backend
npm ci
npm test
npm start

# Terminal 2: React + TypeScript frontend dev server (http://localhost:5173)
cd web/frontend
npm ci
npm run typecheck
npm test
npm run dev
```

When serving a built frontend directly from Express in production, build the frontend first (`cd web/frontend && npm run build`); Express automatically serves `web/frontend/dist` at `http://localhost:3001`.

### 3. Docker Deployment

```bash
docker compose up --build
```

Exposes the complete compiled engine, backend, SQLite store, and built frontend on port `3001` as a non-root container (`echotrace`) with persistent volumes for uploads and SQLite data.

---

## CLI Usage

```bash
# Analyze a directory using hybrid scoring and indexed search (JSON report)
echotrace analyze ./submissions --format json -o report.json

# Subtract starter template code before comparing submissions
echotrace analyze ./submissions --baseline ./starter_code --similarity hybrid --threshold 25 -o report.html --format html

# Compare two specific files exhaustively
echotrace compare student_a.py student_b.py --format text

# Force exhaustive search with custom k-gram and window parameters
echotrace analyze ./submissions --mode exhaustive -k 6 -w 4 --header-language cpp

# Run seeded synthetic ground-truth benchmark suite
echotrace benchmark --files 60 --lines 60 --seed 42 --similarity hybrid --format text

# Built-in quick verification checks
echotrace --version
echotrace --self-test
```

---

## HTTP API Summary

| Endpoint | Method | Purpose |
| :--- | :--- | :--- |
| `/api/health` | `GET` | Verifies SQLite connectivity, compiled `echotrace --version`, queue depth, and limits |
| `/api/upload` | `POST` | Multipart upload (`files`, optional `baselineFiles`, `filePaths`, `baselinePaths`, `config`) |
| `/api/analysis/:id/start` | `POST` | Validates `pending -> running` transition and enqueues analysis worker |
| `/api/analysis/:id/status` | `GET` | Live status (`pending \| running \| completed \| failed \| cancelled`), stage, summary |
| `/api/analysis/:id/cancel` | `POST` | Terminates active worker process / dequeues job and marks `cancelled` |
| `/api/results` | `GET` | Paginated job history list with summary stats (`?limit=&offset=&status=`) |
| `/api/results/:id` | `GET` | Full Schema `2.0.0` result payload enriched with collision-safe `fileId` links |
| `/api/results/:id/graph` | `GET` | Relationship graph nodes, edges, clusters, centrality, and modularity summary |
| `/api/results/:id/files/:fileId` | `GET` | Path-traversal-guarded source file retrieval for side-by-side comparison |
| `/api/results/:id/export` | `GET` | Downloads report (`?format=json\|csv\|html\|text`) |
| `/api/results/:id` | `DELETE` | Cancels if active, removes SQLite job/files rows, deletes upload directory |
| `/api/benchmark` | `GET` / `POST` | Lists saved benchmarks or runs `echotrace benchmark` synchronously |

---

## Repository Structure

```text
echotrace/
├── CMakeLists.txt & CMakePresets.json   # C++20 build system, strict warnings, CTest targets
├── cmake/ThirdParty.cmake               # Isolated static compilation of vendored grammars
├── third_party/                         # Pinned Tree-sitter core, 7 grammars, nlohmann/json
├── include/echotrace/                   # Public C++20 headers (core, parsing, fingerprint, analysis, graph, reporting)
├── src/                                 # C++20 implementation, 7 language adapters, CLI (`src/cli/main.cpp`)
├── tests/                               # Unit, integration, and adversarial C++ test suites
├── benchmarks/benchmark.cpp             # Standalone Release benchmark harness
├── web/backend/                         # Express 4 API + better-sqlite3 persistence + engine worker
├── web/frontend/                        # React 18 + TypeScript + Cytoscape.js workbench
├── .github/workflows/ci.yml             # Multi-platform CI (Ubuntu Debug/Release/Sanitizer, Windows MSVC, Node tests)
├── Dockerfile & docker-compose.yml      # Multi-stage production container & persistent volumes
├── DESIGN.md                            # Algorithms, architecture, data structures, and tradeoffs
├── BENCHMARKS.md                        # Observed empirical benchmark results and methodology
├── SECURITY.md                          # Security controls, threat model, and API auth configuration
├── CONTRIBUTING.md                      # Developer setup, code standards, and adapter extension guide
└── THIRD_PARTY_NOTICES.md               # Attribution and immutable commits for all vendored & npm deps
```

---

## Snapshot of Verified Synthetic Benchmark Results (`echotrace benchmark`)

Measured on Windows `x86_64` Release binary (`v2.0.0`, `seed=42`, `threshold=35.00%`, `mode=hybrid`):

| Corpus Files | Tokens | Precision | Recall | F1 | Exhaustive (1t) | Indexed (1t) | Indexed (16t) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 20 (`lines=40`) | 2,184 | 100.00% | 100.00% | 100.00% | 0.55 ms | 0.64 ms | 4.24 ms |
| 40 (`lines=60`) | 4,651 | 100.00% | 100.00% | 100.00% | 2.03 ms | 2.86 ms | 5.17 ms |
| 60 (`lines=60`) | 5,549 | 100.00% | 100.00% | 100.00% | 3.79 ms | 4.96 ms | 6.37 ms |
| 100 (`lines=80`) | 7,708 | 100.00% | 100.00% | 100.00% | 7.68 ms | 7.53 ms | 9.56 ms |
| 200 (`lines=100`) | 27,771 | 46.15%* | 100.00% | 63.16% | 73.55 ms | 74.77 ms | 47.48 ms |

*At 200 files, the benchmark corpus includes multi-function Steiner-triple negative combinations where minor weighted overlap slightly crosses the 35% threshold (42 of 3,199 negative pairs, 1.31% false-positive rate). See [BENCHMARKS.md](BENCHMARKS.md) for full details.*

---

## License

MIT License — see [LICENSE](LICENSE).
