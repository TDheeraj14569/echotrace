const path = require('node:path');

const EXTENSION_LANGUAGE_MAP = Object.freeze({
  '.c': 'C',
  '.h': 'C/C++ Header',
  '.cpp': 'C++',
  '.cc': 'C++',
  '.cxx': 'C++',
  '.hpp': 'C++',
  '.hh': 'C++',
  '.hxx': 'C++',
  '.py': 'Python',
  '.pyw': 'Python',
  '.java': 'Java',
  '.js': 'JavaScript',
  '.jsx': 'JavaScript',
  '.ts': 'TypeScript',
  '.tsx': 'TypeScript',
});

const SUPPORTED_EXTENSIONS = Object.freeze(Object.keys(EXTENSION_LANGUAGE_MAP));
const VALID_COMPARISON_MODES = Object.freeze(['indexed', 'exhaustive']);
const VALID_SIMILARITY_MODES = Object.freeze(['hybrid', 'token', 'ast']);
const VALID_HEADER_LANGUAGES = Object.freeze(['c', 'cpp']);
const VALID_EXPORT_FORMATS = Object.freeze(['json', 'csv', 'html', 'text']);
const VALID_JOB_STATUSES = Object.freeze(['pending', 'running', 'completed', 'failed', 'cancelled']);
const MAX_DISPLAY_PATH_LENGTH = 260;

class HttpError extends Error {
  constructor(status, message, code = 'BAD_REQUEST', details = null) {
    super(message);
    this.name = 'HttpError';
    this.status = status;
    this.code = code;
    this.details = details;
  }
}

function getExtension(filename) {
  return path.posix.extname(String(filename || '').replace(/\\/g, '/')).toLowerCase();
}

function detectPreviewLanguage(filename, headerLanguage = 'c') {
  const ext = getExtension(filename);
  if (ext === '.h') {
    return headerLanguage === 'cpp' ? 'C++' : 'C';
  }
  return EXTENSION_LANGUAGE_MAP[ext] || 'Unknown';
}

