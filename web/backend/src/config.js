const fs = require('node:fs');
const path = require('node:path');

const REPO_ROOT = path.resolve(__dirname, '..', '..', '..');
const BACKEND_ROOT = path.resolve(__dirname, '..');

function resolveDefaultBinary(repoRoot = REPO_ROOT) {
  const envBin = process.env.ECHOTRACE_BIN;
  if (envBin && envBin.trim() !== '') {
    return envBin.trim();
  }

  const exeName = process.platform === 'win32' ? 'echotrace.exe' : 'echotrace';
  const candidates = [
    path.join(repoRoot, 'build', 'release', 'bin', exeName),
    path.join(repoRoot, 'build', 'debug', 'bin', exeName),
    path.join(repoRoot, 'build', 'bin', exeName),
    '/usr/local/bin/echotrace',
  ];

  for (const candidate of candidates) {
    if (fs.existsSync(candidate)) {
      return candidate;
    }
  }
  return exeName;
}

function parsePositiveInt(raw, fallback, name = 'value') {
  if (raw === undefined || raw === null || raw === '') return fallback;
  const n = Number(raw);
  if (!Number.isInteger(n) || n <= 0) {
    throw new Error(`Invalid positive integer configuration for ${name}: '${raw}'`);
  }
  return n;
}

function parseNonNegativeInt(raw, fallback, name = 'value') {
  if (raw === undefined || raw === null || raw === '') return fallback;
  const n = Number(raw);
  if (!Number.isInteger(n) || n < 0) {
    throw new Error(`Invalid non-negative integer configuration for ${name}: '${raw}'`);
  }
  return n;
}

function parseBoolean(raw, fallback = false) {
  if (raw === undefined || raw === null || raw === '') return fallback;
  if (typeof raw === 'boolean') return raw;
  const norm = String(raw).trim().toLowerCase();
  if (norm === 'true' || norm === '1' || norm === 'yes') return true;
  if (norm === 'false' || norm === '0' || norm === 'no') return false;
  throw new Error(`Invalid boolean configuration value: '${raw}'`);
}

function parseTrustProxy(raw) {
  if (raw === undefined || raw === null || raw === '') return false;
  if (typeof raw === 'boolean' || typeof raw === 'number') return raw;
  const norm = String(raw).trim();
  const lower = norm.toLowerCase();
  if (lower === 'false' || lower === '0' || lower === 'no') return false;
  if (lower === 'true') return true;
  if (/^\d+$/.test(norm)) return Number(norm);
  return norm;
}

function isLoopbackHost(host) {
  const norm = String(host || '').trim().toLowerCase();
  return norm === '127.0.0.1' || norm === '::1' || norm === 'localhost' || norm === '::ffff:127.0.0.1';
}

function isManagedCloudRuntime(env = process.env) {
  return (
    String(env.RENDER || '').trim().toLowerCase() === 'true' ||
    Boolean(env.RENDER_SERVICE_ID) ||
    Boolean(env.RAILWAY_ENVIRONMENT) ||
    Boolean(env.FLY_APP_NAME) ||
    Boolean(env.K_SERVICE)
  );
}

function validateSecurityPosture(config) {
  if (!isLoopbackHost(config.host) && !config.apiKey && !config.allowUnauthenticatedBind) {
    if (config.managedPublicRuntime) {
      return;
    }
    throw new Error(
      `Refusing to bind unauthenticated EchoTrace server to non-loopback host '${config.host}'. ` +
      'Set ECHOTRACE_API_KEY, bind HOST=127.0.0.1, or explicitly set ECHOTRACE_ALLOW_UNAUTHENTICATED_BIND=true.'
    );
  }
}

function parseCorsOrigins(raw, env = process.env) {
  const extras = [];
  if (env.RENDER_EXTERNAL_URL) {
    extras.push(String(env.RENDER_EXTERNAL_URL).trim().replace(/\/+$/, ''));
  } else if (env.RENDER_EXTERNAL_HOSTNAME) {
    extras.push(`https://${String(env.RENDER_EXTERNAL_HOSTNAME).trim()}`);
  }

  if (!raw || typeof raw !== 'string') {
    return [
      'http://localhost:5173',
      'http://127.0.0.1:5173',
      'http://localhost:4173',
      'http://127.0.0.1:4173',
      'http://localhost:3001',
      'http://127.0.0.1:3001',
      ...extras.filter(Boolean),
    ];
  }
  return Array.from(
    new Set([
      ...raw
        .split(',')
        .map((s) => s.trim())
        .filter(Boolean),
      ...extras.filter(Boolean),
    ])
  );
}

