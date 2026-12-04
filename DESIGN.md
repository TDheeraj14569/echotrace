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
- **Syntax Error Transparency:** `ts_tree_root_node(tree)` diagnostics traverse `ERROR` and `MISSING` nodes (`ts_node_has_error`, `ts_node_is_missing`) to record line, column, UTF-8 byte offset, and byte length. Files with syntax errors are marked `parse_status = "incomplete"` rather than failing silently.
- **Canonical AST Extraction & Paren Unwrapping:** `adapter_helpers.hpp` walks the concrete Tree-sitter syntax tree, skips comment/noise trivia, unwraps pure grouping `parenthesized_expression` nodes (preserving operator precedence and operand order), retains structural node kinds and operator/delimiter tokens (`binary_expression(+)`, `for_statement`, `call_expression`), and extracts concrete functions/methods/constructors (`FunctionSpan`).

### 1.2 Normalization & Fingerprinting (`src/normalization/`, `src/fingerprint/`)
- **Lexical Normalization:** Maps user identifiers to a canonical symbol (`ID`) and numeric/string/char literals to literal class tags (`NUM`, `STR`, `CHR`), while preserving language keywords (`for`, `while`, `if`, `switch`, `return`, `class`, `def`), structural operators, and types.
- **Redundant Parenthesis Suppression:** `normalization::keep_mask` optionally removes redundant grouping parens tracked cleanly while keeping exact original UTF-8 byte offsets per kept token (`TokenSpan`).
- **64-bit Dual Rolling Hash + Winnowing:**
  - `hash.cpp` combines a Mersenne-prime rolling polynomial hash ($2^{61}-1$) and an odd-base 64-bit mixing hash finalized via SplitMix64 (`combine_64_mix`), avoiding 32-bit birthday collisions on large multi-file batches.
  - `winnow.cpp` selects the rightmost minimum hash inside each sliding window of size `w` over `k`-gram hashes (Schleimer–Wilkerson–Aiken local guarantee). Short token sequences with $0 < \text{len} < k$ fall back deterministically to a whole-sequence digest (`fingerprint` marked insufficient evidence when too short for reliable comparison).

### 1.3 Baseline / Starter Code Suppression (`src/analysis/baseline.cpp`)
- Instructor templates supplied via `--baseline` (or web `baselineFiles`) are parsed per language using identical `(k, w, ast_k, ast_window, normalization)` settings.
- Extracted token and AST fingerprint hashes are recorded in language-partitioned `BaselineCorpus` sets (`token_hashes_by_lang`, `ast_hashes_by_lang`).
- Submission documents subtract matching baseline fingerprints *per language* into `effective_token_fp` / `effective_ast_fp` and record `baseline_suppressed_token` / `baseline_suppressed_ast` counts explicitly.

### 1.4 Scoring, Retrieval, & Insufficient-Evidence Guard (`src/similarity/`)
- **Inverse Document Frequency (IDF):** Corpus document frequency computes $\text{idf}(h) = \ln(1 + \frac{N}{1 + \text{df}(h)})$ per language so common idioms weigh less than distinctive fingerprint patterns.
- **Channel Metrics:**
  - `token_similarity`: ordinary Jaccard overlap over effective token fingerprint sets (`0..100%`).
  - `ast_similarity`: ordinary Jaccard overlap over effective AST fingerprint sets (`0..100%`).
  - `weighted_similarity`: IDF-weighted overlap across effective fingerprints.
  - `hybrid_similarity`: $w_{\text{tok}} \cdot \text{token} + w_{\text{ast}} \cdot \text{ast}$ normalized so $w_{\text{tok}} + w_{\text{ast}} = 1$.
  - Primary `similarity` selects `token`, `ast`, or `hybrid` according to `--similarity`.
- **Empty & Insufficient-Evidence Semantics:** Files without minimum fingerprint evidence (`evidence_status = "insufficient_evidence"`) never inflate similarity to `100%`; two empty/zero-fingerprint files yield `0.00%`.
- **Indexed vs Exhaustive Search:** `--mode exhaustive` evaluates every same-language pair; `--mode indexed` retrieves only pairs sharing $\ge 1$ token or AST fingerprint via an inverted map, evaluated in deterministic chunked tasks (`parallel_for_indices`) when multiple threads are requested.

