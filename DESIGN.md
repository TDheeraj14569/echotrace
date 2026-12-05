# EchoTrace Architecture & Design (`v2.0.0`)

EchoTrace separates deterministic analysis from orchestration and presentation across three decoupled layers:
1. **C++20 Analysis Engine & CLI (`include/echotrace/`, `src/`)** — zero dependency on Node.js or React; produces deterministic text, CSV, JSON (`schema_version: "2.0.0"`), and HTML reports.
2. **Express + SQLite Orchestration Service (`web/backend/`)** — manages file ingestion, collision-safe disk staging, strict SQLite job state transitions, concurrency-bounded CLI execution, and read/export endpoints.
3. **React + TypeScript Investigation Frontend (`web/frontend/`)** — visualizes similarity matrices, side-by-side matched source regions, AST function matches, and relationship clusters without re-implementing detection heuristics in the browser.

---

## 1. C++20 Engine Pipeline

### 1.1 Parsing & Language Adapters (`src/parsing/`, `src/languages/`)
- **Vendored Grammars:** Uses `tree-sitter` `v0.27.2` compiled as isolated static library targets (`cmake/ThirdParty.cmake`) for C, C++, Python, Java, JavaScript, TypeScript, and TSX (`tree-sitter-tsx`).
- **Header Disambiguation:** `.h` headers default to C (`HeaderLanguageDefault::C`) and can be switched explicitly to C++ via `--header-language cpp` or `--language`.
- **Syntax Error Transparency:** `ts_tree_root_node(tree)` diagnostics traverse `ERROR` and `MISSING` nodes (`ts_node_has_error`, `ts_node_is_missing`) to record line, column, UTF-8 byte offset, and byte length. Files with syntax errors are marked `parse_status = "incomplete"` rather than failing silently, and oversized files exceeding `--max-file-bytes` (`16 MiB` default) are flagged safely.
- **Canonical AST Extraction & Declarator Precedence:** `adapter_helpers.hpp` walks the concrete Tree-sitter syntax tree via `parse_borrowed` (zero-copy over the source buffer with shared `LineIndex` and compact interned `SymbolPool`), skips comment/noise trivia, unwraps grouping `parenthesized_expression` nodes while keeping declarator precedence distinct (`PTR_DECL`, `FN_DECL`, `PAREN_DECL` in C/C++, distinguishing `int (*fp)(int)` from `int *fp(int)`), and extracts concrete `FunctionSpan` units using token counts plus 128-bit lexeme digests.

### 1.2 Normalization & Fingerprinting (`src/normalization/`, `src/fingerprint/`)
- **Lexical Normalization:** Maps user identifiers to a canonical symbol (`ID`) and numeric/string/char literals to literal class tags (`NUM`, `STR`, `CHR`), while preserving language keywords (`for`, `while`, `if`, `switch`, `return`, `class`, `def`), structural operators, and types. Passing `--no-normalize` preserves raw lexemes through tokenization and hashing.
- **Redundant Parenthesis Suppression:** `normalization::keep_mask` optionally removes redundant grouping parens cleanly while keeping exact original UTF-8 byte offsets per kept token (`Token` compact interned struct).
- **64-bit Dual Rolling Hash + Winnowing:**
  - `hash.cpp` combines a Mersenne-prime rolling polynomial hash ($2^{61}-1$) and an odd-base 64-bit mixing hash finalized via SplitMix64 (`combine_64_mix`), avoiding 32-bit birthday collisions on large multi-file batches.
  - `winnow.cpp` stores unique hashes in contiguous `SortedHashSet` buffers and shared copy-on-write (`std::shared_ptr<FingerprintResult>`) structures, selecting rightmost minimum hashes inside each sliding window of size `w` over `k`-gram hashes. Short token sequences ($0 < \text{len} < k$) fall back deterministically to a whole-sequence digest (`evidence_status = "insufficient_evidence"`).

### 1.3 Baseline / Starter Code Suppression (`src/analysis/baseline.cpp`)
- Instructor templates supplied via `--baseline` (or web `baselineFiles`) are parsed per language using identical `(k, w, ast_k, ast_window, normalization)` and shared `kAstDomainTag` settings.
- Extracted token and AST fingerprint hashes are recorded in language-partitioned `BaselineCorpus` sets (`token_hashes_by_lang`, `ast_hashes_by_lang`).
- Submission documents share unaltered CoW fingerprint handles by default and copy-on-write subtract matching baseline hashes *per language* into `effective_token_fp` / `effective_ast_fp` (suppressing both file-level and function-level starter matches).

### 1.4 Scoring, Indexing, & Directional Containment (`src/similarity/`)
- **Inverse Document Frequency (IDF):** Corpus document frequency computes $\text{idf}(h) = \ln(1 + \frac{N}{1 + \text{df}(h)})$ per language across both token and AST channels.
- **Channel Metrics & Directional Containment:**
  - `token_similarity` and `ast_similarity`: set Jaccard overlaps over effective token/AST fingerprints (`0..100%`).
  - `containment_a`, `containment_b`, and `max_containment`: directional subset containment measuring partial helper/library inclusion even when asymmetric file sizes depress symmetric Jaccard.
  - `weighted_similarity`: IDF-weighted overlap across effective fingerprints.
  - `hybrid_similarity`: combines normalized channels only across active (`weight > 0` and sufficient-evidence) channels (`compute_hybrid_score`).
