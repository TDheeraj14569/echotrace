const { test } = require('node:test');
const assert = require('node:assert/strict');
const { EventEmitter } = require('node:events');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const crypto = require('node:crypto');

const { createSqliteStore } = require('../database/sqlite');
const { createEngineService } = require('../services/engine');
const { validateAnalysisConfig } = require('../validation');

function createFakeChild() {
  const ee = new EventEmitter();
  ee.stderr = new EventEmitter();
  ee.stdout = new EventEmitter();
  ee.killed = false;
  ee.kill = () => {
    ee.killed = true;
    process.nextTick(() => ee.emit('close', null, 'SIGTERM'));
  };
  return ee;
}

function seedJob(store, dir, id) {
  const jobDir = path.join(dir, id);
  fs.mkdirSync(jobDir, { recursive: true });
  const filePath = path.join(jobDir, 'f_1.cpp');
  fs.writeFileSync(filePath, 'int main() { return 0; }');
  const now = new Date().toISOString();
  store.createJobWithFiles(
    {
      id,
      name: `Job ${id}`,
      status: 'pending',
      stage: 'queued',
      config_json: JSON.stringify(validateAnalysisConfig({})),
      manifest_path: null,
      storage_dir: jobDir,
      created_at: now,
      updated_at: now,
    },
    [
      {
        id: `f_${id}`,
        job_id: id,
        role: 'submission',
        display_path: 'main.cpp',
        original_name: 'main.cpp',
        disk_path: filePath,
        language: 'C++',
        size_bytes: 22,
        sha256: 'deadbeef',
      },
    ]
  );
}

