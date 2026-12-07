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
  - Anchors shared token or AST fingerprints, verifies underlying tokens, extends bidirectionally, merges bounded proximate gaps (`max_token_gap = 6`, `max_diagonal_drift = 4`), reports directional source containment (`containment_a`, `containment_b`, `max_containment`) alongside Jaccard similarity, classifies Type 1 / Type 2 / Type 3 pairs, and matches individual extracted AST functions/methods.
- **Clone Relationship Graph:**
  - Builds undirected similarity graphs with connected components, greedy modularity clustering, degree/weighted centrality, isolated-node tracking, and interactive Cytoscape.js visualization.
- **Standalone CLI & Full Web Platform:**
  - CLI outputs Text, formula-safe CSV, Schema `2.0.0` JSON (`Z` UTC timestamps), and XSS-escaped self-contained HTML reports (`--format text|csv|json|html`), enforces `--max-file-bytes` (16 MiB default), and includes reproducible synthetic benchmarking (`echotrace benchmark`) plus an independent evaluation suite (`echotrace_eval_tests`).
  - Express + SQLite backend with WAL persistence, non-destructive corruption checks, `busboy` streaming disk uploads (live aggregate byte limit enforcement), `express-rate-limit` throttling, bounded analysis worker queue with startup queued-job recovery, `SIGTERM -> SIGKILL` process termination, canonical `realpath` confinement, and optional `ECHOTRACE_API_KEY`.
  - React + TypeScript frontend featuring multi-file/folder workspace upload (with upload-preserving start retries), baseline template upload, live status polling with cancel support, paginated all-files Similarity Matrix, UTF-8 byte-accurate Side-by-Side Source Compare with region navigator, Cytoscape.js Graph inspector, server-paginated History, and interactive Benchmark Lab.

---

## Quick Start

### Prerequisites

- C++20 compiler: GCC 13+ / Clang 16+ / MSVC 19.3x+
- CMake >= 3.21 and Ninja (or Visual Studio / Make)
- Node.js >= 22 (tested on Node 22 and Node 24)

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

# Explainable matched regions gap tuning & baseline subtraction
echotrace analyze ./submissions --baseline ./starter_code --similarity hybrid --threshold 25 -o report.html --format html

# Analyze collision-safe staged submissions via JSON manifest
echotrace analyze --manifest ./manifest.json --format json -o report.json

# Compare two specific files exhaustively
echotrace compare student_a.py student_b.py --format text

# Force exhaustive search with custom k-gram, window, and size limits
echotrace analyze ./submissions --mode exhaustive -k 6 -w 4 --header-language cpp --max-file-bytes 16777216

# Disable identifier/literal normalization for literal comparison
echotrace compare student_a.py student_b.py --no-normalize --format text

# Run seeded synthetic ground-truth benchmark suite
echotrace benchmark --files 60 --lines 60 --seed 42 --similarity hybrid --format text

