const fs = require('node:fs');
const path = require('node:path');
const express = require('express');
const { createConfig } = require('./config');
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

function createApp(overrides = {}) {
  const config = createConfig(overrides);
  fs.mkdirSync(config.uploadDir, { recursive: true });
  fs.mkdirSync(config.dataDir, { recursive: true });

  const store = createSqliteStore(config.dbPath);
  const recoveredCount = store.recoverStaleJobs();
  const engine = createEngineService(config, store);

  const app = express();
  app.disable('x-powered-by');
  app.use(createSecurityHeaders());
  app.use(createCorsMiddleware(config.corsOrigins));
  app.use(express.json({ limit: '512kb' }));

  app.use('/api', createApiKeyMiddleware(config));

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

  app.use('/api/upload', createUploadRouter(config, store));
  app.use('/api/analysis', createAnalysisRouter(store, engine));
  app.use('/api/results', createResultsRouter(store, engine));
  app.use('/api/benchmark', createBenchmarkRouter(store, engine));

  app.use('/api', (_req, _res, next) => {
    next(new HttpError(404, 'API endpoint not found', 'NOT_FOUND'));
  });

  if (config.staticDir && fs.existsSync(path.join(config.staticDir, 'index.html'))) {
    app.use(express.static(config.staticDir, { index: 'index.html' }));
    app.get('*', (_req, res) => {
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
    const payload = {
      error: err?.message || 'Internal server error',
      code: err?.code || (status >= 500 ? 'INTERNAL_ERROR' : 'REQUEST_ERROR'),
    };
    if (err?.details) {
      payload.details = err.details;
    }
    res.status(status).json(payload);
  });

  async function close() {
    await engine.shutdown();
    store.close();
  }

  return { app, config, store, engine, close };
}

module.exports = { createApp };
