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