# Built-in quick verification checks
echotrace --version
echotrace --self-test
```

CLI exit codes: `0` on success, `1` on runtime/I/O/analysis failure, `2` on invalid CLI arguments or bad numeric values (e.g. `NaN`, out-of-range thresholds).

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
| `/api/results/:id/compare` | `GET` | On-demand side-by-side pair comparison (`?lhsFileId=&rhsFileId=`) for `--top N` omitted pairs |
| `/api/results/:id/export` | `GET` | Downloads report (`?format=json\|csv\|html\|text`) |
| `/api/results/:id` | `DELETE` | Cancels if active, removes SQLite job/files rows, deletes upload directory |
| `/api/benchmark` | `GET` / `POST` | Lists saved benchmarks or runs `echotrace benchmark` synchronously |

---

## Backend Configuration & Environment Variables

| Variable | Default | Purpose |
| :--- | :--- | :--- |
| `HOST` | `127.0.0.1` | Bind host. Bare non-loopback binds reject startup without `ECHOTRACE_API_KEY` or `ECHOTRACE_ALLOW_UNAUTHENTICATED_BIND=true` (auto-handled on managed PaaS runtimes like Render alongside [`render.yaml`](render.yaml)). |
| `PORT` | `3001` | HTTP server listen port. |
| `ECHOTRACE_API_KEY` | *(empty)* | Single-tenant API key protecting all `/api/*` endpoints except `/api/health` (`X-API-Key` or `Bearer`). |
| `ECHOTRACE_ALLOW_UNAUTHENTICATED_BIND` | `false` | Must be `true` to bind a non-loopback `HOST` without `ECHOTRACE_API_KEY` on self-hosted hosts. |
| `ECHOTRACE_TRUST_PROXY` | `false` (`1` on PaaS) | Express `trust proxy` setting gating `X-Forwarded-Host` and proxy client IPs. |
| `CORS_ORIGIN` | localhost origins | Comma-separated allowed browser origins for CORS. |
| `ECHOTRACE_BIN` | auto-detected | Path to compiled `echotrace` binary (`build/release`, `build/debug`, or `/usr/local/bin/echotrace`). |
| `ECHOTRACE_DATA_DIR` | `web/backend/data` | SQLite database storage directory. |
| `ECHOTRACE_UPLOAD_DIR` | `web/backend/uploads` | Staged submission storage directory. |
| `ECHOTRACE_DB_PATH` | `<dataDir>/echotrace.sqlite` | Override SQLite database path. |
| `ECHOTRACE_STATIC_DIR` | `web/frontend/dist` | Pre-built React frontend bundle served by Express. |
| `ECHOTRACE_MAX_FILE_BYTES` / `_TOTAL_BYTES` | `2 MiB` / `25 MiB` | Per-file and live aggregate upload byte caps. |
| `ECHOTRACE_MAX_FILES` / `_BASELINE_FILES` | `500` / `50` | Maximum submission and starter files per job. |
| `ECHOTRACE_MAX_CONCURRENT` / `_QUEUED_JOBS` | `2` / `100` | Concurrent analysis subprocesses and queued backlog limit. |
| `ECHOTRACE_MAX_QUEUED_BENCHMARKS` | `5` | Maximum waiting benchmark requests before returning HTTP `503`. |
| `ECHOTRACE_ANALYSIS_TIMEOUT_MS` / `_BENCHMARK_TIMEOUT_MS` | `60000` / `60000` | Per-process watchdog timeout before `SIGTERM -> SIGKILL` escalation. |
| `ECHOTRACE_RETENTION_DAYS` / `_UPLOAD_EXPIRY_MINUTES` | `30` / `60` | Terminal job retention window and unstarted uploaded job expiry timeout. |
| `ECHOTRACE_RATE_LIMIT_WINDOW_MS` / `_MAX` | `60000` / `120` | Sliding rate-limit window on mutating API routes. |

---

## Repository Structure

```text
echotrace/
├── CMakeLists.txt & CMakePresets.json   # C++20 build system, strict warnings, CTest targets
├── Makefile & build.ps1                 # Developer build wrappers (Ninja/Make and PowerShell)
├── cmake/ThirdParty.cmake               # Isolated static compilation of vendored grammars
├── third_party/                         # Pinned Tree-sitter core, 7 grammars, nlohmann/json
├── include/echotrace/                   # Public C++20 headers (core, parsing, fingerprint, analysis, graph, reporting)
├── src/                                 # C++20 implementation, 7 language adapters, CLI (`src/cli/main.cpp`)
├── sample_files/                        # Sample C++ / starter inputs used by CLI smoke checks
├── tests/                               # Unit, adversarial, integration, and 6-language evaluation suites
├── benchmarks/benchmark.cpp             # Standalone Release benchmark harness
├── web/backend/                         # Express 4 API + better-sqlite3 persistence + engine worker
├── web/frontend/                        # React 18 + TypeScript + Cytoscape.js workbench
├── .github/workflows/ci.yml             # Ubuntu Debug/Release/Sanitizer, Windows MSVC, Node 22/24, Docker Smoke CI
├── Dockerfile, .dockerignore, compose   # Non-root multi-stage container & persistent volumes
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
| 20 (`lines=40`) | 2,163 | 100.00% | 100.00% | 100.00% | 0.77 ms | 1.48 ms | 4.08 ms |
| 40 (`lines=60`) | 4,621 | 100.00% | 100.00% | 100.00% | 2.47 ms | 4.61 ms | 5.44 ms |
| 60 (`lines=60`) | 5,534 | 100.00% | 100.00% | 100.00% | 3.81 ms | 4.10 ms | 7.20 ms |
| 100 (`lines=80`) | 7,548 | 100.00% | 100.00% | 100.00% | 8.24 ms | 10.74 ms | 11.60 ms |
| 200 (`lines=100`) | 27,918 | 60.00%* | 100.00% | 75.00% | 115.73 ms | 116.36 ms | 75.67 ms |

*At 200 files, the benchmark corpus scales to 72 true positive pairs (`100.00%` recall) and uses cyclic $\text{STS}(19)$ combinations across 19 domain idioms for negatives, where minor single-idiom overlap occasionally crosses 35% (`48` of `3,163` negative pairs = `1.52%` false-positive rate). See [BENCHMARKS.md](BENCHMARKS.md) for multi-seed variance and the 6-language independent evaluation suite.*

---

## License

MIT License — see [LICENSE](LICENSE).
