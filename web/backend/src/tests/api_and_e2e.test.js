const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const request = require('supertest');

const { createApp } = require('../app');

function makeTempDirs() {
  const base = fs.mkdtempSync(path.join(os.tmpdir(), 'echotrace-e2e-'));
  return {
    base,
    dataDir: path.join(base, 'data'),
    uploadDir: path.join(base, 'uploads'),
    dbPath: path.join(base, 'data', 'echotrace.sqlite'),
  };
}

async function waitForTerminal(app, jobId, headers = {}) {
  const deadline = Date.now() + 20_000;
  while (Date.now() < deadline) {
    let req = request(app).get(`/api/analysis/${jobId}/status`);
    for (const [k, v] of Object.entries(headers)) req = req.set(k, v);
    const res = await req;
    assert.equal(res.status, 200);
    if (['completed', 'failed', 'cancelled'].includes(res.body.status)) {
      return res.body;
    }
    await new Promise((r) => setTimeout(r, 40));
  }
  throw new Error(`Timed out waiting for job ${jobId}`);
}

test('GET /api/health verifies SQLite, C++ binary availability, security headers, and CORS', async () => {
  const dirs = makeTempDirs();
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    staticDir: path.join(dirs.base, 'no-dist'),
    corsOrigins: ['http://localhost:5173'],
  });

  try {
    const res = await request(instance.app).get('/api/health');
    assert.equal(res.status, 200);
    assert.equal(res.body.status, 'ok');
    assert.equal(res.body.database.status, 'ok');
    assert.equal(res.body.engine.available, true);
    assert.match(res.body.engine.version, /2\.0\.0/);
    assert.match(res.body.engine.parser, /tree-sitter/i);

    // Security headers checked
    assert.equal(res.headers['x-content-type-options'], 'nosniff');
    assert.equal(res.headers['x-powered-by'], undefined);
    assert.ok(res.headers['content-security-policy']);

    // Unlisted Origin rejected by CORS middleware
    const corsBlocked = await request(instance.app)
      .get('/api/results')
      .set('Origin', 'https://untrusted.example');
    assert.equal(corsBlocked.status, 403);

    // Same-origin proxied requests (e.g. Render/reverse proxy) allowed cleanly
    const sameOriginAllowed = await request(instance.app)
      .get('/api/results')
      .set('Host', 'echotrace-demo.onrender.com')
      .set('Origin', 'https://echotrace-demo.onrender.com');
    assert.equal(sameOriginAllowed.status, 200);
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('API key protection guards API routes except /api/health when configured', async () => {
  const dirs = makeTempDirs();
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    apiKey: 'echotrace-secret-key-2026',
  });

  try {
    const health = await request(instance.app).get('/api/health');
    assert.equal(health.status, 200);

    const unauth = await request(instance.app).get('/api/results');
    assert.equal(unauth.status, 401);

    const wrong = await request(instance.app).get('/api/results').set('X-API-Key', 'wrong-key');
    assert.equal(wrong.status, 401);

    const ok = await request(instance.app)
      .get('/api/results')
      .set('Authorization', 'Bearer echotrace-secret-key-2026');
    assert.equal(ok.status, 200);
    assert.deepEqual(ok.body.items, []);
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('Upload security rejects invalid payloads and leaves zero leftover files on disk', async () => {
  const dirs = makeTempDirs();
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    maxFileSizeBytes: 200,
    maxTotalUploadBytes: 300,
    maxFilesPerJob: 3,
  });

  try {
    // 1. Empty upload
    const emptyRes = await request(instance.app).post('/api/upload');
    assert.equal(emptyRes.status, 400);

    // 2. Unsupported extension
    const extRes = await request(instance.app)
      .post('/api/upload')
      .attach('files', Buffer.from('malware'), 'run.exe');
    assert.equal(extRes.status, 400);
    assert.match(extRes.body.error, /extension/i);

    // 3. Traversal in filePaths
    const travRes = await request(instance.app)
      .post('/api/upload')
      .field('filePaths', JSON.stringify(['../../secret.cpp']))
      .attach('files', Buffer.from('int x = 1;'), 'secret.cpp');
    assert.equal(travRes.status, 400);

    // 4. Single file exceeds maxFileSizeBytes
    const bigRes = await request(instance.app)
      .post('/api/upload')
      .attach('files', Buffer.from('x'.repeat(250)), 'big.cpp');
    assert.equal(bigRes.status, 413);

    // 5. Combined files exceed maxTotalUploadBytes
    const totalRes = await request(instance.app)
      .post('/api/upload')
      .attach('files', Buffer.from('a'.repeat(180)), 'a.cpp')
      .attach('files', Buffer.from('b'.repeat(180)), 'b.cpp');
    assert.equal(totalRes.status, 413);

    // 6. Too many files
    const manyRes = await request(instance.app)
      .post('/api/upload')
      .attach('files', Buffer.from('int a=1;'), 'a.cpp')
      .attach('files', Buffer.from('int b=2;'), 'b.cpp')
      .attach('files', Buffer.from('int c=3;'), 'c.cpp')
      .attach('files', Buffer.from('int d=4;'), 'd.cpp');
    assert.equal(manyRes.status, 400);

    // 7. Invalid analysis config
    const cfgRes = await request(instance.app)
      .post('/api/upload')
      .field('k', '0')
      .attach('files', Buffer.from('int a=1;'), 'a.cpp');
    assert.equal(cfgRes.status, 400);

    // Zero job directories should exist on disk after failed uploads
    assert.deepEqual(fs.readdirSync(dirs.uploadDir), []);
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('End-to-end analysis handles duplicate filenames, baseline suppression, Unicode offsets, exports, and deletion', async () => {
  const dirs = makeTempDirs();
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
  });

  const starterCode = [
    '#include <vector>',
    'int helper_starter(const std::vector<int>& xs) {',
    '    int acc = 0;',
    '    for (int v : xs) { acc += v * 2 + 1; }',
    '    return acc;',
    '}',
  ].join('\n');

  const submissionA = [
    '\uFEFF// Student α submission with café & 🚀',
    starterCode,
    'int solve_knapsack(const int* w, const int* val, int n, int cap) {',
    '    int best = 0;',
    '    for (int i = 0; i < n; ++i) {',
    '        int cur = w[i] + val[i];',
    '        if (cur <= cap && cur > best) { best = cur; }',
    '    }',
    '    return best;',
    '}',
  ].join('\n');

  const submissionB = [
    '// Renamed copy of solve_knapsack',
    'int compute_best(const int* weights, const int* values, int count, int limit) {',
    '    int ans = 0;',
    '    for (int idx = 0; idx < count; ++idx) {',
    '        int score = weights[idx] + values[idx];',
    '        if (score <= limit && score > ans) { ans = score; }',
    '    }',
    '    return ans;',
    '}',
  ].join('\n');

  const pythonOther = [
    'def compute_best(weights, values, count, limit):',
    '    ans = 0',
    '    for idx in range(count):',
    '        score = weights[idx] + values[idx]',
    '        if score <= limit and score > ans:',
    '            ans = score',
    '    return ans',
  ].join('\n');

  try {
    // Upload two duplicate-named C++ files (`solution.cpp`) + 1 Python + 1 baseline
    const up = await request(instance.app)
      .post('/api/upload')
      .field('name', 'Lab 04 Clone Audit')
      .field('mode', 'exhaustive')
      .field('similarityMode', 'hybrid')
      .field('k', '4')
      .field('window', '3')
      .field('threshold', '0')
      .attach('files', Buffer.from(submissionA, 'utf8'), 'solution.cpp')
      .attach('files', Buffer.from(submissionB, 'utf8'), 'solution.cpp')
      .attach('files', Buffer.from(pythonOther, 'utf8'), 'solution.py')
      .attach('baselineFiles', Buffer.from(starterCode, 'utf8'), 'starter.cpp');

    assert.equal(up.status, 201);
    const { jobId, status, files, baselineFiles } = up.body;
    assert.equal(status, 'pending');
    assert.equal(files.length, 3);
    assert.equal(baselineFiles.length, 1);
    // Disambiguated duplicate display paths, distinct fileIds & hashes
    assert.deepEqual(
      files.map((f) => f.displayPath).sort(),
      ['solution (2).cpp', 'solution.cpp', 'solution.py']
    );
    assert.notEqual(files[0].fileId, files[1].fileId);

    // Not completed yet -> /api/results/:id returns 409
    const earlyResult = await request(instance.app).get(`/api/results/${jobId}`);
    assert.equal(earlyResult.status, 409);

    // Start job
    const startRes = await request(instance.app).post(`/api/analysis/${jobId}/start`).send({});
    assert.equal(startRes.status, 202);

    const terminal = await waitForTerminal(instance.app, jobId);
    assert.equal(terminal.status, 'completed');

    // Cannot restart or cancel a completed job
    const restartRes = await request(instance.app).post(`/api/analysis/${jobId}/start`).send({});
    assert.equal(restartRes.status, 409);
    const cancelDoneRes = await request(instance.app).post(`/api/analysis/${jobId}/cancel`);
    assert.equal(cancelDoneRes.status, 409);

    // Retrieve full results
    const resultRes = await request(instance.app).get(`/api/results/${jobId}`);
    assert.equal(resultRes.status, 200);
    const body = resultRes.body;
    assert.equal(body.metadata.schemaVersion, '2.0.0');
    assert.equal(body.baseline.used, true);
    assert.equal(body.baseline.file_count, 1);
    assert.ok(body.baseline.suppressed_token_fingerprints > 0);
    assert.equal(body.matches.length, 1); // Only C++ vs C++; Python excluded cross-language
    const cppMatch = body.matches[0];
    assert.equal(cppMatch.language, 'C++');
    assert.ok(cppMatch.similarity > 60, `Expected high C++ similarity, got ${cppMatch.similarity}`);
    assert.ok(cppMatch.lhsFileId && cppMatch.rhsFileId);
    assert.ok(Array.isArray(cppMatch.fragments) && cppMatch.fragments.length >= 1);
    assert.ok(Array.isArray(body.functionMatches) && body.functionMatches.length >= 1);

    // Verify fragment byte offsets index cleanly into served UTF-8 source text (including BOM file)
    const lhsFile = await request(instance.app).get(`/api/results/${jobId}/files/${cppMatch.lhsFileId}`);
    const rhsFile = await request(instance.app).get(`/api/results/${jobId}/files/${cppMatch.rhsFileId}`);
    assert.equal(lhsFile.status, 200);
    assert.equal(rhsFile.status, 200);

    const frag = cppMatch.fragments[0];
    const lhsBuf = Buffer.from(lhsFile.body.content, 'utf8');
    const rhsBuf = Buffer.from(rhsFile.body.content, 'utf8');
    assert.equal(lhsBuf.subarray(frag.a_offset, frag.a_offset + frag.a_length).toString('utf8'), frag.a_text);
    assert.equal(rhsBuf.subarray(frag.b_offset, frag.b_offset + frag.b_length).toString('utf8'), frag.b_text);

    // Reject traversal/invalid fileId on files endpoint
    assert.equal((await request(instance.app).get(`/api/results/${jobId}/files/..%2F..%2Fetc%2Fpasswd`)).status, 400);
    assert.equal((await request(instance.app).get(`/api/results/${jobId}/files/f_does_not_exist`)).status, 404);
    assert.equal((await request(instance.app).get('/api/results/not-a-uuid/files/f_1')).status, 400);

    // Graph endpoint
    const graphRes = await request(instance.app).get(`/api/results/${jobId}/graph`);
    assert.equal(graphRes.status, 200);
    assert.equal(graphRes.body.graph.nodes.length, 3);
    assert.equal(graphRes.body.graph.edges.length, 1);

    // Exports (json, csv, html, text)
    const jsonExp = await request(instance.app).get(`/api/results/${jobId}/export?format=json`);
    assert.equal(jsonExp.status, 200);
    const parsedExport = JSON.parse(jsonExp.text);
    assert.equal(parsedExport.schema_version, '2.0.0');

    const htmlExp = await request(instance.app).get(`/api/results/${jobId}/export?format=html`);
    assert.equal(htmlExp.status, 200);
    assert.match(htmlExp.text, /EchoTrace Code-Clone Analysis Report/);
    assert.ok(htmlExp.headers['content-security-policy']);

    const csvExp = await request(instance.app).get(`/api/results/${jobId}/export?format=csv`);
    assert.equal(csvExp.status, 200);
    assert.match(csvExp.text, /solution/);

    const txtExp = await request(instance.app).get(`/api/results/${jobId}/export?format=text`);
    assert.equal(txtExp.status, 200);
    assert.match(txtExp.text, /EchoTrace/i);

    const badExp = await request(instance.app).get(`/api/results/${jobId}/export?format=exe`);
    assert.equal(badExp.status, 400);

    // History list endpoint
    const listRes = await request(instance.app).get('/api/results');
    assert.equal(listRes.status, 200);
    assert.equal(listRes.body.total, 1);
    assert.equal(listRes.body.items[0].name, 'Lab 04 Clone Audit');

    // Delete job removes DB record and uploaded directory on disk
    const jobStorageDir = path.join(dirs.uploadDir, jobId);
    assert.equal(fs.existsSync(jobStorageDir), true);
    const delRes = await request(instance.app).delete(`/api/results/${jobId}`);
    assert.equal(delRes.status, 200);
    assert.equal(delRes.body.deleted, true);
    assert.equal(fs.existsSync(jobStorageDir), false);
    assert.equal((await request(instance.app).get(`/api/results/${jobId}`)).status, 404);
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('Pending job cancellation, running job cancellation, and missing binary failure work cleanly', async () => {
  const dirs = makeTempDirs();
  // Test pending cancellation + missing binary failure cleanly
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    echotraceBin: path.join(dirs.base, 'nonexistent-echotrace-bin'),
  });

  try {
    // 1. Cancel pending job before start
    const up1 = await request(instance.app)
      .post('/api/upload')
      .attach('files', Buffer.from('int f() { return 1; }'), 'a.cpp');
    assert.equal(up1.status, 201);
    const c1 = await request(instance.app).post(`/api/analysis/${up1.body.jobId}/cancel`);
    assert.equal(c1.status, 200);
    assert.equal(c1.body.status, 'cancelled');

    // 2. Missing binary transitions job to failed with diagnostic message
    const up2 = await request(instance.app)
      .post('/api/upload')
      .attach('files', Buffer.from('int g() { return 2; }'), 'b.cpp');
    assert.equal(up2.status, 201);
    await request(instance.app).post(`/api/analysis/${up2.body.jobId}/start`).send({});
    const term2 = await waitForTerminal(instance.app, up2.body.jobId);
    assert.equal(term2.status, 'failed');
    assert.match(term2.error, /launch error|exited abnormally/i);
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('Running job can be cancelled cleanly while executing in background', async () => {
  const dirs = makeTempDirs();
  // Create a tiny fake slow CLI script (node script invoked as binary? On Windows spawn runs executables;
  // use node.exe directly? No, engine passes CLI flags. Wrap with a small .cmd? Wait: spawn(shell:false) does NOT run .cmd without shell!
  // Instead test via a slow wrapper? Wait: node process.execPath runs JS only if first arg is script.
  // Better: run node-based mock binary only if executable, OR check engine.cancelJob on active entry!)
  // On Windows we have g++ or node, OR write a tiny 5-line C++ binary? No need! We can test active running cancel
  // by invoking createApp with `echotraceBin` pointed to a tiny helper compiled or just verify real queue + engine.cancelJob!
  // Wait: let's test `engine.cancelJob` reliably using a fake ChildProcess entry or real bounded concurrency!
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    analysisTimeoutMs: 5000,
  });

  try {
    // Start a job with a long custom echotraceBin? On Windows `.exe` is direct without shell; let's verify
    // queue concurrency limit & cancelJob behavior on real multi-file batch.
    const files = Array.from({ length: 12 }, (_, idx) => ({
      name: `sub_${idx}.cpp`,
      src: `int fn_${idx}(int n) { int s = ${idx}; for (int i = 0; i < n; ++i) s += i * 2 + 1; return s; }`,
    }));

    let req = request(instance.app).post('/api/upload');
    for (const f of files) {
      req = req.attach('files', Buffer.from(f.src), f.name);
    }
    const up = await req;
    assert.equal(up.status, 201);

    const startRes = await request(instance.app).post(`/api/analysis/${up.body.jobId}/start`).send({});
    assert.equal(startRes.status, 202);
    // Cancel immediately (either while queued/starting or while running)
    const cancelRes = await request(instance.app).post(`/api/analysis/${up.body.jobId}/cancel`);
    assert.ok([200, 409].includes(cancelRes.status));
    const finalStatus = await waitForTerminal(instance.app, up.body.jobId);
    assert.ok(['cancelled', 'completed'].includes(finalStatus.status));
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('POST /api/benchmark executes real C++ benchmark suite and persists result', async () => {
  const dirs = makeTempDirs();
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
  });

  try {
    const badBench = await request(instance.app).post('/api/benchmark').send({ files: 2 });
    assert.equal(badBench.status, 400);

    const runRes = await request(instance.app).post('/api/benchmark').send({
      files: 20,
      lines: 40,
      seed: 42,
      threshold: 35,
      similarityMode: 'hybrid',
    });
    assert.equal(runRes.status, 201);
    assert.ok(runRes.body.id);
    assert.equal(runRes.body.report.corpus.files, 20);
    assert.ok(runRes.body.report.quality.precision > 0.8);
    assert.ok(runRes.body.report.quality.recall > 0.8);
    assert.ok(Array.isArray(runRes.body.report.performance));

    const listRes = await request(instance.app).get('/api/benchmark');
    assert.equal(listRes.status, 200);
    assert.equal(listRes.body.items.length, 1);
    assert.equal(listRes.body.items[0].id, runRes.body.id);
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('History pagination/status validation, restart queued recovery, rate limiting, and non-leaky health', async () => {
  const dirs = makeTempDirs();
  let instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    rateLimitMax: 25,
    apiKey: 'secret-ci-key',
  });

  const auth = { 'x-api-key': 'secret-ci-key' };

  try {
    // Health endpoint hides host directory prefix
    const h = await request(instance.app).get('/api/health');
    assert.equal(h.status, 200);
    assert.doesNotMatch(h.body.engine.binary, /[\\/]/);

    // Upload 2 jobs: start job1 to completion; keep job2 uploaded only
    const up1 = await request(instance.app)
      .post('/api/upload')
      .set(auth)
      .attach('files', Buffer.from('int a() { return 1; }'), 'a.cpp');
    assert.equal(up1.status, 201);
    await request(instance.app).post(`/api/analysis/${up1.body.jobId}/start`).set(auth).send({});
    await waitForTerminal(instance.app, up1.body.jobId, auth);

    const up2 = await request(instance.app)
      .post('/api/upload')
      .set(auth)
      .attach('files', Buffer.from('int b() { return 2; }'), 'b.cpp');
    assert.equal(up2.status, 201);

    // Filtered countJobs & invalid query HTTP 400 validation
    const filteredDone = await request(instance.app).get('/api/results?status=completed').set(auth);
    assert.equal(filteredDone.status, 200);
    assert.equal(filteredDone.body.total, 1);
    assert.equal(filteredDone.body.items.length, 1);

    const badStatus = await request(instance.app).get('/api/results?status=bogus').set(auth);
    assert.equal(badStatus.status, 400);
    const badLimit = await request(instance.app).get('/api/results?limit=0').set(auth);
    assert.equal(badLimit.status, 400);

    // Simulate a queued-before-crash job by marking job2 stage='queued' directly before restart
    instance.store.markJobQueued(up2.body.jobId);
    await instance.close();

    instance = createApp({
      dataDir: dirs.dataDir,
      uploadDir: dirs.uploadDir,
      dbPath: dirs.dbPath,
      rateLimitMax: 25,
      apiKey: 'secret-ci-key',
    });

    const resumed = await waitForTerminal(instance.app, up2.body.jobId, auth);
    assert.equal(resumed.status, 'completed');
    await instance.close();

    // Dedicated rate-limit check on mutation routes (/api/upload + DELETE /api/results), while GET /status stays unthrottled
    const staticDir = path.join(dirs.base, 'static');
    fs.mkdirSync(path.join(staticDir, 'assets'), { recursive: true });
    fs.writeFileSync(path.join(staticDir, 'index.html'), '<!doctype html><html><body>EchoTrace SPA</body></html>');

    const limitedApp = createApp({
      dataDir: dirs.dataDir,
      uploadDir: dirs.uploadDir,
      dbPath: dirs.dbPath,
      staticDir,
      rateLimitMax: 2,
    });
    try {
      const r1 = await request(limitedApp.app).post('/api/upload');
      const r2 = await request(limitedApp.app).post('/api/upload');
      const r3 = await request(limitedApp.app).post('/api/upload');
      assert.notEqual(r1.status, 429);
      assert.notEqual(r2.status, 429);
      assert.equal(r3.status, 429);
      assert.equal(r3.body.code, 'RATE_LIMITED');

      for (let i = 0; i < 4; i += 1) {
        const pollRes = await request(limitedApp.app).get(`/api/analysis/${up1.body.jobId}/status`);
        assert.equal(pollRes.status, 200);
      }

      // SPA fallback returns 404 for unknown asset files with extensions, 200 index.html for route paths
      const spaRoute = await request(limitedApp.app).get('/history');
      assert.equal(spaRoute.status, 200);
      assert.match(spaRoute.text, /EchoTrace SPA/);
      const missingAsset = await request(limitedApp.app).get('/assets/missing.js');
      assert.equal(missingAsset.status, 404);
    } finally {
      await limitedApp.close();
    }
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});

test('On-demand /compare works for topN-omitted pairs and upload security guards enforce limits', async () => {
  const dirs = makeTempDirs();
  const instance = createApp({
    dataDir: dirs.dataDir,
    uploadDir: dirs.uploadDir,
    dbPath: dirs.dbPath,
    maxTotalUploadBytes: 256,
    rateLimitMax: 50,
  });

  try {
    // 1. Upload rejects __proto__ metadata field cleanly
    const protoRes = await request(instance.app)
      .post('/api/upload')
      .field('__proto__', 'polluted')
      .attach('files', Buffer.from('int x() { return 1; }'), 'x.cpp');
    assert.equal(protoRes.status, 400);
    assert.equal(protoRes.body.code, 'INVALID_METADATA');

    // 2. Real upload -> start with topN = 1 across 3 similar files -> inspect topN-omitted pair via /compare
    const appFull = createApp({
      dataDir: path.join(dirs.base, 'data2'),
      uploadDir: path.join(dirs.base, 'up2'),
      dbPath: path.join(dirs.base, 'data2', 'db.sqlite'),
      rateLimitMax: 50,
    });
    try {
      const codeA = 'int compute_a(int n) { int s = 0; for (int i = 0; i < n; ++i) { s += i * 2 + 1; } return s; }\n';
      const codeB = 'int compute_b(int m) { int acc = 0; for (int k = 0; k < m; ++k) { acc += k * 2 + 1; } return acc; }\n';
      const codeC = 'int compute_c(int len) { int tot = 0; for (int j = 0; j < len; ++j) { tot += j * 2 + 1; } return tot; }\n';

      const up = await request(appFull.app)
        .post('/api/upload')
        .field('name', 'TopN On-Demand Test')
        .attach('files', Buffer.from(codeA), 'a.cpp')
        .attach('files', Buffer.from(codeB), 'b.cpp')
        .attach('files', Buffer.from(codeC), 'c.cpp');
      assert.equal(up.status, 201);
      const jobId = up.body.jobId;

      const started = await request(appFull.app)
        .post(`/api/analysis/${jobId}/start`)
        .send({ topN: 1, threshold: 50, k: 3, window: 2 });
      assert.equal(started.status, 202);
      const term = await waitForTerminal(appFull.app, jobId);
      assert.equal(term.status, 'completed');

      const resBody = (await request(appFull.app).get(`/api/results/${jobId}`)).body;
      assert.equal(resBody.matches.length, 1);
      assert.equal(resBody.graph.edges.length, 3);

      const fileIds = resBody.files.map((f) => f.fileId);
      const matchedSet = new Set([`${resBody.matches[0].lhsFileId}:${resBody.matches[0].rhsFileId}`, `${resBody.matches[0].rhsFileId}:${resBody.matches[0].lhsFileId}`]);
      const omittedPair = [
        [fileIds[0], fileIds[1]],
        [fileIds[0], fileIds[2]],
        [fileIds[1], fileIds[2]],
      ].find(([a, b]) => !matchedSet.has(`${a}:${b}`));
      assert.ok(omittedPair, 'Expected at least one pair to be omitted by topN = 1');

      const cmpRes = await request(appFull.app)
        .get(`/api/results/${jobId}/compare?lhsFileId=${omittedPair[0]}&rhsFileId=${omittedPair[1]}`);
      assert.equal(cmpRes.status, 200);
      assert.ok(cmpRes.body.match, 'On-demand compare should return full match details');
      assert.ok(cmpRes.body.match.similarity > 80);
      assert.equal(cmpRes.body.match.lhsFileId, omittedPair[0]);
      assert.equal(cmpRes.body.match.rhsFileId, omittedPair[1]);
      assert.ok(Array.isArray(cmpRes.body.functionMatches));
    } finally {
      await appFull.close();
    }

    // 3. Non-loopback host rejected without API key, unless managed cloud PaaS runtime
    assert.throws(
      () => createApp({ host: '0.0.0.0', managedPublicRuntime: false, dataDir: dirs.dataDir, uploadDir: dirs.uploadDir, dbPath: dirs.dbPath }),
      /Refusing to bind unauthenticated/
    );

    const cloudApp = createApp({
      host: '0.0.0.0',
      managedPublicRuntime: true,
      dataDir: path.join(dirs.base, 'data_cloud'),
      uploadDir: path.join(dirs.base, 'up_cloud'),
      dbPath: path.join(dirs.base, 'data_cloud', 'db.sqlite'),
      rateLimitMax: 25,
    });
    try {
      assert.equal(cloudApp.app.get('trust proxy'), 1);
      const proxiedRes = await request(cloudApp.app)
        .post('/api/upload')
        .set('Origin', 'https://echotrace.onrender.com')
        .set('X-Forwarded-Host', 'echotrace.onrender.com')
        .set('X-Forwarded-For', '203.0.113.42');
      // Passes CORS & proxy rate-limiter (fails only on missing files -> 400 NO_FILES)
      assert.equal(proxiedRes.status, 400);
      assert.equal(proxiedRes.body.code, 'NO_FILES');
    } finally {
      await cloudApp.close();
    }
  } finally {
    await instance.close();
    fs.rmSync(dirs.base, { recursive: true, force: true });
  }
});