function sanitizeDisplayPath(rawName) {
  if (typeof rawName !== 'string' || rawName.length === 0) {
    throw new HttpError(400, 'Uploaded file name must be a non-empty string', 'INVALID_FILENAME');
  }
  if (rawName.includes('\0')) {
    throw new HttpError(400, 'Filename contains illegal NUL byte', 'INVALID_FILENAME');
  }

  let normalized = rawName.replace(/\\/g, '/').trim();
  normalized = normalized.replace(/^[a-zA-Z]:/, '').replace(/^\/+/, '');

  const rawSegments = normalized.split('/');
  const cleanSegments = [];
  for (const seg of rawSegments) {
    if (!seg || seg === '.') continue;
    if (seg === '..') {
      throw new HttpError(400, `Path traversal segment '..' is not allowed in '${rawName}'`, 'PATH_TRAVERSAL');
    }
    if (/[\x00-\x1f<>:"|?*]/.test(seg)) {
      throw new HttpError(400, `Unsupported control or reserved character in '${seg}'`, 'INVALID_FILENAME');
    }
    cleanSegments.push(seg);
  }

  if (cleanSegments.length === 0) {
    throw new HttpError(400, `Empty sanitized filename from '${rawName}'`, 'INVALID_FILENAME');
  }

  const joined = cleanSegments.join('/');
  if (joined.length > MAX_DISPLAY_PATH_LENGTH) {
    throw new HttpError(
      400,
      `Display path exceeds maximum length of ${MAX_DISPLAY_PATH_LENGTH} characters`,
      'INVALID_FILENAME'
    );
  }

  const ext = getExtension(joined);
  if (!EXTENSION_LANGUAGE_MAP[ext]) {
    throw new HttpError(
      400,
      `Unsupported file extension '${ext || '(none)'}' for '${joined}'. Supported: ${SUPPORTED_EXTENSIONS.join(', ')}`,
      'UNSUPPORTED_EXTENSION'
    );
  }

  return { displayPath: joined, ext };
}

function disambiguateDisplayPath(candidate, usedSet) {
  if (!usedSet.has(candidate)) {
    usedSet.add(candidate);
    return candidate;
  }

  const dir = path.posix.dirname(candidate);
  const ext = path.posix.extname(candidate);
  const base = path.posix.basename(candidate, ext);
  let counter = 2;
  while (true) {
    const suffix = ` (${counter})${ext}`;
    const prefix = dir === '.' ? '' : `${dir}/`;
    const roomForBase = Math.max(1, MAX_DISPLAY_PATH_LENGTH - prefix.length - suffix.length);
    const trimmedBase = base.slice(0, roomForBase);
    const full = `${prefix}${trimmedBase}${suffix}`;
    if (!usedSet.has(full)) {
      usedSet.add(full);
      return full;
    }
    counter += 1;
  }
}

function parseBool(raw, fallback) {
  if (raw === undefined || raw === null || raw === '') return fallback;
  if (typeof raw === 'boolean') return raw;
  const s = String(raw).trim().toLowerCase();
  if (s === 'true' || s === '1' || s === 'yes') return true;
  if (s === 'false' || s === '0' || s === 'no') return false;
  throw new HttpError(400, `Invalid boolean value '${raw}'`, 'INVALID_CONFIG');
}

function parseIntRange(raw, fallback, name, min, max, code = 'INVALID_CONFIG') {
  if (raw === undefined || raw === null || raw === '') return fallback;
  const n = Number(raw);
  if (!Number.isInteger(n) || n < min || n > max) {
    throw new HttpError(400, `${name} must be an integer between ${min} and ${max}`, code);
  }
  return n;
}

function parseFloatRange(raw, fallback, name, min, max) {
  if (raw === undefined || raw === null || raw === '') return fallback;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < min || n > max) {
    throw new HttpError(400, `${name} must be a finite number between ${min} and ${max}`, 'INVALID_CONFIG');
  }
  return n;
}

function validateAnalysisConfig(input = {}, base = {}) {
  const defaults = {
    k: 5,
    window: 4,
    threshold: 0,
    topN: 0,
    threads: 0,
    mode: 'indexed',
    similarityMode: 'hybrid',
    weightToken: 0.5,
    weightAst: 0.5,
    normalize: true,
    headerLanguage: 'c',
    ...base,
  };

  const k = parseIntRange(input.k, defaults.k, 'k', 1, 20);
  const window = parseIntRange(input.window, defaults.window, 'window', 1, 50);
  const threshold = parseFloatRange(input.threshold, defaults.threshold, 'threshold', 0, 100);
  const topN = parseIntRange(input.topN, defaults.topN, 'topN', 0, 10_000);
  const threads = parseIntRange(input.threads, defaults.threads, 'threads', 0, 64);

  const modeRaw = input.mode !== undefined ? String(input.mode).trim().toLowerCase() : defaults.mode;
  if (!VALID_COMPARISON_MODES.includes(modeRaw)) {
    throw new HttpError(400, `mode must be one of: ${VALID_COMPARISON_MODES.join(', ')}`, 'INVALID_CONFIG');
  }

  const simRaw = input.similarityMode !== undefined
    ? String(input.similarityMode).trim().toLowerCase()
    : defaults.similarityMode;
  if (!VALID_SIMILARITY_MODES.includes(simRaw)) {
    throw new HttpError(400, `similarityMode must be one of: ${VALID_SIMILARITY_MODES.join(', ')}`, 'INVALID_CONFIG');
  }

  const headerRaw = input.headerLanguage !== undefined
    ? String(input.headerLanguage).trim().toLowerCase()
    : defaults.headerLanguage;
  if (!VALID_HEADER_LANGUAGES.includes(headerRaw)) {
    throw new HttpError(400, `headerLanguage must be one of: ${VALID_HEADER_LANGUAGES.join(', ')}`, 'INVALID_CONFIG');
  }

  const wTok = parseFloatRange(input.weightToken, defaults.weightToken, 'weightToken', 0, 1);
  const wAst = parseFloatRange(input.weightAst, defaults.weightAst, 'weightAst', 0, 1);
  if (wTok + wAst <= 0) {
    throw new HttpError(400, 'weightToken + weightAst must be greater than 0', 'INVALID_CONFIG');
  }

  const normalize = parseBool(input.normalize, defaults.normalize);

  return {
    k,
    window,
    threshold,
    topN,
    threads,
    mode: modeRaw,
    similarityMode: simRaw,
    weightToken: Number((wTok / (wTok + wAst)).toFixed(4)),
    weightAst: Number((wAst / (wTok + wAst)).toFixed(4)),
    normalize,
    headerLanguage: headerRaw,
  };
}