- **Empty & Insufficient-Evidence Semantics:** Files without minimum fingerprint evidence (`evidence_status = "insufficient_evidence"`) never inflate similarity to `100%`; two empty/zero-fingerprint files yield `0.00%`.
- **Indexed Search & Boilerplate Pruning:** `--mode exhaustive` evaluates every same-language pair; `--mode indexed` builds an inverted map using packed `uint64_t` pair sorting, prunes ubiquitous boilerplate hashes when a corpus exceeds `100` files (`df > 0.75 * N`) with an explicit warning, and evaluates pairs deterministically before `--top N` truncation.

### 1.5 Matched-Region Reconstruction, Function Matching, & Clone Classification
- `fragments.cpp` matches shared token seeds (and falls back to AST-channel sequences with `evidence_channel = "ast"` when token evidence is empty), extends bidirectionally, merges proximate regions bounded by `max_token_gap = 6` and `max_diagonal_drift = 4`, and emits exact UTF-8 source byte offsets (`a_offset`, `a_length`, `b_offset`, `b_length`).
- `function_matcher.cpp` accelerates cross-function comparisons via a per-function fingerprint inverted index (`na * nb > 4096`) and caps emitted function pairs per file pair (`max_matches_per_pair = 256`).
- `clone_classifier.cpp` guards classification with minimum shared fingerprint/region-length support to resist single-seed false escalations (`Type 1` / `Type 2` / `Type 3`; explicitly omitting semantic-only `Type 4`).

### 1.6 Relationship Graph & Clustering (`src/graph/graph.cpp`)
- Constructs the full undirected weighted similarity graph BEFORE `--top N` match truncation so clustering and centrality reflect the complete corpus above threshold (`isolated: true` preserved for zero-edge or cross-language singletons).
- Computes connected components (`component_id`), deterministic greedy modularity maximization clusters (`cluster_id`, overall graph `modularity`, cluster `density`), per-node `degree`, `degree_centrality`, `weighted_degree`, and `normalized_weighted_degree`.

---

## 2. Backend Architecture (`web/backend/`)

- **SQLite Schema (`src/database/sqlite.js`):**
  - Enforces `PRAGMA journal_mode = WAL`, `PRAGMA foreign_keys = ON`, and `PRAGMA busy_timeout = 5000`.
  - Runs `PRAGMA quick_check` on open (refusing to wipe corrupted DBs), initializes job stages at `'uploaded'`, transitions cleanly `'uploaded' -> 'queued' -> 'running'`, recovers interrupted `running` jobs as failed and re-enqueues interrupted `queued` jobs on startup, and runs periodic retention cleanup (`ECHOTRACE_JOB_RETENTION_DAYS`).
  - Schema tables: `schema_migrations`, `jobs` (`pending -> running -> completed | failed | cancelled`), `job_files` (`ON DELETE CASCADE`, unique `(job_id, role, display_path)`), and `benchmarks`.
- **Streaming Disk Ingestion (`src/routes/upload.js`):**
  - Uses `busboy` to stream uploaded source and baseline files directly to per-job disk storage while enforcing per-file (`2 MiB`), live aggregate request (`25 MiB`), and file-count limits in flight, validates extension allowlists and relative paths, disambiguates duplicates (`main (2).cpp`), computes streaming SHA-256 checksums, writes `<fileId><ext>`, and awaits stream closures before rolling back temporary directories on error.
- **Process Orchestration (`src/services/engine.js`):**
  - Generates per-job `manifest.json` and launches `echotrace` via `child_process.spawn(bin, argArray, { shell: false, stdio: ['ignore', 'ignore', 'pipe'] })` under `maxConcurrentAnalyses` queue bounds, a shared `terminateChild` helper (`SIGTERM -> SIGKILL` checking actual exit state), a bounded `/api/benchmark` semaphore, strict Schema `2.0.0` validation, and in-process `renderReportFromJson` exports (`json`, formula-safe `csv`, XSS-escaped `html`, `text`).

---

## 3. Frontend Architecture (`web/frontend/`)

- **Design System (`src/styles/theme.css`):** Deep OLED dark mode (`#0a0a0a` canvas, `#111111` cards, `#58a6ff` azure & `#8b5cf6` violet accents) and crisp light mode (`#f8fafc` / `#ffffff`), monospace tabular numerals, and zero external font requests.
- **UTF-8 Byte-Offset Accuracy (`src/utils/utf8.ts`):** Converts C++ engine UTF-8 byte offsets (`[offset, offset + length)`) cleanly into JavaScript UTF-16 code unit indices (`buildByteToUtf16Table`), guaranteeing zero highlight drift across UTF-8 BOM headers, multi-byte diacritics, CJK text, and 4-byte emoji surrogate pairs.
- **Core Views:**
  - `WorkspacePage`: drag-and-drop / folder upload for submissions and starter baseline templates, duplicate path disambiguation across drops, upload-preserving `Retry Start Analysis` on queue errors, and full engine parameters.
  - `ResultsPage`: live polling (`1000 ms`, transient error tolerance), active job cancellation, summary cards with containment metrics, evidence/parse warning badges, multi-format export (`HTML`, `JSON`, `CSV`, `Text`) with error handling, filtered Ranked Pairs, `SimilarityMatrix` (paginated across all files with cross-language, `<threshold%`, `Pruned`, and insufficient-evidence annotations), `RelationshipGraph` (Cytoscape.js interactive canvas with strict intra-cluster edge filtering, light/dark styling, centrality inspector, and accessible table), AST `FunctionMatches`, and per-file diagnostics.
  - `SourceCompare`: side-by-side line-numbered panes with synchronized matched-region Prev/Next navigation, per-region metadata, matched functions, and parse diagnostics.
  - `HistoryPage` & `BenchmarkPage`: server-paginated job history (`limit`, `offset`, `status`) and interactive execution/tracking of seeded `echotrace benchmark` evaluations.
