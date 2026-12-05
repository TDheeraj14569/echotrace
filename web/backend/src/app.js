const fs = require('node:fs');
const path = require('node:path');
const express = require('express');
const rateLimit = require('express-rate-limit');
const { createConfig, validateSecurityPosture } = require('./config');
const { createSqliteStore } = require('./database/sqlite');
const {
  createSecurityHeaders,
  createCorsMiddleware,
  createApiKeyMiddleware,
} = require('./middleware/security');
const { createEngineService } = require('./services/engine');
const { createUploadRouter } = require('./routes/upload');
const { createAnalysisRouter } = require('./routes/analysis');
const { createResultsRouter } = require('./routes/results');
const { createBenchmarkRouter } = require('./routes/benchmark');
const { HttpError, SUPPORTED_EXTENSIONS } = require('./validation');

function removeExpiredRowsDiskFirst(store, rows) {
  const readyIds = [];
  for (const row of rows) {
    if (!row.storage_dir || !fs.existsSync(row.storage_dir)) {
      readyIds.push(row.id);
      continue;
    }
    try {
      fs.rmSync(row.storage_dir, { recursive: true, force: true });
      if (!fs.existsSync(row.storage_dir)) {
        readyIds.push(row.id);
      }
    } catch (_) {
      // Leave DB row intact so storage removal can be retried on next sweep.
    }
  }
  return store.deleteJobsByIds(readyIds);
}

function cleanupExpiredJobsOnDisk(store, config) {
  let removed = 0;
  if (config.jobRetentionDays > 0) {
    const cutoff = new Date(Date.now() - config.jobRetentionDays * 86_400_000).toISOString();
    removed += removeExpiredRowsDiskFirst(store, store.listExpiredJobs(cutoff));
  }
  if (config.uploadedJobExpiryMinutes > 0) {
    const uploadCutoff = new Date(Date.now() - config.uploadedJobExpiryMinutes * 60_000).toISOString();
    removed += removeExpiredRowsDiskFirst(store, store.listExpiredUploadedJobs(uploadCutoff));
  }
  return removed;
}

function createApp(overrides = {}) {
  const config = createConfig(overrides);
  validateSecurityPosture(config);
  fs.mkdirSync(config.uploadDir, { recursive: true });
  fs.mkdirSync(config.dataDir, { recursive: true });

  const store = createSqliteStore(config.dbPath);
  const recoveredCount = store.recoverStaleJobs();
  const engine = createEngineService(config, store);

  // Clean up expired historical & unstarted uploaded jobs on startup without disturbing queued/running jobs.
  cleanupExpiredJobsOnDisk(store, config);

  // Resume interrupted jobs that were already started (stage === 'queued') cleanly in FIFO order.
  for (const queuedId of store.listInterruptedQueuedJobIds()) {
    engine.enqueue(queuedId);
  }

  let retentionTimer = null;
  if (config.jobRetentionDays > 0 || config.uploadedJobExpiryMinutes > 0) {
    retentionTimer = setInterval(() => {
      try {
        cleanupExpiredJobsOnDisk(store, config);
      } catch (_) {
        // Never crash background interval on transient FS error.
      }
    }, 3_600_000);
    retentionTimer.unref();
  }

  const app = express();
  app.disable('x-powered-by');
  app.set('trust proxy', config.trustProxy);
  app.use(createSecurityHeaders());
  app.use(createCorsMiddleware(config.corsOrigins));
  app.use(express.json({ limit: '512kb' }));

  app.use('/api', createApiKeyMiddleware(config));

  const mutationLimiter = config.rateLimitMax > 0
    ? rateLimit({
        windowMs: config.rateLimitWindowMs,
        max: config.rateLimitMax,
        standardHeaders: true,
        legacyHeaders: false,
        skip: (req) => req.method === 'GET' || req.method === 'HEAD',
        handler: (_req, _res, next) => {
          next(new HttpError(429, 'Too many requests; please try again shortly', 'RATE_LIMITED'));
        },
      })
    : (_req, _res, next) => next();

  app.get('/api/health', async (_req, res) => {
    let dbOk = false;
    let jobsCount = 0;
    try {
      dbOk = store.ping();
      jobsCount = store.countJobs();
    } catch (_) {
      dbOk = false;
    }

    const engineInfo = await engine.verifyBinary();
    const healthy = dbOk && engineInfo.available;

    res.status(healthy ? 200 : 503).json({
      status: healthy ? 'ok' : 'degraded',
      service: 'echotrace-backend',
      version: '2.0.0',
      supportedExtensions: SUPPORTED_EXTENSIONS,
      recoveredStaleJobs: recoveredCount,
      queue: engine.stats(),
      database: {
        status: dbOk ? 'ok' : 'error',
        jobsCount,
      },
      engine: engineInfo,
      limits: {
        maxFileSizeBytes: config.maxFileSizeBytes,
        maxTotalUploadBytes: config.maxTotalUploadBytes,
        maxFilesPerJob: config.maxFilesPerJob,
        maxBaselineFiles: config.maxBaselineFiles,
        maxConcurrentAnalyses: config.maxConcurrentAnalyses,
        analysisTimeoutMs: config.analysisTimeoutMs,
      },
    });
  });

  app.use('/api/upload', mutationLimiter, createUploadRouter(config, store));
  app.use('/api/analysis', mutationLimiter, createAnalysisRouter(store, engine));
  app.use('/api/results', mutationLimiter, createResultsRouter(store, engine));
  app.use('/api/benchmark', mutationLimiter, createBenchmarkRouter(store, engine));

  app.use('/api', (_req, _res, next) => {
    next(new HttpError(404, 'API endpoint not found', 'NOT_FOUND'));
  });

  if (config.staticDir && fs.existsSync(path.join(config.staticDir, 'index.html'))) {
    app.use(
      express.static(config.staticDir, {
        index: 'index.html',
        setHeaders: (res, filePath) => {
          if (path.basename(filePath) === 'index.html') {
            res.setHeader('Cache-Control', 'no-cache, no-store, must-revalidate');
          }
        },
      })
    );
    app.get('*', (req, res, next) => {
      if (path.extname(req.path)) {
        next(new HttpError(404, 'Requested resource not found', 'NOT_FOUND'));
        return;
      }
      res.setHeader('Cache-Control', 'no-cache, no-store, must-revalidate');
      res.sendFile(path.join(config.staticDir, 'index.html'));
    });
  }

  app.use((err, _req, res, _next) => {
    if (err && err.type === 'entity.parse.failed') {
      res.status(400).json({ error: 'Malformed JSON request body', code: 'INVALID_JSON' });
      return;
    }
    const status = Number.isInteger(err?.status) && err.status >= 400 && err.status < 600
      ? err.status
      : 500;
    const isClientError = status < 500;
    const safeMessage = isClientError
      ? (err?.message || 'Request error')
      : (err instanceof HttpError ? err.message : 'Internal server error');
    const payload = {
      error: safeMessage,
      code: err?.code || (status >= 500 ? 'INTERNAL_ERROR' : 'REQUEST_ERROR'),
    };
    if (isClientError && err?.details) {
      payload.details = err.details;
    }
    res.status(status).json(payload);
  });

  async function close() {
    if (retentionTimer) {
      clearInterval(retentionTimer);
      retentionTimer = null;
    }
    await engine.shutdown();
    store.close();
  }

  return { app, config, store, engine, close };
}

module.exports = { createApp, cleanupExpiredJobsOnDisk };