test('Engine enforces bounded concurrency, cancels running process cleanly, and times out stalled jobs', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'echotrace-eng-'));
  const store = createSqliteStore(path.join(dir, 'eng.sqlite'));
  const children = [];

  const engine = createEngineService(
    {
      echotraceBin: 'fake-bin',
      maxConcurrentAnalyses: 1,
      analysisTimeoutMs: 60,
    },
    store,
    {
      spawn: () => {
        const child = createFakeChild();
        children.push(child);
        return child;
      },
    }
  );

  try {
    const job1 = crypto.randomUUID();
    const job2 = crypto.randomUUID();
    seedJob(store, dir, job1);
    seedJob(store, dir, job2);

    engine.enqueue(job1);
    engine.enqueue(job2);

    // Concurrency=1 -> only job1 spawns, job2 stays queued in pending
    assert.equal(children.length, 1);
    assert.equal(store.getJobMeta(job1).status, 'running');
    assert.equal(store.getJobMeta(job2).status, 'pending');
    assert.deepEqual(engine.stats(), { activeCount: 1, queuedCount: 1 });

    // Cancelling running job1 terminates child and starts job2
    const cancelRes = await engine.cancelJob(job1);
    assert.equal(cancelRes.ok, true);
    assert.equal(store.getJobMeta(job1).status, 'cancelled');
    assert.equal(children[0].killed, true);

    // Wait briefly for job2 timeout
    await new Promise((r) => setTimeout(r, 140));
    const j2Meta = store.getJobMeta(job2);
    assert.equal(j2Meta.status, 'failed');
    assert.match(j2Meta.error_message, /timeout/i);
  } finally {
    await engine.shutdown();
    store.close();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('Engine escalates SIGTERM-ignoring process to SIGKILL and handles error+close idempotently', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'echotrace-sigkill-'));
  const store = createSqliteStore(path.join(dir, 'eng.sqlite'));
  const stubbornChildren = [];
  let spawnNum = 0;

  const engine = createEngineService(
    {
      echotraceBin: 'fake-bin',
      maxConcurrentAnalyses: 1,
      analysisTimeoutMs: 5000,
      benchmarkTimeoutMs: 5000,
    },
    store,
    {
      spawn: () => {
        spawnNum += 1;
        const ee = new EventEmitter();
        ee.stderr = new EventEmitter();
        ee.stdout = new EventEmitter();
        ee.killed = false;
        ee.exitCode = null;
        ee.signalCode = null;
        ee.signals = [];
        const id = spawnNum;
        ee.kill = (sig = 'SIGTERM') => {
          ee.killed = true; // Set immediately like Node ChildProcess before actual exit!
          ee.signals.push(sig);
          if (sig === 'SIGKILL') {
            ee.signalCode = 'SIGKILL';
            process.nextTick(() => ee.emit('close', null, 'SIGKILL'));
          }
        };
        stubbornChildren.push(ee);
        if (id === 2) {
          // Simulate dual 'error' then 'close' events in same failure lifecycle
          process.nextTick(() => {
            ee.emit('error', new Error('ENOENT mock'));
            ee.emit('close', 1, null);
          });
        }
        return ee;
      },
    }
  );

  try {
    const job1 = crypto.randomUUID();
    const job2 = crypto.randomUUID();
    seedJob(store, dir, job1);
    seedJob(store, dir, job2);

    engine.enqueue(job1);
    engine.enqueue(job2);
    assert.equal(engine.stats().activeCount, 1);

    // Job1 ignores SIGTERM -> cancelJob must wait and escalate to SIGKILL after graceMs
    const cancelRes = await engine.cancelJob(job1);
    assert.equal(cancelRes.ok, true);
    assert.deepEqual(stubbornChildren[0].signals, ['SIGTERM', 'SIGKILL']);

    // Job2 emits both 'error' and 'close' -> activeCount must remain 0, never negative
    await new Promise((r) => setTimeout(r, 80));
    assert.equal(engine.stats().activeCount, 0);
    assert.equal(store.getJobMeta(job2).status, 'failed');

    // In-process exports render safely even after storage files disappear and neutralize CSV formulas
    const { validateSchema2Report, renderReportFromJson, csvSafeEscape } = require('../services/engine');
    assert.throws(() => validateSchema2Report({ schema_version: '2.0.0', version: '2.0.0', files: [], matches: [], summary: {} }));
    assert.equal(csvSafeEscape('=cmd|calc'), `"'=cmd|calc"`);

    const fakeReport = {
      schema_version: '2.0.0',
      version: '2.0.0',
      algorithm_version: 'test',
      timestamp: '2026-12-05T00:00:00Z',
      duration_ms: 5,
      parameters: { mode: 'indexed', similarity_mode: 'hybrid', k: 5, window: 4, threshold: 0 },
      summary: { files: 2, possible_pairs: 1, same_language_pairs: 1, candidate_pairs: 1, evaluated_pairs: 1, pruned_pairs: 0, highest_similarity: 90, average_similarity: 90, matches_above_threshold: 1 },
      files: [],
      matches: [{ rank: 1, file_a: '=bad.cpp', file_b: '<script>b.cpp', language: 'C++', similarity: 90, token_similarity: 90, ast_similarity: 90, hybrid_similarity: 90, weighted_similarity: 90, coverage_a: 90, coverage_b: 90, containment_a: 90, containment_b: 90, max_containment: 90, clone_type: 'Type 2', explanation: 'Match', fragments: [] }],
      graph: { nodes: [], edges: [], clusters: [] },
      warnings: [],
    };
    const csvOut = renderReportFromJson({ id: 'j', name: 'T' }, fakeReport, 'csv');
    assert.match(csvOut, /'=bad\.cpp/);
    const htmlOut = renderReportFromJson({ id: 'j', name: 'T' }, fakeReport, 'html');
    assert.match(htmlOut, /&lt;script&gt;b\.cpp/);

    // Verify concurrent runBenchmark calls serialize through bounded semaphore (never run 2 at once)
    const benchP1 = engine.runBenchmark({ files: 20, lines: 30, seed: 1, threshold: 35, similarityMode: 'hybrid', threads: 1 });
    const benchP2 = engine.runBenchmark({ files: 20, lines: 30, seed: 2, threshold: 35, similarityMode: 'hybrid', threads: 1 });
    const benchAll = Promise.allSettled([benchP1, benchP2]);
    assert.deepEqual(engine.benchmarkStats(), { activeBenchmarks: 1, queuedBenchmarks: 1 });
    // Release both stubborn benchmark children cleanly
    await new Promise((r) => setTimeout(r, 20));
    stubbornChildren.at(-1).emit('close', 1, null);
    await new Promise((r) => setTimeout(r, 20));
    stubbornChildren.at(-1).emit('close', 1, null);
    await benchAll;
    assert.deepEqual(engine.benchmarkStats(), { activeBenchmarks: 0, queuedBenchmarks: 0 });
  } finally {
    await engine.shutdown();
    store.close();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
