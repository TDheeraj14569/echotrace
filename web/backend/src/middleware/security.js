const crypto = require('node:crypto');
const helmet = require('helmet');
const cors = require('cors');
const { HttpError } = require('../validation');

const UUID_RE = /^[0-9a-f]{8}-[0-9a-f]{4}-[1-5][0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i;
const FILE_ID_RE = /^[a-zA-Z0-9_-]{1,80}$/;

function createSecurityHeaders() {
  return helmet({
    contentSecurityPolicy: {
      directives: {
        defaultSrc: ["'self'"],
        scriptSrc: ["'self'"],
        styleSrc: ["'self'", "'unsafe-inline'"],
        imgSrc: ["'self'", 'data:', 'blob:'],
        connectSrc: ["'self'"],
        fontSrc: ["'self'"],
        objectSrc: ["'none'"],
        frameAncestors: ["'none'"],
        baseUri: ["'self'"],
        formAction: ["'self'"],
        upgradeInsecureRequests: null,
      },
    },
    crossOriginEmbedderPolicy: false,
    referrerPolicy: { policy: 'strict-origin-when-cross-origin' },
  });
}

function isSameOriginRequest(req, origin) {
  try {
    const originHost = new URL(origin).host.toLowerCase();
    const trustProxy = Boolean(req.app && req.app.get('trust proxy'));
    const forwardedHost = trustProxy ? req.get('x-forwarded-host') : '';
    const rawHost = String(forwardedHost || req.get('host') || '').split(',')[0].trim().toLowerCase();
    return Boolean(originHost && rawHost && originHost === rawHost);
  } catch {
    return false;
  }
}

function createCorsMiddleware(allowedOrigins) {
  const originSet = new Set(allowedOrigins || []);
  return cors((req, callback) => {
    const origin = req.get('origin');
    const baseOpts = {
      methods: ['GET', 'POST', 'DELETE', 'OPTIONS'],
      allowedHeaders: ['Content-Type', 'X-API-Key', 'Authorization'],
      maxAge: 600,
    };
    if (!origin || originSet.has(origin) || isSameOriginRequest(req, origin)) {
      return callback(null, { ...baseOpts, origin: true });
    }
    return callback(new HttpError(403, `Origin '${origin}' is not permitted by CORS`, 'CORS_FORBIDDEN'));
  });
}

function timingSafeMatch(expected, actual) {
  if (typeof actual !== 'string' || actual.length === 0) return false;
  const a = Buffer.from(expected, 'utf8');
  const b = Buffer.from(actual, 'utf8');
  if (a.length !== b.length) return false;
  return crypto.timingSafeEqual(a, b);
}

function createApiKeyMiddleware(config) {
  return function requireApiKey(req, _res, next) {
    if (!config.apiKey || req.path === '/health') {
      return next();
    }
    const headerKey = req.get('x-api-key');
    const authHeader = req.get('authorization');
    const bearer = authHeader && authHeader.toLowerCase().startsWith('bearer ')
      ? authHeader.slice(7).trim()
      : '';
    const candidate = headerKey || bearer;

    if (!timingSafeMatch(config.apiKey, candidate)) {
      return next(new HttpError(401, 'Valid API key required', 'UNAUTHORIZED'));
    }
    return next();
  };
}

function assertValidUuid(value, fieldName = 'id') {
  if (typeof value !== 'string' || !UUID_RE.test(value)) {
    throw new HttpError(400, `Invalid UUID format for '${fieldName}'`, 'INVALID_ID');
  }
  return value.toLowerCase();
}

function assertValidFileId(value) {
  if (typeof value !== 'string' || !FILE_ID_RE.test(value)) {
    throw new HttpError(400, 'Invalid fileId format', 'INVALID_FILE_ID');
  }
  return value;
}

module.exports = {
  createSecurityHeaders,
  createCorsMiddleware,
  createApiKeyMiddleware,
  assertValidUuid,
  assertValidFileId,
};