function validateBenchmarkConfig(input = {}) {
  const files = parseIntRange(input.files, 40, 'files', 10, 200);
  const lines = parseIntRange(input.lines ?? input.linesPerFile, 60, 'lines', 20, 200);
  const seed = parseIntRange(input.seed, 42, 'seed', 0, 4_294_967_295);
  const threshold = parseFloatRange(input.threshold, 35, 'threshold', 0, 100);
  const threads = parseIntRange(input.threads, 0, 'threads', 0, 16);

  const simRaw = input.similarityMode !== undefined
    ? String(input.similarityMode).trim().toLowerCase()
    : 'hybrid';
  if (!VALID_SIMILARITY_MODES.includes(simRaw)) {
    throw new HttpError(400, `similarityMode must be one of: ${VALID_SIMILARITY_MODES.join(', ')}`, 'INVALID_CONFIG');
  }

  return {
    files,
    lines,
    seed,
    threshold,
    threads,
    similarityMode: simRaw,
  };
}

function validateExportFormat(raw) {
  const fmt = String(raw || 'json').trim().toLowerCase();
  if (!VALID_EXPORT_FORMATS.includes(fmt)) {
    throw new HttpError(400, `format must be one of: ${VALID_EXPORT_FORMATS.join(', ')}`, 'INVALID_FORMAT');
  }
  return fmt;
}

function validateListJobsQuery(query = {}) {
  const limit = parseIntRange(query.limit, 50, 'limit', 1, 200, 'INVALID_QUERY');
  const offset = parseIntRange(query.offset, 0, 'offset', 0, 1_000_000, 'INVALID_QUERY');
  const rawStatus = query.status !== undefined ? String(query.status).trim().toLowerCase() : '';
  if (rawStatus !== '' && !VALID_JOB_STATUSES.includes(rawStatus)) {
    throw new HttpError(
      400,
      `status must be one of: ${VALID_JOB_STATUSES.join(', ')}`,
      'INVALID_QUERY'
    );
  }
  return { limit, offset, status: rawStatus };
}

function validatePositiveQueryLimit(raw, name, defaultVal, maxVal) {
  return parseIntRange(raw, defaultVal, name, 1, maxVal, 'INVALID_QUERY');
}

module.exports = {
  EXTENSION_LANGUAGE_MAP,
  SUPPORTED_EXTENSIONS,
  VALID_COMPARISON_MODES,
  VALID_SIMILARITY_MODES,
  VALID_HEADER_LANGUAGES,
  VALID_EXPORT_FORMATS,
  VALID_JOB_STATUSES,
  MAX_DISPLAY_PATH_LENGTH,
  HttpError,
  getExtension,
  detectPreviewLanguage,
  sanitizeDisplayPath,
  disambiguateDisplayPath,
  validateAnalysisConfig,
  validateBenchmarkConfig,
  validateExportFormat,
  validateListJobsQuery,
  validatePositiveQueryLimit,
};
