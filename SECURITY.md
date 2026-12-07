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

- **Ingestion & Traversal Confines (`web/backend/src/routes/upload.js`, `web/backend/src/routes/results.js`):**
  - `POST /api/upload` uses `busboy` with a null-prototype field map (`Object.create(null)`, rejecting `__proto__`/`constructor`/`prototype` keys), `req.on('close')` abort detection, live raw wire-byte + file-byte bounds (`ECHOTRACE_MAX_TOTAL_BYTES`), per-file limits (`ECHOTRACE_MAX_FILE_BYTES`), and error-handled backpressure streams.
  - Uploaded files are stored exclusively under randomly generated `<fileId><ext>` names (`f_<24 hex>.<ext>`), never user-controlled disk filenames, and duplicate display paths are disambiguated while preserving SHA-256 digests.
  - `GET /api/results/:id/files/:fileId` and `GET /api/results/:id/compare` enforce strict UUID validation on `:id`, strict alphanumeric validation on file IDs, parameterized SQLite lookup, and canonical `fs.realpathSync` containment (`isPathInside`) before reading or comparing files on disk.
- **Symlink Cycle & File-Size Guards (`src/utilities/fs_traversal.cpp`, `src/analysis/baseline.cpp`, `src/analysis/analysis.cpp`):** CLI directory and baseline traversal distinguishes cyclic vs. duplicate symlink targets, reports unreadable directories or skipped files as warnings, and skips oversized inputs via `--max-file-bytes` (`16 MiB` default).

---

## 3. Web & Network Security

- **Loopback Default & Fail-Closed Binding (`web/backend/src/config.js`, `web/backend/src/app.js`):** By default (`HOST=127.0.0.1`), EchoTrace binds only to loopback. Bare non-loopback binds (`0.0.0.0`) refuse startup unless `ECHOTRACE_API_KEY` or `ECHOTRACE_ALLOW_UNAUTHENTICATED_BIND=true` is configured, except when running inside a managed reverse-proxied PaaS runtime (`RENDER=true`, Railway, Fly, Cloud Run) where public demo ingress, `trust proxy = 1`, external URL CORS matching, and `ECHOTRACE_MAX_CONCURRENT = 1` defaults apply (set `ECHOTRACE_API_KEY` in the platform environment to require authentication).
- **HTTP Security Headers, Proxy Handling & Rate Limiting (`web/backend/src/middleware/security.js`, `web/backend/src/app.js`):** Configures `helmet` with restrictive CSP (`default-src 'self'`, `script-src 'self'`, `object-src 'none'`, `frame-ancestors 'none'`), `X-Content-Type-Options: nosniff`, disables `X-Powered-By`, gates `X-Forwarded-Host` same-origin checks behind explicit `ECHOTRACE_TRUST_PROXY`, returns HTTP `404` for unknown static asset paths, and applies `express-rate-limit` to mutating routes across `/api/upload`, `/api/analysis`, `/api/results` (`DELETE`), and `/api/benchmark`.
- **XSS-Safe HTML & Formula-Safe CSV Exports:**
  - The C++ HTML generator (`src/reporting/reporting.cpp`) and Node export renderer (`web/backend/src/services/engine.js`) escape every filename, warning, explanation, and fragment (`text::html_escape`) and prefix formula-leading CSV cells (`=`, `+`, `-`, `@`, `\t`, `\r`) with `'`.
  - `GET /api/results/:id/export?format=html` also sets `Content-Disposition: attachment` and `Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline';` as defense in depth.
- **CORS Allowlist & Sanitized Operational Responses:** Configured via `CORS_ORIGIN`, rejecting unauthorized cross-origin browser requests with HTTP `403`. `/api/health` caches engine binary verification (15 s positive TTL), exposes only the basename of the `echotrace` binary, and HTTP `500` responses withhold raw stack traces or host paths.
- **Single-Tenant API Key Authentication (`ECHOTRACE_API_KEY`):** When configured, all `/api/*` endpoints except `GET /api/health` require a matching `X-API-Key` or `Authorization: Bearer` token validated via constant-time `crypto.timingSafeEqual`. Keys authorize a single administrative/instructor tenant (there is no multi-user role isolation between holders of the same key).

---

## 4. Database, Queue Bounds & Lifecycle Retention

- **Parameterized SQLite Queries:** Every SQL operation in `web/backend/src/database/sqlite.js` uses `better-sqlite3` prepared statements inside explicit transactions with `PRAGMA foreign_keys = ON`.
- **Queue Bounds, Shutdown & Recovery:** Analysis (`ECHOTRACE_MAX_QUEUED_JOBS`, default `100`) and benchmark (`ECHOTRACE_MAX_QUEUED_BENCHMARKS`, default `5`) queues reject overflow cleanly with HTTP `503 QUEUE_FULL`. Graceful `shutdown()` marks running jobs cancelled, rejects queued benchmark callers cleanly, terminates active analysis, benchmark, and on-demand `/compare` subprocesses (`SIGTERM -> SIGKILL`), and awaits child exit before closing SQLite. On startup, `createSqliteStore` executes `PRAGMA quick_check` (refusing to wipe corrupted DBs), marks interrupted `running` jobs failed, and resumes interrupted `queued` jobs.
- **Two-Phase Retention & Unstarted Upload Expiry:** Periodic cleanup removes expired job directories on disk before deleting SQLite records for completed/failed/cancelled jobs (`ECHOTRACE_RETENTION_DAYS`, default `30`) and abandoned unstarted uploads (`status = 'pending' AND stage = 'uploaded'`, `ECHOTRACE_UPLOAD_EXPIRY_MINUTES`, default `60`) without disturbing queued work.

---

## 5. Threat Model, Checklist & Reporting

- **Assumed Scope:** User submissions are analyzed strictly statically by compiled Tree-sitter grammars and are never compiled or executed by EchoTrace.
- **Vulnerability Reporting:** Report suspected security issues privately via the repository issue tracker's private security advisory mechanism (avoid posting exploit details in public issues until mitigated).
- **Recommended Hardening for Exposed Hosts:**
  1. Keep default `HOST=127.0.0.1` (or Docker port mapping `127.0.0.1:3001:3001`) behind a TLS-terminating reverse proxy and set `ECHOTRACE_TRUST_PROXY` to match proxy hop topology.
  2. Configure a strong `ECHOTRACE_API_KEY` before binding publicly; never set `ECHOTRACE_ALLOW_UNAUTHENTICATED_BIND=true` on untrusted networks.
  3. Restrict `CORS_ORIGIN` to the exact production origin(s).
  4. Tune `ECHOTRACE_MAX_CONCURRENT`, queue limits, timeouts, `ECHOTRACE_RETENTION_DAYS`, `ECHOTRACE_UPLOAD_EXPIRY_MINUTES`, rate limits, and container memory limits (`mem_limit`).
  5. Run inside the non-root runtime container (`Dockerfile` runs as UID/GID `echotrace`).