function createConfig(overrides = {}) {
  const repoRoot = overrides.repoRoot || REPO_ROOT;
  const dataDir = overrides.dataDir || process.env.ECHOTRACE_DATA_DIR || path.join(BACKEND_ROOT, 'data');
  const uploadDir = overrides.uploadDir || process.env.ECHOTRACE_UPLOAD_DIR || path.join(BACKEND_ROOT, 'uploads');
  const dbPath = overrides.dbPath || process.env.ECHOTRACE_DB_PATH || path.join(dataDir, 'echotrace.sqlite');
  const managedCloud = overrides.managedPublicRuntime !== undefined
    ? Boolean(overrides.managedPublicRuntime)
    : isManagedCloudRuntime(process.env);

  const defaultStatic = path.resolve(repoRoot, 'web', 'frontend', 'dist');
  const staticDir = overrides.staticDir !== undefined
    ? overrides.staticDir
    : (process.env.ECHOTRACE_STATIC_DIR || defaultStatic);

  const rawTrustProxy = overrides.trustProxy !== undefined
    ? overrides.trustProxy
    : process.env.ECHOTRACE_TRUST_PROXY;

  return {
    port: parsePositiveInt(overrides.port ?? process.env.PORT, 3001, 'PORT'),
    host: overrides.host || process.env.HOST || '127.0.0.1',
    managedPublicRuntime: managedCloud,
    allowUnauthenticatedBind: overrides.allowUnauthenticatedBind !== undefined
      ? parseBoolean(overrides.allowUnauthenticatedBind, false)
      : parseBoolean(process.env.ECHOTRACE_ALLOW_UNAUTHENTICATED_BIND, false),
    trustProxy: (rawTrustProxy === undefined || rawTrustProxy === null || rawTrustProxy === '')
      ? (managedCloud ? 1 : false)
      : parseTrustProxy(rawTrustProxy),
    repoRoot,
    dataDir,
    uploadDir,
    dbPath,
    staticDir,
    echotraceBin: overrides.echotraceBin || resolveDefaultBinary(repoRoot),
    maxFileSizeBytes: parsePositiveInt(
      overrides.maxFileSizeBytes ?? process.env.ECHOTRACE_MAX_FILE_BYTES,
      2 * 1024 * 1024,
      'ECHOTRACE_MAX_FILE_BYTES'
    ),
    maxTotalUploadBytes: parsePositiveInt(
      overrides.maxTotalUploadBytes ?? process.env.ECHOTRACE_MAX_TOTAL_BYTES,
      25 * 1024 * 1024,
      'ECHOTRACE_MAX_TOTAL_BYTES'
    ),
    maxFilesPerJob: parsePositiveInt(
      overrides.maxFilesPerJob ?? process.env.ECHOTRACE_MAX_FILES,
      500,
      'ECHOTRACE_MAX_FILES'
    ),
    maxBaselineFiles: parsePositiveInt(
      overrides.maxBaselineFiles ?? process.env.ECHOTRACE_MAX_BASELINE_FILES,
      50,
      'ECHOTRACE_MAX_BASELINE_FILES'
    ),
    maxConcurrentAnalyses: parsePositiveInt(
      overrides.maxConcurrentAnalyses ?? process.env.ECHOTRACE_MAX_CONCURRENT,
      managedCloud ? 1 : 2,
      'ECHOTRACE_MAX_CONCURRENT'
    ),
    maxQueuedJobs: parsePositiveInt(
      overrides.maxQueuedJobs ?? process.env.ECHOTRACE_MAX_QUEUED_JOBS,
      100,
      'ECHOTRACE_MAX_QUEUED_JOBS'
    ),
    maxQueuedBenchmarks: parsePositiveInt(
      overrides.maxQueuedBenchmarks ?? process.env.ECHOTRACE_MAX_QUEUED_BENCHMARKS,
      5,
      'ECHOTRACE_MAX_QUEUED_BENCHMARKS'
    ),
    analysisTimeoutMs: parsePositiveInt(
      overrides.analysisTimeoutMs ?? process.env.ECHOTRACE_ANALYSIS_TIMEOUT_MS,
      60_000,
      'ECHOTRACE_ANALYSIS_TIMEOUT_MS'
    ),
    benchmarkTimeoutMs: parsePositiveInt(
      overrides.benchmarkTimeoutMs ?? process.env.ECHOTRACE_BENCHMARK_TIMEOUT_MS,
      60_000,
      'ECHOTRACE_BENCHMARK_TIMEOUT_MS'
    ),
    jobRetentionDays: parseNonNegativeInt(
      overrides.jobRetentionDays ?? process.env.ECHOTRACE_RETENTION_DAYS,
      30,
      'ECHOTRACE_RETENTION_DAYS'
    ),
    uploadedJobExpiryMinutes: parseNonNegativeInt(
      overrides.uploadedJobExpiryMinutes ?? process.env.ECHOTRACE_UPLOAD_EXPIRY_MINUTES,
      60,
      'ECHOTRACE_UPLOAD_EXPIRY_MINUTES'
    ),
    rateLimitWindowMs: parsePositiveInt(
      overrides.rateLimitWindowMs ?? process.env.ECHOTRACE_RATE_LIMIT_WINDOW_MS,
      60_000,
      'ECHOTRACE_RATE_LIMIT_WINDOW_MS'
    ),
    rateLimitMax: parseNonNegativeInt(
      overrides.rateLimitMax ?? process.env.ECHOTRACE_RATE_LIMIT_MAX,
      120,
      'ECHOTRACE_RATE_LIMIT_MAX'
    ),
    corsOrigins: overrides.corsOrigins || parseCorsOrigins(process.env.CORS_ORIGIN),
    apiKey: overrides.apiKey !== undefined
      ? overrides.apiKey
      : (process.env.ECHOTRACE_API_KEY || ''),
  };
}

module.exports = {
  REPO_ROOT,
  BACKEND_ROOT,
  createConfig,
  resolveDefaultBinary,
  isLoopbackHost,
  isManagedCloudRuntime,
  validateSecurityPosture,
};
