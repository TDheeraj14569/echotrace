# EchoTrace Security Model & Controls

This document details EchoTrace's threat model, attack-surface mitigations across the C++20 engine, Express backend, and React frontend, and safe operational configuration.

---

## 1. Command Execution & Subprocess Safety

- **Zero Shell Interpolation:** `web/backend/src/services/engine.js` launches the C++ CLI strictly via `child_process.spawn` and `child_process.execFile` with explicit argument arrays and `shell: false`. User-provided job names, display paths, or filenames are never concatenated into shell commands.
- **Manifest Indirection:** File metadata is serialized into a per-job `manifest.json` mapping collision-safe disk filenames to logical display paths rather than passing arbitrary upload paths on the command line.
- **Execution Timeouts & Cancellation:** Every worker subprocess runs under a configurable timeout watchdog (`ECHOTRACE_ANALYSIS_TIMEOUT_MS`, default `60000 ms`). A shared `terminateChild` helper tracks actual process exit state (`exitCode` / `signalCode` / close flag rather than `child.killed`) and sends `SIGTERM` followed by `SIGKILL` escalation across timeout, explicit cancellation, and graceful shutdown.
- **Bounded Synchronous Endpoints:** `POST /api/benchmark` is gated by an internal concurrency semaphore alongside strict worker queue caps.

---

## 2. File Upload & Path Traversal Defenses

- **Streaming Disk Staging & Live Aggregate Caps (`web/backend/src/routes/upload.js`):** `POST /api/upload` uses `busboy` to stream multipart fields and files directly to disk while enforcing per-file (`ECHOTRACE_MAX_FILE_BYTES`, `2 MiB`), aggregate request (`ECHOTRACE_MAX_TOTAL_BYTES`, `25 MiB`), max submission file count (`ECHOTRACE_MAX_FILES`, `500`), and max baseline count (`ECHOTRACE_MAX_BASELINE_FILES`, `50`) limits chunk-by-chunk as data arrives (with an upfront `Content-Length` check). On failure, open file streams finish closing before cleaning temporary directories.
- **Extension Allowlist & Filename Sanitization (`web/backend/src/validation.js`):**
  - Only supported source extensions (`.c`, `.h`, `.cpp`, `.cc`, `.cxx`, `.hpp`, `.hh`, `.hxx`, `.py`, `.pyw`, `.java`, `.js`, `.jsx`, `.ts`, `.tsx`) are accepted.
  - Relative paths are sanitized: `..` traversal segments, NUL bytes (`\0`), and control/reserved characters return HTTP `400`; Windows drive prefixes and leading slashes are stripped safely.
- **Collision-Safe Storage & Symlink Containment (`src/routes/results.js`):**
  - Uploaded files are stored exclusively under randomly generated `<fileId><ext>` names (e.g., `f_<24 hex>.cpp`), never user-controlled disk filenames.
  - Duplicate logical display names within the same job are automatically disambiguated (`solution (2).cpp`) while preserving identical file bytes and SHA-256 checksums.
  - `GET /api/results/:id/files/:fileId` enforces strict UUID validation on `:id`, strict alphanumeric validation on `:fileId`, parameterized SQLite lookup, and canonical `fs.realpathSync` containment (`isPathInside`) before reading from disk.
- **Symlink Cycle & File-Size Guards (`src/utilities/fs_traversal.cpp`, `src/analysis/analysis.cpp`):** CLI directory traversal distinguishes cyclic vs. duplicate symlink targets, handles unreadable subdirectories non-fatally, and skips oversized inputs via `--max-file-bytes` (`16 MiB` default).

---

## 3. Web & Report Security

- **HTTP Security Headers & Rate Limiting (`web/backend/src/middleware/security.js`, `src/app.js`):** Configures `helmet` with restrictive CSP (`default-src 'self'`, `script-src 'self'`, `object-src 'none'`, `frame-ancestors 'none'`), `X-Content-Type-Options: nosniff`, removes `X-Powered-By`, and protects `/api/upload`, `/api/analysis`, and `/api/benchmark` with `express-rate-limit` (`ECHOTRACE_RATE_LIMIT_WINDOW_MS`, `ECHOTRACE_RATE_LIMIT_MAX`).
- **XSS-Safe HTML & Formula-Safe CSV Exports:**
  - The C++ HTML generator (`src/reporting/reporting.cpp`) and Node export renderer (`renderReportFromJson`) escape every filename, warning, explanation, and fragment (`text::html_escape`) and prefix formula-leading CSV cells (`=`, `+`, `-`, `@`, `\t`, `\r`) with `'`.
  - `GET /api/results/:id/export?format=html` also sets `Content-Disposition: attachment` and `Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline';` as defense in depth.
- **CORS Allowlist & Sanitized Operational Responses:** Configured via `CORS_ORIGIN`, rejecting unauthorized cross-origin browser requests with HTTP `403`. `/api/health` exposes only the basename of the `echotrace` binary, and HTTP `500` responses withhold raw stack traces or host paths.
- **Optional API Key Authentication (`ECHOTRACE_API_KEY`):** When configured, all `/api/*` endpoints except `GET /api/health` require a matching `X-API-Key` or `Authorization: Bearer` token validated via constant-time `crypto.timingSafeEqual`.

---

## 4. Database, Validation, & Lifecycle Retention

- **Parameterized SQLite Queries:** Every SQL operation in `web/backend/src/database/sqlite.js` uses `better-sqlite3` prepared statements inside explicit transactions with `PRAGMA foreign_keys = ON`.
- **Corruption & Crash Recovery:** On startup, `createSqliteStore` executes `PRAGMA quick_check` (refusing to wipe corrupted DBs), recovers interrupted `running` jobs, re-enqueues interrupted `queued` jobs, and runs periodic cleanup for expired jobs (`ECHOTRACE_JOB_RETENTION_DAYS`).
- **Numeric & Parameter Validation:** Both the C++ CLI (`src/cli/main.cpp`), backend startup configuration (`config.js`), and route validation (`validation.js`) strictly reject invalid environment overrides, `NaN`/`Infinity`, negative thresholds, trailing junk on numeric flags, and invalid query filters (`400 INVALID_QUERY`).

---

## 5. Threat Model & Production Checklist

- **Assumed Scope:** User submissions are analyzed strictly statically by compiled Tree-sitter grammars and are never compiled or executed by EchoTrace.
- **Recommended Hardening for Exposed Hosts:**
  1. Terminate TLS in a reverse proxy (HTTPS) and keep Docker/Compose bound to `127.0.0.1:3001:3001` behind it.
  2. Set a strong `ECHOTRACE_API_KEY` (and treat authenticated API-key holders as authorized clients; avoid exposing cookie-based auth without CSRF protections).
  3. Restrict `CORS_ORIGIN` to the exact production origin(s).
  4. Tune `ECHOTRACE_MAX_CONCURRENT`, `ECHOTRACE_ANALYSIS_TIMEOUT_MS`, rate limits, `ECHOTRACE_JOB_RETENTION_DAYS`, and container memory limits (`mem_limit`) for host capacity.
  5. Run inside a non-root container (`Dockerfile` runs as UID/GID `echotrace`).
