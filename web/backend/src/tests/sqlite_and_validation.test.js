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
  assert.throws(() => sanitizeDisplayPath(`${'a/'.repeat(135)}main.cpp`), /maximum length/i);

  // Store queued vs uploaded recovery, filtered countJobs, retention purge, and idempotent close()
  const dir2 = makeTempDir('echotrace-ret-');
  const db2 = createSqliteStore(path.join(dir2, 'ret.sqlite'));
  try {
    const oldTs = '2020-01-01T00:00:00.000Z';
    const recentTs = new Date().toISOString();
    const idOldDone = crypto.randomUUID();
    const idQueued = crypto.randomUUID();
    const idUploaded = crypto.randomUUID();
    db2.createJobWithFiles({
      id: idOldDone, name: 'Old', status: 'completed', stage: 'done', config_json: '{}',
      manifest_path: null, storage_dir: dir2, created_at: oldTs, updated_at: oldTs,
    }, []);
    db2.createJobWithFiles({
      id: idQueued, name: 'Queued', status: 'pending', stage: 'queued', config_json: '{}',
      manifest_path: null, storage_dir: dir2, created_at: oldTs, updated_at: oldTs,
    }, []);
    db2.createJobWithFiles({
      id: idUploaded, name: 'Uploaded', status: 'pending', stage: 'uploaded', config_json: '{}',
      manifest_path: null, storage_dir: dir2, created_at: recentTs, updated_at: recentTs,
    }, []);

    assert.equal(db2.countJobs(), 3);
    assert.equal(db2.countJobs({ status: 'completed' }), 1);
    assert.equal(db2.countJobs({ status: 'pending' }), 2);
    assert.deepEqual(db2.listInterruptedQueuedJobIds(), [idQueued]);

    const expired = db2.purgeExpiredJobs('2025-01-01T00:00:00.000Z');
    assert.equal(expired.length, 1);
    assert.equal(expired[0].id, idOldDone);
    // Pending jobs must never be purged even if oldTs
    assert.equal(db2.countJobs(), 2);

    // Unstarted uploaded jobs expire without touching queued jobs
    const idOldUploaded = crypto.randomUUID();
    const uploadDirOld = path.join(dir2, 'old-upload');
    fs.mkdirSync(uploadDirOld, { recursive: true });
    db2.createJobWithFiles({
      id: idOldUploaded, name: 'OldUploaded', status: 'pending', stage: 'uploaded', config_json: '{}',
      manifest_path: null, storage_dir: uploadDirOld, created_at: oldTs, updated_at: oldTs,
    }, []);
    assert.deepEqual(
      db2.listExpiredUploadedJobs('2025-01-01T00:00:00.000Z').map((r) => r.id),
      [idOldUploaded]
    );
    const { cleanupExpiredJobsOnDisk } = require('../app');
    const removedCount = cleanupExpiredJobsOnDisk(db2, { jobRetentionDays: 30, uploadedJobExpiryMinutes: 60 });
    assert.equal(removedCount, 1);
    assert.equal(fs.existsSync(uploadDirOld), false);
    assert.equal(db2.getJobMeta(idOldUploaded), null);
    assert.ok(db2.getJobMeta(idQueued));

    db2.close();
    db2.close(); // Idempotent double-close check
  } finally {
    db2.close();
    fs.rmSync(dir2, { recursive: true, force: true });
  }

  // Non-loopback host binding guard + managed cloud PaaS detection
  const { createConfig, validateSecurityPosture } = require('../config');
  assert.doesNotThrow(() => validateSecurityPosture(createConfig({ host: '127.0.0.1' })));
  assert.throws(() => validateSecurityPosture(createConfig({ host: '0.0.0.0', managedPublicRuntime: false })), /Refusing to bind unauthenticated/);
  assert.doesNotThrow(() => validateSecurityPosture(createConfig({ host: '0.0.0.0', managedPublicRuntime: false, apiKey: 'ci-key' })));
  assert.doesNotThrow(() => validateSecurityPosture(createConfig({ host: '0.0.0.0', managedPublicRuntime: false, allowUnauthenticatedBind: true })));
  const renderCfg = createConfig({ host: '0.0.0.0', managedPublicRuntime: true });
  assert.doesNotThrow(() => validateSecurityPosture(renderCfg));
  assert.equal(renderCfg.trustProxy, 1);
  assert.equal(renderCfg.maxConcurrentAnalyses, 1);
});
