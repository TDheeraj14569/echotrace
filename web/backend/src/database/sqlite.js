const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const Database = require('better-sqlite3');

const JOB_STATUSES = Object.freeze(['pending', 'running', 'completed', 'failed', 'cancelled']);

const ALLOWED_TRANSITIONS = Object.freeze({
  pending: new Set(['running', 'cancelled', 'failed']),
  running: new Set(['completed', 'failed', 'cancelled']),
  completed: new Set([]),
  failed: new Set([]),
  cancelled: new Set([]),
});

function createSqliteStore(dbPath) {
  const dir = path.dirname(dbPath);
  fs.mkdirSync(dir, { recursive: true });

  let db;
  try {
    db = new Database(dbPath);
    const check = db.pragma('quick_check', { simple: true });
    if (check !== 'ok') {
      throw new Error(`SQLite quick_check returned '${check}'`);
    }
    db.pragma('journal_mode = WAL');
    db.pragma('foreign_keys = ON');
    db.pragma('busy_timeout = 5000');
  } catch (err) {
    if (db) {
      try {
        db.close();
      } catch (_) {
        // Ignore close errors during failure propagation.
      }
    }
    throw new Error(`Refusing to open or overwrite SQLite database '${dbPath}': ${err.message}`);
  }

  let closed = false;

  const migrate = db.transaction(() => {
    db.exec(`
      CREATE TABLE IF NOT EXISTS schema_migrations (
        version INTEGER PRIMARY KEY,
        applied_at TEXT NOT NULL
      );

      CREATE TABLE IF NOT EXISTS jobs (
        id TEXT PRIMARY KEY,
        name TEXT NOT NULL,
        status TEXT NOT NULL CHECK(status IN ('pending', 'running', 'completed', 'failed', 'cancelled')),
        stage TEXT NOT NULL DEFAULT 'uploaded',
        config_json TEXT NOT NULL,
        manifest_path TEXT,
        storage_dir TEXT NOT NULL,
        summary_json TEXT,
        report_json TEXT,
        graph_json TEXT,
        error_message TEXT,
        cancel_requested INTEGER NOT NULL DEFAULT 0,
        created_at TEXT NOT NULL,
        started_at TEXT,
        completed_at TEXT,
        updated_at TEXT NOT NULL
      );

      CREATE INDEX IF NOT EXISTS idx_jobs_created_at ON jobs(created_at DESC);
      CREATE INDEX IF NOT EXISTS idx_jobs_status ON jobs(status);

      CREATE TABLE IF NOT EXISTS job_files (
        id TEXT PRIMARY KEY,
        job_id TEXT NOT NULL REFERENCES jobs(id) ON DELETE CASCADE,
        role TEXT NOT NULL CHECK(role IN ('submission', 'baseline')),
        display_path TEXT NOT NULL,
        original_name TEXT NOT NULL,
        disk_path TEXT NOT NULL,
        language TEXT NOT NULL,
        size_bytes INTEGER NOT NULL,
        sha256 TEXT NOT NULL,
        parse_status TEXT,
        evidence_status TEXT,
        token_count INTEGER,
        ast_symbol_count INTEGER,
        fingerprint_count INTEGER,
        function_count INTEGER,
        diagnostics_json TEXT,
        UNIQUE(job_id, role, display_path)
      );

      CREATE INDEX IF NOT EXISTS idx_job_files_job_role ON job_files(job_id, role);

      CREATE TABLE IF NOT EXISTS benchmarks (
        id TEXT PRIMARY KEY,
        created_at TEXT NOT NULL,
        config_json TEXT NOT NULL,
        report_json TEXT NOT NULL
      );

      CREATE INDEX IF NOT EXISTS idx_benchmarks_created ON benchmarks(created_at DESC);
    `);

    const row = db.prepare('SELECT version FROM schema_migrations WHERE version = 1').get();
    if (!row) {
      db.prepare('INSERT INTO schema_migrations (version, applied_at) VALUES (1, ?)').run(new Date().toISOString());
    }
  });

  migrate();

  const stmts = {
    insertJob: db.prepare(`
      INSERT INTO jobs (
        id, name, status, stage, config_json, manifest_path, storage_dir,
        error_message, cancel_requested, created_at, updated_at
      ) VALUES (
        @id, @name, @status, @stage, @config_json, @manifest_path, @storage_dir,
        NULL, 0, @created_at, @updated_at
      )
    `),
    insertFile: db.prepare(`
      INSERT INTO job_files (
        id, job_id, role, display_path, original_name, disk_path,
        language, size_bytes, sha256
      ) VALUES (
        @id, @job_id, @role, @display_path, @original_name, @disk_path,
        @language, @size_bytes, @sha256
      )
    `),
    getJob: db.prepare('SELECT * FROM jobs WHERE id = ?'),
    getJobMeta: db.prepare(`
      SELECT id, name, status, stage, config_json, manifest_path, storage_dir,
             summary_json, error_message, cancel_requested,
             created_at, started_at, completed_at, updated_at
      FROM jobs WHERE id = ?
    `),
    listJobs: db.prepare(`
      SELECT j.id, j.name, j.status, j.stage, j.config_json, j.summary_json,
             j.error_message, j.cancel_requested,
             j.created_at, j.started_at, j.completed_at, j.updated_at,
             COUNT(CASE WHEN f.role = 'submission' THEN 1 END) AS submission_count,
             COUNT(CASE WHEN f.role = 'baseline' THEN 1 END) AS baseline_count
      FROM jobs j
      LEFT JOIN job_files f ON f.job_id = j.id
      GROUP BY j.id
      ORDER BY j.created_at DESC, j.rowid DESC
      LIMIT @limit OFFSET @offset
    `),
    listJobsByStatus: db.prepare(`
      SELECT j.id, j.name, j.status, j.stage, j.config_json, j.summary_json,
             j.error_message, j.cancel_requested,
             j.created_at, j.started_at, j.completed_at, j.updated_at,
             COUNT(CASE WHEN f.role = 'submission' THEN 1 END) AS submission_count,
             COUNT(CASE WHEN f.role = 'baseline' THEN 1 END) AS baseline_count
      FROM jobs j
      LEFT JOIN job_files f ON f.job_id = j.id
      WHERE j.status = @status
      GROUP BY j.id
      ORDER BY j.created_at DESC, j.rowid DESC
      LIMIT @limit OFFSET @offset
    `),
    countJobs: db.prepare('SELECT COUNT(*) AS count FROM jobs'),
    countJobsByStatus: db.prepare('SELECT COUNT(*) AS count FROM jobs WHERE status = ?'),
    getJobFiles: db.prepare('SELECT * FROM job_files WHERE job_id = ? ORDER BY role DESC, display_path ASC'),
    getJobFileById: db.prepare('SELECT * FROM job_files WHERE job_id = ? AND id = ?'),
    updateConfigAndStage: db.prepare(`
      UPDATE jobs SET config_json = @config_json, updated_at = @updated_at WHERE id = @id
    `),
    markQueued: db.prepare(`
      UPDATE jobs SET stage = 'queued', updated_at = @updated_at
      WHERE id = @id AND status = 'pending' AND cancel_requested = 0
    `),
    listInterruptedQueued: db.prepare(`
      SELECT id FROM jobs
      WHERE status = 'pending' AND stage = 'queued' AND cancel_requested = 0
      ORDER BY created_at ASC, rowid ASC
    `),
    updateTransition: db.prepare(`
      UPDATE jobs
      SET status = @next_status,
          stage = @stage,
          error_message = @error_message,
          cancel_requested = @cancel_requested,
          started_at = COALESCE(@started_at, started_at),
          completed_at = COALESCE(@completed_at, completed_at),
          updated_at = @updated_at
      WHERE id = @id AND status = @expected_status
    `),
    setManifestPath: db.prepare(`
      UPDATE jobs SET manifest_path = @manifest_path, updated_at = @updated_at WHERE id = @id
    `),
    setCancelRequested: db.prepare(`
      UPDATE jobs SET cancel_requested = 1, updated_at = @updated_at WHERE id = @id
    `),
    completeJob: db.prepare(`
      UPDATE jobs
      SET status = 'completed',
          stage = 'done',
          summary_json = @summary_json,
          report_json = @report_json,
          graph_json = @graph_json,
          error_message = NULL,
          completed_at = @completed_at,
          updated_at = @updated_at
      WHERE id = @id AND status = 'running' AND cancel_requested = 0
    `),
    updateFileStats: db.prepare(`
      UPDATE job_files
      SET language = @language,
          parse_status = @parse_status,
          evidence_status = @evidence_status,
          token_count = @token_count,
          ast_symbol_count = @ast_symbol_count,
          fingerprint_count = @fingerprint_count,
          function_count = @function_count,
          diagnostics_json = @diagnostics_json
      WHERE job_id = @job_id AND role = @role AND display_path = @display_path
    `),
    deleteJob: db.prepare('DELETE FROM jobs WHERE id = ?'),
    selectExpiredJobs: db.prepare(`
      SELECT id, storage_dir FROM jobs
      WHERE status IN ('completed', 'failed', 'cancelled') AND updated_at < ?
    `),
    selectExpiredUploadedJobs: db.prepare(`
      SELECT id, storage_dir FROM jobs
      WHERE status = 'pending' AND stage = 'uploaded' AND updated_at < ?
    `),
    recoverStaleRunning: db.prepare(`
      UPDATE jobs
      SET status = 'failed',
          stage = 'interrupted',
          error_message = 'Analysis interrupted because the server stopped before completion',
          completed_at = @now,
          updated_at = @now
      WHERE status = 'running'
    `),
    insertBenchmark: db.prepare(`
      INSERT INTO benchmarks (id, created_at, config_json, report_json)
      VALUES (@id, @created_at, @config_json, @report_json)
    `),
    listBenchmarks: db.prepare(`
      SELECT id, created_at, config_json, report_json
      FROM benchmarks
      ORDER BY created_at DESC, rowid DESC
      LIMIT ?
    `),
  };

  function recoverStaleJobs() {
    const info = stmts.recoverStaleRunning.run({ now: new Date().toISOString() });
    return info.changes;
  }

  function listInterruptedQueuedJobIds() {
    return stmts.listInterruptedQueued.all().map((r) => r.id);
  }

  const createJobWithFiles = db.transaction((jobRecord, fileRecords) => {
    stmts.insertJob.run(jobRecord);
    for (const file of fileRecords) {
      stmts.insertFile.run(file);
    }
  });

  function transitionJob(id, nextStatus, opts = {}) {
    if (!JOB_STATUSES.includes(nextStatus)) {
      throw new Error(`Unknown job status '${nextStatus}'`);
    }

    return db.transaction(() => {
      const current = stmts.getJobMeta.get(id);
      if (!current) {
        return { found: false, ok: false, current: null };
      }
      if (!ALLOWED_TRANSITIONS[current.status]?.has(nextStatus)) {
        return { found: true, ok: false, current };
      }

      const now = new Date().toISOString();
      const res = stmts.updateTransition.run({
        id,
        expected_status: current.status,
        next_status: nextStatus,
        stage: opts.stage || nextStatus,
        error_message: opts.errorMessage ?? (nextStatus === 'failed' || nextStatus === 'cancelled' ? current.error_message : null),
        cancel_requested: opts.cancelRequested ? 1 : current.cancel_requested,
        started_at: nextStatus === 'running' ? now : null,
        completed_at: (nextStatus === 'completed' || nextStatus === 'failed' || nextStatus === 'cancelled') ? now : null,
        updated_at: now,
      });
      if (res.changes !== 1) {
        return { found: true, ok: false, current: stmts.getJobMeta.get(id) };
      }
      return { found: true, ok: true, current: stmts.getJobMeta.get(id) };
    })();
  }

  const saveCompletedAnalysis = db.transaction((id, payload) => {
    const now = new Date().toISOString();
    const res = stmts.completeJob.run({
      id,
      summary_json: JSON.stringify(payload.summary),
      report_json: payload.reportRaw,
      graph_json: JSON.stringify(payload.graph),
      completed_at: now,
      updated_at: now,
    });
    if (res.changes !== 1) {
      return false;
    }

    for (const f of payload.fileStats) {
      stmts.updateFileStats.run({
        job_id: id,
        role: f.role,
        display_path: f.display_path,
        language: f.language,
        parse_status: f.parse_status,
        evidence_status: f.evidence_status,
        token_count: f.token_count,
        ast_symbol_count: f.ast_symbol_count,
        fingerprint_count: f.fingerprint_count,
        function_count: f.function_count,
        diagnostics_json: JSON.stringify(f.diagnostics || []),
      });
    }
    return true;
  });

  const purgeExpiredJobs = db.transaction((olderThanIso) => {
    const expired = stmts.selectExpiredJobs.all(olderThanIso);
    for (const row of expired) {
      stmts.deleteJob.run(row.id);
    }
    return expired;
  });

  const deleteJobsByIds = db.transaction((ids) => {
    let deleted = 0;
    for (const id of ids) {
      deleted += stmts.deleteJob.run(id).changes;
    }
    return deleted;
  });

  return {
    raw: db,
    recoverStaleJobs,
    listInterruptedQueuedJobIds,
    createJobWithFiles,
    transitionJob,
    saveCompletedAnalysis,
    purgeExpiredJobs,
    listExpiredJobs: (olderThanIso) => stmts.selectExpiredJobs.all(olderThanIso),
    listExpiredUploadedJobs: (olderThanIso) => stmts.selectExpiredUploadedJobs.all(olderThanIso),
    deleteJobsByIds,
    getJob: (id) => stmts.getJob.get(id) || null,
    getJobMeta: (id) => stmts.getJobMeta.get(id) || null,
    getJobFiles: (id) => stmts.getJobFiles.all(id),
    getJobFileById: (jobId, fileId) => stmts.getJobFileById.get(jobId, fileId) || null,
    listJobs: ({ limit = 50, offset = 0, status = '' } = {}) => {
      const safeLimit = Math.min(200, Math.max(1, Number(limit) || 50));
      const safeOffset = Math.max(0, Number(offset) || 0);
      if (status && JOB_STATUSES.includes(status)) {
        return stmts.listJobsByStatus.all({ status, limit: safeLimit, offset: safeOffset });
      }
      return stmts.listJobs.all({ limit: safeLimit, offset: safeOffset });
    },
    countJobs: ({ status = '' } = {}) => {
      if (status && JOB_STATUSES.includes(status)) {
        return stmts.countJobsByStatus.get(status).count;
      }
      return stmts.countJobs.get().count;
    },
    updateJobConfig: (id, config) => {
      stmts.updateConfigAndStage.run({
        id,
        config_json: JSON.stringify(config),
        updated_at: new Date().toISOString(),
      });
    },
    markJobQueued: (id) => {
      stmts.markQueued.run({ id, updated_at: new Date().toISOString() });
    },
    setManifestPath: (id, manifestPath) => {
      stmts.setManifestPath.run({ id, manifest_path: manifestPath, updated_at: new Date().toISOString() });
    },
    requestCancel: (id) => {
      stmts.setCancelRequested.run({ id, updated_at: new Date().toISOString() });
    },
    deleteJob: (id) => stmts.deleteJob.run(id).changes > 0,
    saveBenchmark: (config, report) => {
      const id = crypto.randomUUID();
      const createdAt = new Date().toISOString();
      stmts.insertBenchmark.run({
        id,
        created_at: createdAt,
        config_json: JSON.stringify(config),
        report_json: JSON.stringify(report),
      });
      return { id, createdAt, config, report };
    },
    listBenchmarks: (limit = 20) => {
      const safeLimit = Math.min(50, Math.max(1, Number(limit) || 20));
      return stmts.listBenchmarks.all(safeLimit).map((row) => ({
        id: row.id,
        createdAt: row.created_at,
        config: JSON.parse(row.config_json),
        report: JSON.parse(row.report_json),
      }));
    },
    ping: () => {
      if (closed || !db.open) return false;
      const row = db.prepare('SELECT 1 AS ok').get();
      return row && row.ok === 1;
    },
    close: () => {
      if (!closed && db.open) {
        db.close();
        closed = true;
      }
    },
  };
}

module.exports = {
  JOB_STATUSES,
  ALLOWED_TRANSITIONS,
  createSqliteStore,
};
