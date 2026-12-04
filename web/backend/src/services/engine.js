const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { execFile, spawn } = require('node:child_process');
const { HttpError } = require('../validation');

function writeFileAtomic(targetPath, content) {
  fs.mkdirSync(path.dirname(targetPath), { recursive: true });
  const tmpPath = `${targetPath}.${crypto.randomBytes(6).toString('hex')}.tmp`;
  fs.writeFileSync(tmpPath, content, 'utf8');
  fs.renameSync(tmpPath, targetPath);
}

function parseVersionOutput(stdout) {
  const lines = String(stdout || '').split(/\r?\n/);
  const first = (lines[0] || '').trim();
  const findVal = (prefix) => {
    const line = lines.find((l) => l.startsWith(prefix));
    return line ? line.slice(prefix.length).trim() : '';
  };
  return {
    banner: first,
    version: first.replace(/^EchoTrace\s+/i, '') || 'unknown',
    algorithmVersion: findVal('Algorithm:'),
    schemaVersion: findVal('Schema:'),
    parser: findVal('Parser:'),
    languages: findVal('Languages:'),
  };
}

function buildCliArgs(manifestPath, config, outputPath, format = 'json') {
  const args = [
    'analyze',
    '--manifest', manifestPath,
    '--format', format,
    '--k', String(config.k),
    '--window', String(config.window),
    '--threshold', String(config.threshold),
    '--top', String(config.topN),
    '--threads', String(config.threads),
    '--mode', config.mode,
    '--similarity', config.similarityMode,
    '--weights', `${config.weightToken},${config.weightAst}`,
    '--header-language', config.headerLanguage,
    '--output', outputPath,
  ];
  if (!config.normalize) {
    args.push('--no-normalize');
  }
  return args;
}

function validateSchema2Report(report) {
  if (!report || typeof report !== 'object') {
    throw new Error('Engine output is not a JSON object');
  }
  if (report.schema_version !== '2.0.0') {
    throw new Error(`Unexpected engine schema_version '${report.schema_version}' (expected '2.0.0')`);
  }
  if (!Array.isArray(report.files) || !Array.isArray(report.matches) || !report.summary) {
    throw new Error('Engine JSON report is missing required files, matches, or summary sections');
  }
  if (!report.graph || !Array.isArray(report.graph.nodes) || !Array.isArray(report.graph.edges)) {
    throw new Error('Engine JSON report is missing required graph section');
  }
}

