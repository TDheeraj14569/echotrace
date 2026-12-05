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
  if (typeof report.version !== 'string') {
    throw new Error('Engine JSON report is missing version field');
  }
  if (!Array.isArray(report.files) || !Array.isArray(report.matches) || !report.summary || typeof report.summary.files !== 'number') {
    throw new Error('Engine JSON report is missing required files, matches, or summary sections');
  }
  if (!report.graph || !Array.isArray(report.graph.nodes) || !Array.isArray(report.graph.edges)) {
    throw new Error('Engine JSON report is missing required graph section');
  }
}

function csvSafeEscape(raw) {
  const s = String(raw ?? '');
  const formulaRisk = /^[=+\-@\t\r]/.test(s);
  const needsQuote = formulaRisk || /[,"\n\r]/.test(s);
  if (!needsQuote) return s;
  const prefixed = formulaRisk ? `'${s}` : s;
  return `"${prefixed.replace(/"/g, '""')}"`;
}

function htmlEscape(raw) {
  return String(raw ?? '')
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
}

function renderReportFromJson(job, report, format) {
  if (format === 'csv') {
    const header = [
      'rank', 'file_a', 'file_b', 'language', 'similarity', 'token_similarity', 'ast_similarity',
      'hybrid_similarity', 'weighted_similarity', 'coverage_a', 'coverage_b',
      'containment_a', 'containment_b', 'max_containment',
      'shared_token_fingerprints', 'shared_ast_fingerprints',
      'matched_tokens_a', 'matched_tokens_b', 'longest_region_tokens',
      'region_count', 'matched_function_count', 'clone_type', 'evidence_status',
    ].join(',');
    const rows = (report.matches || []).map((m, idx) => [
      m.rank ?? idx + 1,
      csvSafeEscape(m.file_a),
      csvSafeEscape(m.file_b),
      csvSafeEscape(m.language),
      Number(m.similarity ?? 0).toFixed(2),
      Number(m.token_similarity ?? 0).toFixed(2),
      Number(m.ast_similarity ?? 0).toFixed(2),
      Number(m.hybrid_similarity ?? 0).toFixed(2),
      Number(m.weighted_similarity ?? 0).toFixed(2),
      Number(m.coverage_a ?? 0).toFixed(2),
      Number(m.coverage_b ?? 0).toFixed(2),
      Number(m.containment_a ?? 0).toFixed(2),
      Number(m.containment_b ?? 0).toFixed(2),
      Number(m.max_containment ?? 0).toFixed(2),
      m.shared_token_fingerprints ?? 0,
      m.shared_ast_fingerprints ?? 0,
      m.matched_tokens_a ?? 0,
      m.matched_tokens_b ?? 0,
      m.longest_region_tokens ?? 0,
      m.region_count ?? 0,
      m.matched_function_count ?? 0,
      csvSafeEscape(m.clone_type || 'None'),
      csvSafeEscape(m.evidence_status || 'sufficient'),
    ].join(','));
    return `${header}\n${rows.join('\n')}${rows.length ? '\n' : ''}`;
  }

  if (format === 'text') {
    const s = report.summary || {};
    const p = report.parameters || {};
    const lines = [
      `EchoTrace Analysis Report (v${report.version || '2.0.0'}, alg ${report.algorithm_version || ''})`,
      '====================================================================',
      `Job:             ${job.name || job.id}`,
      `Generated:       ${report.timestamp || job.completed_at || ''}`,
      `Duration:        ${Number(report.duration_ms ?? 0).toFixed(2)} ms`,
      `Mode:            ${p.mode || 'indexed'} | similarity=${p.similarity_mode || 'hybrid'}`,
      `Parameters:      k=${p.k ?? 5}, w=${p.window ?? 4}, threshold=${Number(p.threshold ?? 0).toFixed(2)}%`,
      '',
      'Summary',
      '-------',
      `Files:                  ${s.files ?? 0}`,
      `Possible pairs:         ${s.possible_pairs ?? 0}`,
      `Same-language pairs:    ${s.same_language_pairs ?? 0}`,
      `Candidate pairs:        ${s.candidate_pairs ?? 0}`,
      `Evaluated pairs:        ${s.evaluated_pairs ?? 0}`,
      `Pruned pairs:           ${s.pruned_pairs ?? 0}`,
      `Highest similarity:     ${Number(s.highest_similarity ?? 0).toFixed(2)}%`,
      `Average similarity:     ${Number(s.average_similarity ?? 0).toFixed(2)}%`,
      `Matches (>= threshold): ${s.matches_above_threshold ?? 0}`,
      '',
      'Ranked Matches',
      '--------------',
    ];
    if (!report.matches || report.matches.length === 0) {
      lines.push('(no qualifying matches)');
    } else {
      report.matches.forEach((m, i) => {
        lines.push(
          `#${m.rank ?? i + 1} ${m.file_a} <-> ${m.file_b} [${m.language}, ${m.clone_type}]`,
          `   Primary=${Number(m.similarity ?? 0).toFixed(2)}% | Token=${Number(m.token_similarity ?? 0).toFixed(2)}% | AST=${Number(m.ast_similarity ?? 0).toFixed(2)}% | Cov=(${Number(m.coverage_a ?? 0).toFixed(1)}%, ${Number(m.coverage_b ?? 0).toFixed(1)}%) | Regions=${m.region_count ?? 0}`,
          `   Evidence: ${m.explanation || ''}`
        );
      });
    }
    if (Array.isArray(report.warnings) && report.warnings.length > 0) {
      lines.push('', 'Warnings', '--------');
      report.warnings.forEach((w) => lines.push(`- ${w}`));
    }
    return `${lines.join('\n')}\n`;
  }

  // HTML export rendered safely from stored validated report JSON with strict escaping.
  const s = report.summary || {};
  const matchRows = (report.matches || []).map((m, i) => {
    const fragsHtml = (m.fragments || []).map((f) => `
      <div class="frag">
        <div class="frag-head">Lines A:${f.a_start_line}-${f.a_end_line} &lt;-&gt; B:${f.b_start_line}-${f.b_end_line} (${f.matched_tokens} tokens, ${htmlEscape(f.evidence_channel || 'token')})</div>
        <div class="code-grid">
          <pre><code>${htmlEscape(f.a_text)}</code></pre>
          <pre><code>${htmlEscape(f.b_text)}</code></pre>
        </div>
      </div>`).join('');
    return `
      <tr>
        <td>#${m.rank ?? i + 1}</td>
        <td><code>${htmlEscape(m.file_a)}</code></td>
        <td><code>${htmlEscape(m.file_b)}</code></td>
        <td>${htmlEscape(m.language)}</td>
        <td><strong>${Number(m.similarity ?? 0).toFixed(2)}%</strong></td>
        <td>${Number(m.token_similarity ?? 0).toFixed(2)}% / ${Number(m.ast_similarity ?? 0).toFixed(2)}%</td>
        <td>${htmlEscape(m.clone_type || 'None')}</td>
      </tr>
      <tr><td colspan="7"><div class="explain">${htmlEscape(m.explanation || '')}</div>${fragsHtml}</td></tr>`;
  }).join('');

  return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>EchoTrace Code-Clone Analysis Report — ${htmlEscape(job.name || job.id)}</title>
<style>
  body { font-family: system-ui, -apple-system, sans-serif; background: #0a0a0a; color: #ededed; margin: 24px; line-height: 1.5; }
  h1, h2 { color: #58a6ff; }
  .meta { color: #a1a1aa; font-size: 0.9rem; margin-bottom: 16px; }
  .cards { display: grid; grid-template-columns: repeat(auto-fit, minmax(160px, 1fr)); gap: 12px; margin: 16px 0; }
  .card { background: #111111; border: 1px solid #222222; border-radius: 8px; padding: 12px; }
  .card strong { display: block; font-size: 1.35rem; color: #ededed; }
  table { width: 100%; border-collapse: collapse; margin-top: 16px; background: #111111; }
  th, td { border: 1px solid #222222; padding: 8px 10px; text-align: left; vertical-align: top; }
  th { background: #16181d; color: #a1a1aa; }
  .explain { color: #a1a1aa; font-size: 0.88rem; margin-bottom: 6px; }
  .frag { margin-top: 8px; border: 1px solid #222222; border-radius: 6px; overflow: hidden; }
  .frag-head { background: #16181d; padding: 4px 10px; font-size: 0.8rem; color: #a1a1aa; }
  .code-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; padding: 8px; background: #0d1117; }
  pre { margin: 0; overflow-x: auto; font-size: 0.82rem; white-space: pre-wrap; }
</style>
</head>
<body>
  <h1>EchoTrace Code-Clone Analysis Report</h1>
  <div class="meta">Job: ${htmlEscape(job.name || job.id)} &middot; Engine v${htmlEscape(report.version || '2.0.0')} &middot; Timestamp: ${htmlEscape(report.timestamp || '')}</div>
  <div class="cards">
    <div class="card"><span>Files</span><strong>${s.files ?? 0}</strong></div>
    <div class="card"><span>Highest Similarity</span><strong>${Number(s.highest_similarity ?? 0).toFixed(2)}%</strong></div>
    <div class="card"><span>Matches (&ge; thresh)</span><strong>${s.matches_above_threshold ?? 0}</strong></div>
    <div class="card"><span>Evaluated / Pruned</span><strong>${s.evaluated_pairs ?? 0} / ${s.pruned_pairs ?? 0}</strong></div>
  </div>
  <h2>Ranked Matches</h2>
  <table>
    <thead><tr><th>Rank</th><th>File A</th><th>File B</th><th>Language</th><th>Primary</th><th>Token / AST</th><th>Class</th></tr></thead>
    <tbody>${matchRows || '<tr><td colspan="7">No qualifying matches.</td></tr>'}</tbody>
  </table>
</body>
</html>\n`;
}

/**
 * Send SIGTERM and reliably escalate to SIGKILL if child has not exited within graceMs.
 * Checks actual exit state (exitCode / signalCode / closedFn) instead of ChildProcess.killed.
 */
function terminateChild(child, isClosedFn, graceMs = 1500) {
  const alreadyExited = () =>
    isClosedFn() ||
    (child.exitCode !== null && child.exitCode !== undefined) ||
    (child.signalCode !== null && child.signalCode !== undefined);
  if (alreadyExited()) return;

  try {
    child.kill('SIGTERM');
  } catch (_) {
    return;
  }

  const killTimer = setTimeout(() => {
    if (!alreadyExited()) {
      try {
        child.kill('SIGKILL');
      } catch (_) {
        // Already terminated cleanly just before escalation.
      }
    }
  }, graceMs);

  if (typeof child.once === 'function') {
    const clearKillTimer = () => clearTimeout(killTimer);
    child.once('close', clearKillTimer);
    child.once('error', clearKillTimer);
  }
}

function createEngineService(config, store, deps = {}) {
  const spawnFn = deps.spawn || spawn;
  const execFileFn = deps.execFile || execFile;
  const queue = [];
  const activeProcesses = new Map(); // jobId -> { child, cancelled, timedOut, waitExit, isClosed }
  const activeAuxiliaryProcesses = new Set(); // benchmark + on-demand compare child processes
  let activeCount = 0;
  let shuttingDown = false;
  let versionCache = null; // { checkedAt, info }

  // Bounded semaphore gating interactive benchmark runs to prevent resource exhaustion.
  let activeBenchmarks = 0;
  const benchmarkWaiters = [];

  function acquireBenchmarkSlot() {
    if (shuttingDown) {
      return Promise.reject(new HttpError(503, 'Server is shutting down and not accepting benchmarks', 'SERVICE_SHUTTING_DOWN'));
    }
    if (activeBenchmarks < 1) {
      activeBenchmarks += 1;
      return Promise.resolve();
    }
    const maxQueuedBench = config.maxQueuedBenchmarks ?? 5;
    if (benchmarkWaiters.length >= maxQueuedBench) {
      return Promise.reject(new HttpError(503, 'Benchmark queue is full; please try again shortly', 'QUEUE_FULL'));
    }
    return new Promise((resolve, reject) => benchmarkWaiters.push({ resolve, reject }));
  }

  function releaseBenchmarkSlot() {
    activeBenchmarks = Math.max(0, activeBenchmarks - 1);
    if (shuttingDown) return;
    const next = benchmarkWaiters.shift();
    if (next) {
      activeBenchmarks += 1;
      next.resolve();
    }
  }

  async function verifyBinary({ forceRefresh = false } = {}) {
    const now = Date.now();
    if (!forceRefresh && versionCache) {
      const ttl = versionCache.info.available ? 15_000 : 2_000;
      if (now - versionCache.checkedAt < ttl) {
        return { ...versionCache.info };
      }
    }

    return new Promise((resolve) => {
      execFileFn(
        config.echotraceBin,
        ['--version'],
        { timeout: 5000, windowsHide: true, shell: false, maxBuffer: 256 * 1024 },
        (err, stdout) => {
          const info = err
            ? {
                available: false,
                binary: path.basename(config.echotraceBin),
                error: 'Analysis engine binary is unavailable',
              }
            : {
                available: true,
                binary: path.basename(config.echotraceBin),
                ...parseVersionOutput(stdout),
              };
          versionCache = { checkedAt: Date.now(), info };
          resolve({ ...info });
        }
      );
    });
  }

  function spawnEngine(args, timeoutMs, { trackAuxiliary = false } = {}) {
    if (shuttingDown) {
      return Promise.reject(new HttpError(503, 'Server is shutting down', 'SERVICE_SHUTTING_DOWN'));
    }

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
      let closed = false;
      let settled = false;
      let resolveExit = null;
      const waitExit = new Promise((r) => {
        resolveExit = r;
      });
      const auxEntry = trackAuxiliary
        ? { child, isClosed: () => closed, waitExit }
        : null;
      if (auxEntry) {
        activeAuxiliaryProcesses.add(auxEntry);
      }

      const cleanupAux = () => {
        if (auxEntry) {
          activeAuxiliaryProcesses.delete(auxEntry);
        }
        resolveExit();
      };

      const timer = setTimeout(() => {
        timedOut = true;
        terminateChild(child, () => closed, 1500);
      }, timeoutMs);

      child.stdout?.on('data', (chunk) => {
        if (stdoutLen < MAX_CAPTURE) {
          stdoutChunks.push(chunk);
          stdoutLen += chunk.length;
        }
      });
      child.stderr?.on('data', (chunk) => {
        if (stderrLen < MAX_CAPTURE) {
          stderrChunks.push(chunk);
          stderrLen += chunk.length;
        }
      });

      child.on('error', (err) => {
        clearTimeout(timer);
        if (settled) return;
        settled = true;
        closed = true;
        cleanupAux();
        reject(new HttpError(500, `Failed to execute EchoTrace engine: ${err.message}`, 'ENGINE_EXEC_ERROR'));
      });

      child.on('close', (code, signal) => {
        closed = true;
        clearTimeout(timer);
        cleanupAux();
        if (settled) return;
        settled = true;
        const stdout = Buffer.concat(stdoutChunks).toString('utf8');
        const stderr = Buffer.concat(stderrChunks).toString('utf8');
        if (timedOut) {
          reject(new HttpError(504, `Engine execution timed out after ${timeoutMs} ms`, 'ENGINE_TIMEOUT'));
          return;
        }
        if (shuttingDown && signal) {
          reject(new HttpError(503, 'Engine execution aborted due to server shutdown', 'SERVICE_SHUTTING_DOWN'));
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
      stdio: ['ignore', 'ignore', 'pipe'],
    });

    const stderrChunks = [];
    let stderrLen = 0;
    let closed = false;
    let finalized = false;
    let resolveExit;
    const waitExit = new Promise((r) => {
      resolveExit = r;
    });

    const entry = {
      child,
      cancelled: false,
      timedOut: false,
      waitExit,
      isClosed: () => closed,
    };
    activeProcesses.set(jobId, entry);

    const timer = setTimeout(() => {
      entry.timedOut = true;
      terminateChild(child, () => closed, 1500);
    }, config.analysisTimeoutMs);

    child.stderr?.on('data', (chunk) => {
      if (stderrLen < 64 * 1024) {
        stderrChunks.push(chunk);
        stderrLen += chunk.length;
      }
    });

    // Idempotent worker cleanup so dual 'error'+'close' emissions never double-decrement activeCount.
    const finishWorker = () => {
      if (finalized) return;
      finalized = true;
      closed = true;
      clearTimeout(timer);
      activeProcesses.delete(jobId);
      activeCount = Math.max(0, activeCount - 1);
      resolveExit();
      drainQueue();
    };

    child.on('error', (err) => {
      if (!finalized && !entry.cancelled) {
        store.transitionJob(jobId, 'failed', {
          stage: 'failed',
          errorMessage: `Engine launch error: ${err.message}`,
        });
      }
      finishWorker();
    });

    child.on('close', (code) => {
      closed = true;
      if (finalized) return;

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
    if (shuttingDown) return;
    while (activeCount < config.maxConcurrentAnalyses && queue.length > 0) {
      const nextId = queue.shift();
      runJob(nextId);
    }
  }

  function enqueue(jobId) {
    if (shuttingDown) {
      throw new HttpError(503, 'Server is shutting down and cannot enqueue new jobs', 'SERVICE_SHUTTING_DOWN');
    }
    if (queue.includes(jobId) || activeProcesses.has(jobId)) {
      return;
    }
    const maxQueued = config.maxQueuedJobs ?? 100;
    if (queue.length >= maxQueued) {
      throw new HttpError(503, 'Analysis queue is full; please try again shortly', 'QUEUE_FULL');
    }
    store.markJobQueued(jobId);
    queue.push(jobId);
    drainQueue();
  }

  async function comparePair(lhsFile, rhsFile, cfg) {
    if (shuttingDown) {
      throw new HttpError(503, 'Server is shutting down', 'SERVICE_SHUTTING_DOWN');
    }
    const args = [
      'compare',
      lhsFile.disk_path,
      rhsFile.disk_path,
      '--format', 'json',
      '--k', String(cfg.k ?? 5),
      '--window', String(cfg.window ?? 4),
      '--threshold', '0',
      '--mode', 'exhaustive',
      '--similarity', cfg.similarityMode || 'hybrid',
      '--weights', `${cfg.weightToken ?? 0.5},${cfg.weightAst ?? 0.5}`,
      '--header-language', cfg.headerLanguage || 'c',
    ];
    if (cfg.normalize === false) {
      args.push('--no-normalize');
    }

    const timeoutMs = Math.min(config.analysisTimeoutMs || 60_000, 20_000);
    const { stdout } = await spawnEngine(args, timeoutMs, { trackAuxiliary: true });
    let report;
    try {
      report = JSON.parse(stdout);
      validateSchema2Report(report);
    } catch (err) {
      throw new HttpError(500, `Failed to parse pair comparison output: ${err.message}`, 'ENGINE_OUTPUT_ERROR');
    }

    const rawMatch = (report.matches && report.matches[0]) || null;
    const rawFns = Array.isArray(report.function_matches) ? report.function_matches : [];
    const lhsBase = path.basename(lhsFile.disk_path);
    const swapped = rawMatch ? path.basename(String(rawMatch.file_a || '')) !== lhsBase : false;

    const match = rawMatch
      ? (swapped
          ? {
              ...rawMatch,
              file_a: lhsFile.display_path,
              file_b: rhsFile.display_path,
              lhsFileId: lhsFile.id,
              rhsFileId: rhsFile.id,
              coverage_a: rawMatch.coverage_b,
              coverage_b: rawMatch.coverage_a,
              containment_a: rawMatch.containment_b,
              containment_b: rawMatch.containment_a,
              matched_tokens_a: rawMatch.matched_tokens_b,
              matched_tokens_b: rawMatch.matched_tokens_a,
              fragments: (rawMatch.fragments || []).map((f) => ({
                ...f,
                a_start_line: f.b_start_line,
                a_end_line: f.b_end_line,
                b_start_line: f.a_start_line,
                b_end_line: f.a_end_line,
                a_text: f.b_text,
                b_text: f.a_text,
              })),
            }
          : {
              ...rawMatch,
              file_a: lhsFile.display_path,
              file_b: rhsFile.display_path,
              lhsFileId: lhsFile.id,
              rhsFileId: rhsFile.id,
            })
      : null;

    const functionMatches = rawFns.map((fm) =>
      swapped
        ? {
            ...fm,
            file_a: lhsFile.display_path,
            file_b: rhsFile.display_path,
            lhsFileId: lhsFile.id,
            rhsFileId: rhsFile.id,
            func_a: fm.func_b,
            func_b: fm.func_a,
            lhs_start_line: fm.rhs_start_line,
            lhs_end_line: fm.rhs_end_line,
            rhs_start_line: fm.lhs_start_line,
            rhs_end_line: fm.lhs_end_line,
          }
        : {
            ...fm,
            file_a: lhsFile.display_path,
            file_b: rhsFile.display_path,
            lhsFileId: lhsFile.id,
            rhsFileId: rhsFile.id,
          }
    );

    return { match, functionMatches };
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
        terminateChild(active.child, active.isClosed, 1500);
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

    const report = JSON.parse(job.report_json);
    const body = renderReportFromJson(job, report, format);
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
  }

  async function runBenchmark(benchCfg) {
    if (shuttingDown) {
      throw new HttpError(503, 'Server is shutting down and not accepting benchmarks', 'SERVICE_SHUTTING_DOWN');
    }
    await acquireBenchmarkSlot();
    try {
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
      const { stdout } = await spawnEngine(args, config.benchmarkTimeoutMs, { trackAuxiliary: true });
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
    } finally {
      releaseBenchmarkSlot();
    }
  }

  async function shutdown() {
    shuttingDown = true;
    queue.length = 0;

    while (benchmarkWaiters.length > 0) {
      const waiter = benchmarkWaiters.shift();
      waiter.reject(new HttpError(503, 'Server is shutting down', 'SERVICE_SHUTTING_DOWN'));
    }

    const waits = [];
    for (const [jobId, active] of activeProcesses.entries()) {
      active.cancelled = true;
      store.requestCancel(jobId);
      terminateChild(active.child, active.isClosed, 1500);
      waits.push(active.waitExit);
    }
    for (const aux of Array.from(activeAuxiliaryProcesses)) {
      terminateChild(aux.child, aux.isClosed, 1500);
      waits.push(aux.waitExit);
    }
    await Promise.allSettled(waits);
  }

  return {
    verifyBinary,
    enqueue,
    cancelJob,
    exportReport,
    comparePair,
    runBenchmark,
    shutdown,
    stats: () => ({
      activeCount,
      queuedCount: queue.length,
    }),
    benchmarkStats: () => ({
      activeBenchmarks,
      queuedBenchmarks: benchmarkWaiters.length,
    }),
  };
}

module.exports = {
  createEngineService,
  buildCliArgs,
  validateSchema2Report,
  terminateChild,
  renderReportFromJson,
  csvSafeEscape,
};
