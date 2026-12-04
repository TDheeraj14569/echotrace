const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const crypto = require('node:crypto');

const { createSqliteStore } = require('../database/sqlite');
const {
  sanitizeDisplayPath,
  disambiguateDisplayPath,
  validateAnalysisConfig,
  validateBenchmarkConfig,
} = require('../validation');
const { isPathInside } = require('../routes/results');

function makeTempDir(prefix) {
  return fs.mkdtempSync(path.join(os.tmpdir(), prefix));
}

test('SQLite store configures WAL, foreign keys, migrations, and cascade deletes', () => {
  const dir = makeTempDir('echotrace-sql-');
  const dbPath = path.join(dir, 'test.sqlite');
  const store = createSqliteStore(dbPath);
  try {
    assert.equal(store.raw.pragma('journal_mode', { simple: true }), 'wal');
    assert.equal(store.raw.pragma('foreign_keys', { simple: true }), 1);
    const mig = store.raw.prepare('SELECT version FROM schema_migrations WHERE version = 1').get();
    assert.equal(mig.version, 1);

    const jobId = crypto.randomUUID();
    const now = new Date().toISOString();
    store.createJobWithFiles(
      {
        id: jobId,
        name: 'Test job',
        status: 'pending',
        stage: 'queued',
        config_json: JSON.stringify(validateAnalysisConfig({})),
        manifest_path: null,
        storage_dir: path.join(dir, jobId),
        created_at: now,
        updated_at: now,
      },
      [
        {
          id: 'f_1',
          job_id: jobId,
          role: 'submission',
          display_path: 'main.cpp',
          original_name: 'main.cpp',
          disk_path: path.join(dir, jobId, 'f_1.cpp'),
          language: 'C++',
          size_bytes: 12,
          sha256: 'abc',
        },
      ]
    );

    assert.equal(store.getJobFiles(jobId).length, 1);
    assert.equal(store.deleteJob(jobId), true);
    assert.equal(store.getJobFiles(jobId).length, 0);
  } finally {
    store.close();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('SQLite store refuses to wipe a corrupted database file', () => {
  const dir = makeTempDir('echotrace-corrupt-');
  const dbPath = path.join(dir, 'corrupt.sqlite');
  const sentinel = Buffer.from('THIS_IS_CORRUPTED_DATA_DO_NOT_WIPE', 'utf8');
  fs.writeFileSync(dbPath, sentinel);

  try {
    assert.throws(() => createSqliteStore(dbPath), /Refusing to open or overwrite SQLite database/);
    const after = fs.readFileSync(dbPath);
    assert.deepEqual(after, sentinel);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('SQLite store enforces state machine transitions and recovers stale running jobs', () => {
  const dir = makeTempDir('echotrace-sm-');
  const dbPath = path.join(dir, 'sm.sqlite');
  let store = createSqliteStore(dbPath);
  const runningJobId = crypto.randomUUID();
  const pendingJobId = crypto.randomUUID();
  const now = new Date().toISOString();

  try {
    store.createJobWithFiles(
      {
        id: runningJobId,
        name: 'Interrupted job',
        status: 'pending',
        stage: 'queued',
        config_json: '{}',
        manifest_path: null,
        storage_dir: dir,
        created_at: now,
        updated_at: now,
      },
      []
    );
    store.createJobWithFiles(
      {
        id: pendingJobId,
        name: 'Waiting job',
        status: 'pending',
        stage: 'queued',
        config_json: '{}',
        manifest_path: null,
        storage_dir: dir,
        created_at: now,
        updated_at: now,
      },
      []
    );

    assert.equal(store.transitionJob(runningJobId, 'running').ok, true);
    // Cannot jump from completed back to running, or cancelled to running
    assert.equal(store.transitionJob(pendingJobId, 'completed').ok, false);
    assert.equal(store.transitionJob(pendingJobId, 'cancelled').ok, true);
    assert.equal(store.transitionJob(pendingJobId, 'running').ok, false);
    store.close();

    // Simulate restart
    store = createSqliteStore(dbPath);
    const recovered = store.recoverStaleJobs();
    assert.equal(recovered, 1);
    const recoveredRow = store.getJobMeta(runningJobId);
    assert.equal(recoveredRow.status, 'failed');
    assert.match(recoveredRow.error_message, /interrupted/i);
    assert.equal(store.getJobMeta(pendingJobId).status, 'cancelled');
  } finally {
    store.close();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('Validation sanitizes paths, disambiguates duplicates, and rejects bad configs', () => {
  assert.throws(() => sanitizeDisplayPath('../../etc/passwd.cpp'), /traversal/i);
  assert.throws(() => sanitizeDisplayPath('bad\0file.py'), /NUL/i);
  assert.throws(() => sanitizeDisplayPath('payload.exe'), /Unsupported file extension/i);
  assert.deepEqual(sanitizeDisplayPath('C:\\Users\\demo\\main.cpp'), {
    displayPath: 'Users/demo/main.cpp',
    ext: '.cpp',
  });

  const used = new Set();
  assert.equal(disambiguateDisplayPath('dir/solution.cpp', used), 'dir/solution.cpp');
  assert.equal(disambiguateDisplayPath('dir/solution.cpp', used), 'dir/solution (2).cpp');
  assert.equal(disambiguateDisplayPath('dir/solution.cpp', used), 'dir/solution (3).cpp');

  const cfg = validateAnalysisConfig({
    k: '6',
    window: 5,
    mode: 'exhaustive',
    similarityMode: 'ast',
    headerLanguage: 'cpp',
    weightToken: 0.25,
    weightAst: 0.75,
    normalize: 'false',
  });
  assert.equal(cfg.k, 6);
  assert.equal(cfg.window, 5);
  assert.equal(cfg.mode, 'exhaustive');
  assert.equal(cfg.similarityMode, 'ast');
  assert.equal(cfg.headerLanguage, 'cpp');
  assert.equal(cfg.normalize, false);

  assert.throws(() => validateAnalysisConfig({ k: 0 }), /between 1 and 20/);
  assert.throws(() => validateAnalysisConfig({ threshold: 101 }), /between 0 and 100/);
  assert.throws(() => validateAnalysisConfig({ mode: 'magic' }), /indexed, exhaustive/);
  assert.throws(() => validateAnalysisConfig({ weightToken: 0, weightAst: 0 }), /greater than 0/);
  assert.throws(() => validateBenchmarkConfig({ files: 5 }), /between 10 and 200/);

  assert.equal(isPathInside('/tmp/job1', '/tmp/job1/submissions/a.cpp'), true);
  assert.equal(isPathInside('/tmp/job1', '/tmp/job1/../job2/a.cpp'), false);
});