function createEngineService(config, store, deps = {}) {
  const spawnFn = deps.spawn || spawn;
  const execFileFn = deps.execFile || execFile;
  const queue = [];
  const activeProcesses = new Map(); // jobId -> { child, cancelled, timedOut, waitExit }
  let activeCount = 0;

  async function verifyBinary() {
    return new Promise((resolve) => {
      execFileFn(
        config.echotraceBin,
        ['--version'],
        { timeout: 5000, windowsHide: true, shell: false, maxBuffer: 256 * 1024 },
        (err, stdout, stderr) => {
          if (err) {
            resolve({
              available: false,
              binary: config.echotraceBin,
              error: err.message || String(stderr || ''),
            });
            return;
          }
          const parsed = parseVersionOutput(stdout);
          resolve({
            available: true,
            binary: config.echotraceBin,
            ...parsed,
          });
        }
      );
    });
  }

  function spawnEngine(args, timeoutMs) {
    return new Promise((resolve, reject) => {
      const child = spawnFn(config.echotraceBin, args, {
        shell: false,
        windowsHide: true,
        stdio: ['ignore', 'pipe', 'pipe'],
      });

      const stdoutChunks = [];
      const stderrChunks = [];
      let stdoutLen = 0;
      let stderrLen = 0;
      const MAX_CAPTURE = 512 * 1024;
      let timedOut = false;

      const timer = setTimeout(() => {
        timedOut = true;
        try {
          child.kill('SIGTERM');
          setTimeout(() => {
            if (!child.killed) child.kill('SIGKILL');
          }, 1500).unref();
        } catch (_) {
          // Process already exited.
        }
      }, timeoutMs);
      timer.unref();

      child.stdout.on('data', (chunk) => {
        if (stdoutLen < MAX_CAPTURE) {
          stdoutChunks.push(chunk);
          stdoutLen += chunk.length;
        }
      });
      child.stderr.on('data', (chunk) => {
        if (stderrLen < MAX_CAPTURE) {
          stderrChunks.push(chunk);
          stderrLen += chunk.length;
        }
      });

      child.on('error', (err) => {
        clearTimeout(timer);
        reject(new HttpError(500, `Failed to execute EchoTrace engine: ${err.message}`, 'ENGINE_EXEC_ERROR'));
      });

      child.on('close', (code, signal) => {
        clearTimeout(timer);
        const stdout = Buffer.concat(stdoutChunks).toString('utf8');
        const stderr = Buffer.concat(stderrChunks).toString('utf8');
        if (timedOut) {
          reject(new HttpError(504, `Engine execution timed out after ${timeoutMs} ms`, 'ENGINE_TIMEOUT'));
          return;
        }
        if (code !== 0) {
          reject(new HttpError(500, `Engine exited with code ${code} (${signal || 'none'}): ${stderr.trim() || stdout.trim()}`, 'ENGINE_FAILED'));
          return;
        }
        resolve({ stdout, stderr });
      });
    });
  }

  function writeJobManifest(job, files) {
    const submissions = files
      .filter((f) => f.role === 'submission')
      .map((f) => ({ path: f.disk_path, display: f.display_path }));
    const baseline = files
      .filter((f) => f.role === 'baseline')
      .map((f) => ({ path: f.disk_path, display: f.display_path }));

    const manifestPath = path.join(job.storage_dir, 'manifest.json');
    writeFileAtomic(manifestPath, JSON.stringify({ files: submissions, baseline }, null, 2));
    store.setManifestPath(job.id, manifestPath);
    return manifestPath;
  }

  function runJob(jobId) {
    const job = store.getJobMeta(jobId);
    if (!job || job.status !== 'pending' || job.cancel_requested) {
      return;
    }

    const transition = store.transitionJob(jobId, 'running', { stage: 'parsing_and_comparing' });
    if (!transition.ok) {
      return;
    }

    const files = store.getJobFiles(jobId);
    if (!files.some((f) => f.role === 'submission')) {
      store.transitionJob(jobId, 'failed', {
        stage: 'failed',
        errorMessage: 'No submission files attached to analysis job',
      });
      return;
    }

    let manifestPath;
    try {
      manifestPath = writeJobManifest(job, files);
    } catch (err) {
      store.transitionJob(jobId, 'failed', {
        stage: 'failed',
        errorMessage: `Failed to write analysis manifest: ${err.message}`,
      });
      return;
    }

    const cfg = JSON.parse(job.config_json);
    const reportPath = path.join(job.storage_dir, 'report.json');
    const args = buildCliArgs(manifestPath, cfg, reportPath, 'json');

    activeCount += 1;
    const child = spawnFn(config.echotraceBin, args, {
      shell: false,
      windowsHide: true,
      stdio: ['ignore', 'pipe', 'pipe'],
    });

    const stderrChunks = [];
    let stderrLen = 0;
    let resolveExit;
    const waitExit = new Promise((r) => {
      resolveExit = r;
    });

    const entry = { child, cancelled: false, timedOut: false, waitExit };
    activeProcesses.set(jobId, entry);

    const timer = setTimeout(() => {
      entry.timedOut = true;
      try {
        child.kill('SIGTERM');
        setTimeout(() => {
          if (!child.killed) child.kill('SIGKILL');
        }, 1500).unref();
      } catch (_) {
        // Already exited.
      }
    }, config.analysisTimeoutMs);
    timer.unref();

    child.stderr.on('data', (chunk) => {
      if (stderrLen < 64 * 1024) {
        stderrChunks.push(chunk);
        stderrLen += chunk.length;
      }
    });

    const finishWorker = () => {
      clearTimeout(timer);
      activeProcesses.delete(jobId);
      activeCount = Math.max(0, activeCount - 1);
      resolveExit();
      drainQueue();
    };

    child.on('error', (err) => {
      if (!entry.cancelled) {
        store.transitionJob(jobId, 'failed', {
          stage: 'failed',
          errorMessage: `Engine launch error: ${err.message}`,
        });
      }
      finishWorker();
    });

    child.on('close', (code) => {
      if (entry.cancelled) {
        store.transitionJob(jobId, 'cancelled', {
          stage: 'cancelled',
          errorMessage: 'Cancelled by user request',
          cancelRequested: true,
        });
        finishWorker();
        return;
      }

      if (entry.timedOut) {
        store.transitionJob(jobId, 'failed', {
          stage: 'timed_out',
          errorMessage: `Analysis exceeded timeout of ${config.analysisTimeoutMs} ms`,
        });
        finishWorker();
        return;
      }

      if (code !== 0) {
        const stderr = Buffer.concat(stderrChunks).toString('utf8').trim();
        store.transitionJob(jobId, 'failed', {
          stage: 'failed',
          errorMessage: stderr || `Engine exited abnormally with code ${code}`,
        });
        finishWorker();
        return;
      }

      try {
        const reportRaw = fs.readFileSync(reportPath, 'utf8');
        const report = JSON.parse(reportRaw);
        validateSchema2Report(report);

        const latestJob = store.getJobMeta(jobId);
        if (!latestJob || latestJob.cancel_requested) {
          store.transitionJob(jobId, 'cancelled', {
            stage: 'cancelled',
            errorMessage: 'Cancelled before result commit',
            cancelRequested: true,
          });
          finishWorker();
          return;
        }

        const fileStats = [];
        for (const f of report.files) {
          fileStats.push({
            role: 'submission',
            display_path: f.path,
            language: f.language,
            parse_status: f.parse_status,
            evidence_status: f.evidence_status,
            token_count: f.tokens ?? 0,
            ast_symbol_count: f.ast_symbols ?? 0,
            fingerprint_count: (f.token_fingerprints ?? 0) + (f.ast_fingerprints ?? 0),
            function_count: f.functions_extracted ?? 0,
            diagnostics: f.diagnostics || [],
          });
        }

        if (report.baseline && Array.isArray(report.baseline.files)) {
          for (const bf of report.baseline.files) {
            fileStats.push({
              role: 'baseline',
              display_path: bf.path,
              language: bf.language,
              parse_status: bf.parse_status,
              evidence_status: 'baseline',
              token_count: 0,
              ast_symbol_count: 0,
              fingerprint_count: (bf.token_fingerprints ?? 0) + (bf.ast_fingerprints ?? 0),
              function_count: 0,
              diagnostics: [],
            });
          }
        }

        const committed = store.saveCompletedAnalysis(jobId, {
          summary: report.summary,
          reportRaw,
          graph: report.graph,
          fileStats,
        });
        if (!committed) {
          const checkJob = store.getJobMeta(jobId);
          if (checkJob && checkJob.status === 'running') {
            store.transitionJob(jobId, 'cancelled', {
              stage: 'cancelled',
              errorMessage: 'Cancelled before result commit',
              cancelRequested: true,
            });
          }
        }
      } catch (err) {
        store.transitionJob(jobId, 'failed', {
          stage: 'failed',
          errorMessage: `Failed to ingest engine report: ${err.message}`,
        });
      }

      finishWorker();
    });
  }

  function drainQueue() {
    while (activeCount < config.maxConcurrentAnalyses && queue.length > 0) {
      const nextId = queue.shift();
      runJob(nextId);
    }
  }

  function enqueue(jobId) {
    if (!queue.includes(jobId) && !activeProcesses.has(jobId)) {
      queue.push(jobId);
      drainQueue();
    }
  }

  async function cancelJob(jobId) {
    const job = store.getJobMeta(jobId);
    if (!job) {
      return { found: false, ok: false, job: null };
    }

    if (job.status === 'pending') {
      const idx = queue.indexOf(jobId);
      if (idx !== -1) queue.splice(idx, 1);
      const t = store.transitionJob(jobId, 'cancelled', {
        stage: 'cancelled',
        errorMessage: 'Cancelled before execution',
        cancelRequested: true,
      });
      return { found: true, ok: t.ok, job: t.current };
    }

    if (job.status === 'running') {
      store.requestCancel(jobId);
      const active = activeProcesses.get(jobId);
      if (active) {
        active.cancelled = true;
        try {
          active.child.kill('SIGTERM');
        } catch (_) {
          // Process may have just finished.
        }
        await active.waitExit;
      } else {
        store.transitionJob(jobId, 'cancelled', {
          stage: 'cancelled',
          errorMessage: 'Cancelled by user request',
          cancelRequested: true,
        });
      }
      return { found: true, ok: true, job: store.getJobMeta(jobId) };
    }

    return { found: true, ok: false, job };
  }

  async function exportReport(job, format) {
    if (job.status !== 'completed' || !job.report_json) {
      throw new HttpError(409, `Cannot export job with status '${job.status}'`, 'JOB_NOT_COMPLETED');
    }
    if (format === 'json') {
      return {
        contentType: 'application/json; charset=utf-8',
        filename: `echotrace-${job.id}.json`,
        body: job.report_json,
      };
    }

    if (!job.manifest_path || !fs.existsSync(job.manifest_path)) {
      throw new HttpError(409, 'Source files for this job are no longer available for re-export', 'FILES_UNAVAILABLE');
    }

    const cfg = JSON.parse(job.config_json);
    const exportPath = path.join(
      job.storage_dir,
      `export-${crypto.randomBytes(6).toString('hex')}.${format === 'text' ? 'txt' : format}`
    );

    try {
      const args = buildCliArgs(job.manifest_path, cfg, exportPath, format);
      await spawnEngine(args, config.analysisTimeoutMs);
      const body = fs.readFileSync(exportPath, 'utf8');
      const mimeMap = {
        html: 'text/html; charset=utf-8',
        csv: 'text/csv; charset=utf-8',
        text: 'text/plain; charset=utf-8',
      };
      return {
        contentType: mimeMap[format],
        filename: `echotrace-${job.id}.${format === 'text' ? 'txt' : format}`,
        body,
      };
    } finally {
      try {
        if (fs.existsSync(exportPath)) fs.unlinkSync(exportPath);
      } catch (_) {
        // Best-effort temp cleanup.
      }
    }
  }

  async function runBenchmark(benchCfg) {
    const args = [
      'benchmark',
      '--files', String(benchCfg.files),
      '--lines', String(benchCfg.lines),
      '--seed', String(benchCfg.seed),
      '--threshold', String(benchCfg.threshold),
      '--similarity', benchCfg.similarityMode,
      '--threads', String(benchCfg.threads),
      '--format', 'json',
    ];
    const { stdout } = await spawnEngine(args, config.benchmarkTimeoutMs);
    let parsed;
    try {
      parsed = JSON.parse(stdout);
    } catch (err) {
      throw new HttpError(500, `Failed to parse benchmark JSON: ${err.message}`, 'BENCHMARK_PARSE_ERROR');
    }
    if (!parsed || !parsed.quality || !Array.isArray(parsed.performance)) {
      throw new HttpError(500, 'Benchmark JSON output missing required fields', 'BENCHMARK_SCHEMA_ERROR');
    }
    return store.saveBenchmark(benchCfg, parsed);
  }

  async function shutdown() {
    queue.length = 0;
    const waits = [];
    for (const [jobId, active] of activeProcesses.entries()) {
      active.cancelled = true;
      store.requestCancel(jobId);
      try {
        active.child.kill('SIGTERM');
      } catch (_) {
        // Ignore already-closed children.
      }
      waits.push(active.waitExit);
    }
    await Promise.allSettled(waits);
  }

  return {
    verifyBinary,
    enqueue,
    cancelJob,
    exportReport,
    runBenchmark,
    shutdown,
    stats: () => ({ activeCount, queuedCount: queue.length }),
  };
}

module.exports = {
  createEngineService,
  buildCliArgs,
  validateSchema2Report,
};