### 1.5 Matched-Region Reconstruction & Clone Classification (`src/fragments/`, `src/analysis/clone_classifier.cpp`)
- Matches shared fingerprint seed positions, verifies underlying normalized tokens, extends matches bidirectionally token-by-token, and merges proximate regions separated by small token gaps (`<= 4` tokens) into clean contiguous `MatchedRegion` entries with exact UTF-8 source byte offsets (`a_offset`, `a_length`, `b_offset`, `b_length`), line/column coordinates (`LineIndex`), token ranges, and exact-lexical vs structural flags.
- **Clone Types (Syntactic / Structural Only):**
  - `Type 1`: `similarity >= 99.0%` AND all reconstructed regions are lexically identical (`exact_lexical_match`).
  - `Type 2`: normalized token/AST overlap is high with consistent alignment (identifier renaming, formatting, literal substitutions) without large unmatched gaps.
  - `Type 3`: partial match, inserted/deleted/reordered statements, or modified control expressions.
  - EchoTrace explicitly does **not** claim `Type 4` (purely semantic clones across unrelated algorithms).

### 1.6 Relationship Graph & Clustering (`src/graph/graph.cpp`)
- Constructs an undirected weighted similarity graph over all submitted files (`isolated: true` preserved for zero-edge or cross-language singletons).
- Computes connected components (`component_id`), deterministic greedy modularity maximization clusters (`cluster_id`, overall graph `modularity`, cluster `density`), per-node `degree`, `degree_centrality`, `weighted_degree`, and `normalized_weighted_degree`.

---

## 2. Backend Architecture (`web/backend/`)

- **SQLite Schema (`src/database/sqlite.js`):**
  - Enforces `PRAGMA journal_mode = WAL`, `PRAGMA foreign_keys = ON`, and `PRAGMA busy_timeout = 5000`.
  - Runs `PRAGMA quick_check` on open and refuses to wipe or overwrite a corrupted database file.
  - Recovers interrupted `running` jobs from previous server crashes into `failed` on startup.
  - Schema tables: `schema_migrations`, `jobs` (`pending -> running -> completed | failed | cancelled`), `job_files` (`ON DELETE CASCADE`, unique `(job_id, role, display_path)`), and `benchmarks`.
- **Collision-Safe Ingestion (`src/routes/upload.js`):**
  - Buffers within strict byte/count limits, validates extension allowlist & relative paths (blocking `..`, NUL bytes, reserved characters), disambiguates duplicate `display_path` entries (`main (2).cpp`), hashes SHA-256, writes `<fileId><ext>` inside per-job storage dirs, and cleans up disk directories on any validation error.
- **Process Orchestration (`src/services/engine.js`):**
  - Generates per-job `manifest.json` mapping collision-safe disk paths to canonical display paths.
  - Executes the C++ CLI strictly via `child_process.spawn(bin, argArray, { shell: false })` with bounded concurrency (`maxConcurrentAnalyses`), configurable timeout termination (`SIGTERM` -> `SIGKILL`), cancellation tracking (`cancel_requested`), and Schema `2.0.0` JSON validation before database commit.

---

## 3. Frontend Architecture (`web/frontend/`)

- **Design System (`src/styles/theme.css`):** Deep OLED dark mode (`#0a0a0a` canvas, `#111111` cards, `#58a6ff` azure & `#8b5cf6` violet accents) and crisp light mode (`#f8fafc` / `#ffffff`), monospace tabular numerals, and zero external font requests.
- **UTF-8 Byte-Offset Accuracy (`src/utils/utf8.ts`):** Converts C++ engine UTF-8 byte offsets (`[offset, offset + length)`) cleanly into JavaScript UTF-16 code unit indices (`buildByteToUtf16Table`), guaranteeing zero highlight drift across UTF-8 BOM headers, multi-byte diacritics, CJK text, and 4-byte emoji surrogate pairs.
- **Core Views:**
  - `WorkspacePage`: drag-and-drop / folder upload for submissions and starter baseline templates plus full engine parameters.
  - `ResultsPage`: live polling with `AbortController`, active job cancellation, summary cards, evidence/parse warning badges, multi-format export (`HTML`, `JSON`, `CSV`, `Text`), filtered Ranked Pairs, `SimilarityMatrix` (paginated across all files with cross-language & insufficient-evidence annotations), `RelationshipGraph` (Cytoscape.js interactive canvas + centrality inspector + accessible table), AST `FunctionMatches`, and per-file diagnostics.
  - `SourceCompare`: side-by-side line-numbered panes with synchronized matched-region Prev/Next navigation, per-region metadata, matched functions, and parse diagnostics.
  - `BenchmarkPage`: interactive execution and historical tracking of seeded `echotrace benchmark` evaluations.
