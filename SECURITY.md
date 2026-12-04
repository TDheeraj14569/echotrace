# EchoTrace Security Model & Controls

This document details EchoTrace's threat model, attack-surface mitigations across the C++20 engine, Express backend, and React frontend, and safe operational configuration.

---

## 1. Command Execution & Subprocess Safety

- **Zero Shell Interpolation:** `web/backend/src/services/engine.js` launches the C++ CLI strictly via `child_process.spawn` and `child_process.execFile` with explicit argument arrays and `shell: false`. User-provided job names, display paths, or filenames are never concatenated into shell commands.
- **Manifest Indirection:** File metadata is serialized into a per-job `manifest.json` mapping collision-safe disk filenames to logical display paths rather than passing arbitrary upload paths on the command line.
- **Execution Timeouts & Cancellation:** Every worker subprocess runs under a configurable timeout watchdog (`ECHOTRACE_ANALYSIS_TIMEOUT_MS`, default `60000 ms`) terminating timed-out or user-cancelled processes cleanly (`SIGTERM`, followed by `SIGKILL` escalation if needed) and rolling back non-committed outputs.

---

## 2. File Upload & Path Traversal Defenses

- **Bounded Memory Staging & Clean Rejections:** `POST /api/upload` enforces per-file size (`ECHOTRACE_MAX_FILE_BYTES`, default `2 MiB`), total upload bytes (`ECHOTRACE_MAX_TOTAL_BYTES`, default `25 MiB`), max submission file count (`ECHOTRACE_MAX_FILES`, default `500`), and max baseline count (`ECHOTRACE_MAX_BASELINE_FILES`, default `50`). Validation runs completely before creating a job storage folder, leaving zero orphaned files when invalid uploads fail.
- **Extension Allowlist & Filename Sanitization (`web/backend/src/validation.js`):**
  - Only supported source extensions (`.c`, `.h`, `.cpp`, `.cc`, `.cxx`, `.hpp`, `.hh`, `.hxx`, `.py`, `.pyw`, `.java`, `.js`, `.jsx`, `.ts`, `.tsx`) are accepted.
  - Relative paths are sanitized: `..` traversal segments, NUL bytes (`\0`), and control/reserved characters return HTTP `400`; Windows drive prefixes and leading slashes are stripped safely.
- **Collision-Safe Storage & Traversal Guards (`src/routes/results.js`):**
  - Uploaded files are stored exclusively under randomly generated `<fileId><ext>` names (e.g., `f_<24 hex>.cpp`), never user-controlled disk filenames.
  - Duplicate logical display names within the same job are automatically disambiguated (`solution (2).cpp`) while preserving identical file bytes and SHA-256 checksums.
  - `GET /api/results/:id/files/:fileId` enforces strict UUID validation on `:id`, strict alphanumeric validation on `:fileId`, parameterized SQLite lookup, and canonical `isPathInside(job.storage_dir, diskPath)` verification before reading from disk.
- **Symlink Cycle Guard (`src/utilities/fs_traversal.cpp`):** CLI directory traversal guards against symlink loops via visited directory depth and canonical path deduplication.

---

## 3. Web & Report Security

- **HTTP Security Headers (`web/backend/src/middleware/security.js`):** Configures `helmet` with restrictive CSP (`default-src 'self'`, `script-src 'self'`, `object-src 'none'`, `frame-ancestors 'none'`), `X-Content-Type-Options: nosniff`, and removes `X-Powered-By`.
- **XSS-Safe HTML Report Exports:**
  - The C++ HTML generator (`src/reporting/reporting.cpp`) escapes every filename, warning, explanation, and source code fragment via `text::html_escape` (`&`, `<`, `>`, `"`, `'`).
  - `GET /api/results/:id/export?format=html` also sets `Content-Disposition: attachment` and `Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline';` as defense in depth.
- **CORS Allowlist:** Configured via `CORS_ORIGIN` (comma-separated origins), rejecting unauthorized cross-origin browser requests with HTTP `403`.
- **Optional API Key Authentication (`ECHOTRACE_API_KEY`):** When configured, all `/api/*` endpoints except `GET /api/health` require a matching `X-API-Key` or `Authorization: Bearer` token validated via constant-time `crypto.timingSafeEqual`.

---

## 4. Database & Input Validation Integrity

- **Parameterized SQLite Queries:** Every SQL operation in `web/backend/src/database/sqlite.js` uses `better-sqlite3` prepared statements inside explicit transactions with `PRAGMA foreign_keys = ON`.
- **Corruption Protection:** On startup, `createSqliteStore` executes `PRAGMA quick_check`. If an existing database file is corrupted or unreadable, startup fails fast and explicitly refuses to overwrite or wipe existing data.
- **Numeric & Parameter Validation:** Both the C++ CLI (`src/cli/main.cpp`) and backend (`validation.js`) strictly reject `NaN`, `Infinity`, out-of-range integers, negative thresholds, trailing junk on numeric flags, and invalid enum modes.

---

## 5. Production Deployment Checklist

When exposing EchoTrace on a shared network or cloud environment:
1. Terminate TLS in a reverse proxy (HTTPS).
2. Set a strong `ECHOTRACE_API_KEY` environment variable.
3. Restrict `CORS_ORIGIN` to the exact production origin(s).
4. Adjust `ECHOTRACE_MAX_CONCURRENT`, `ECHOTRACE_ANALYSIS_TIMEOUT_MS`, and upload size bounds appropriately for host CPU/disk capacity.
5. Run inside a non-root container (`Dockerfile` runs as UID/GID `echotrace`).
