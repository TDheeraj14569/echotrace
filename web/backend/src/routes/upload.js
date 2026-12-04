const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const express = require('express');
const multer = require('multer');
const {
  HttpError,
  detectPreviewLanguage,
  sanitizeDisplayPath,
  disambiguateDisplayPath,
  validateAnalysisConfig,
} = require('../validation');

function parseOptionalJsonArray(raw, fieldName) {
  if (raw === undefined || raw === null || raw === '') return null;
  let parsed;
  try {
    parsed = typeof raw === 'string' ? JSON.parse(raw) : raw;
  } catch (_) {
    throw new HttpError(400, `${fieldName} must be valid JSON`, 'INVALID_METADATA');
  }
  if (!Array.isArray(parsed)) {
    throw new HttpError(400, `${fieldName} must be a JSON array`, 'INVALID_METADATA');
  }
  return parsed;
}

function createUploadRouter(config, store) {
  const router = express.Router();

  const upload = multer({
    storage: multer.memoryStorage(),
    limits: {
      fileSize: config.maxFileSizeBytes,
      files: config.maxFilesPerJob + config.maxBaselineFiles,
      fields: 50,
    },
  }).fields([
    { name: 'files', maxCount: config.maxFilesPerJob },
    { name: 'baselineFiles', maxCount: config.maxBaselineFiles },
  ]);

  function runMulter(req, res, next) {
    upload(req, res, (err) => {
      if (!err) return next();
      if (err instanceof multer.MulterError) {
        if (err.code === 'LIMIT_FILE_SIZE') {
          return next(
            new HttpError(
              413,
              `File exceeds maximum allowed size of ${config.maxFileSizeBytes} bytes`,
              'FILE_TOO_LARGE'
            )
          );
        }
        if (err.code === 'LIMIT_FILE_COUNT') {
          return next(
            new HttpError(400, 'Upload exceeds maximum allowed file count', 'TOO_MANY_FILES')
          );
        }
        return next(new HttpError(400, `Upload error: ${err.message}`, 'UPLOAD_ERROR'));
      }
      return next(err);
    });
  }

  router.post('/', runMulter, (req, res, next) => {
    let jobStorageDir = null;
    try {
      const submissionRaw = Array.isArray(req.files?.files) ? req.files.files : [];
      const baselineRaw = Array.isArray(req.files?.baselineFiles) ? req.files.baselineFiles : [];

      if (submissionRaw.length === 0) {
        throw new HttpError(400, 'At least one submission source file is required in field "files"', 'NO_FILES');
      }
      if (submissionRaw.length > config.maxFilesPerJob) {
        throw new HttpError(
          400,
          `Submission exceeds limit of ${config.maxFilesPerJob} files`,
          'TOO_MANY_FILES'
        );
      }
      if (baselineRaw.length > config.maxBaselineFiles) {
        throw new HttpError(
          400,
          `Baseline upload exceeds limit of ${config.maxBaselineFiles} files`,
          'TOO_MANY_FILES'
        );
      }

      const totalBytes = [...submissionRaw, ...baselineRaw].reduce((acc, f) => acc + f.buffer.length, 0);
      if (totalBytes > config.maxTotalUploadBytes) {
        throw new HttpError(
          413,
          `Total upload payload (${totalBytes} bytes) exceeds limit (${config.maxTotalUploadBytes} bytes)`,
          'PAYLOAD_TOO_LARGE'
        );
      }

      let configInput = {};
      if (req.body?.config !== undefined && req.body.config !== '') {
        try {
          configInput = typeof req.body.config === 'string'
            ? JSON.parse(req.body.config)
            : req.body.config;
        } catch (_) {
          throw new HttpError(400, 'Field "config" must be valid JSON', 'INVALID_CONFIG');
        }
        if (!configInput || typeof configInput !== 'object' || Array.isArray(configInput)) {
          throw new HttpError(400, 'Field "config" must be a JSON object', 'INVALID_CONFIG');
        }
      }

      const mergedConfigInput = { ...req.body, ...configInput };
      const validatedConfig = validateAnalysisConfig(mergedConfigInput);

      const filePaths = parseOptionalJsonArray(req.body?.filePaths, 'filePaths');
      if (filePaths && filePaths.length !== submissionRaw.length) {
        throw new HttpError(400, 'filePaths array length must match uploaded files count', 'INVALID_METADATA');
      }

      const baselinePaths = parseOptionalJsonArray(req.body?.baselinePaths, 'baselinePaths');
      if (baselinePaths && baselinePaths.length !== baselineRaw.length) {
        throw new HttpError(400, 'baselinePaths array length must match baselineFiles count', 'INVALID_METADATA');
      }

      const jobId = crypto.randomUUID();
      jobStorageDir = path.resolve(config.uploadDir, jobId);

      const usedSubmissionPaths = new Set();
      const usedBaselinePaths = new Set();
      const preparedFiles = [];

      const prepareGroup = (items, customPaths, role, usedSet) => {
        items.forEach((item, idx) => {
          const candidateName = (customPaths && typeof customPaths[idx] === 'string' && customPaths[idx].trim())
            ? customPaths[idx]
            : item.originalname;

          const { displayPath, ext } = sanitizeDisplayPath(candidateName);
          const uniqueDisplay = disambiguateDisplayPath(displayPath, usedSet);
          const fileId = `f_${crypto.randomBytes(12).toString('hex')}`;
          const storageName = `${fileId}${ext}`;
          const diskPath = path.join(jobStorageDir, role === 'baseline' ? 'baseline' : 'submissions', storageName);
          const sha256 = crypto.createHash('sha256').update(item.buffer).digest('hex');

          preparedFiles.push({
            id: fileId,
            job_id: jobId,
            role,
            display_path: uniqueDisplay,
            original_name: String(item.originalname || uniqueDisplay).slice(0, 260),
            disk_path: diskPath,
            language: detectPreviewLanguage(uniqueDisplay, validatedConfig.headerLanguage),
            size_bytes: item.buffer.length,
            sha256,
            buffer: item.buffer,
          });
        });
      };

      prepareGroup(submissionRaw, filePaths, 'submission', usedSubmissionPaths);
      prepareGroup(baselineRaw, baselinePaths, 'baseline', usedBaselinePaths);

      const rawName = typeof req.body?.name === 'string' ? req.body.name.trim() : '';
      const jobName = rawName
        ? rawName.slice(0, 120)
        : `Analysis (${submissionRaw.length} file${submissionRaw.length === 1 ? '' : 's'})`;

      fs.mkdirSync(path.join(jobStorageDir, 'submissions'), { recursive: true });
      if (baselineRaw.length > 0) {
        fs.mkdirSync(path.join(jobStorageDir, 'baseline'), { recursive: true });
      }

      for (const pf of preparedFiles) {
        fs.writeFileSync(pf.disk_path, pf.buffer);
      }

      const now = new Date().toISOString();
      store.createJobWithFiles(
        {
          id: jobId,
          name: jobName,
          status: 'pending',
          stage: 'queued',
          config_json: JSON.stringify(validatedConfig),
          manifest_path: null,
          storage_dir: jobStorageDir,
          created_at: now,
          updated_at: now,
        },
        preparedFiles.map(({ buffer: _buf, ...record }) => record)
      );

      res.status(201).json({
        jobId,
        name: jobName,
        status: 'pending',
        filesCount: submissionRaw.length,
        baselineCount: baselineRaw.length,
        config: validatedConfig,
        files: preparedFiles
          .filter((f) => f.role === 'submission')
          .map((f) => ({
            fileId: f.id,
            displayPath: f.display_path,
            language: f.language,
            sizeBytes: f.size_bytes,
            sha256: f.sha256,
          })),
        baselineFiles: preparedFiles
          .filter((f) => f.role === 'baseline')
          .map((f) => ({
            fileId: f.id,
            displayPath: f.display_path,
            language: f.language,
            sizeBytes: f.size_bytes,
            sha256: f.sha256,
          })),
      });
    } catch (err) {
      if (jobStorageDir && fs.existsSync(jobStorageDir)) {
        try {
          fs.rmSync(jobStorageDir, { recursive: true, force: true });
        } catch (_) {
          // Best-effort cleanup after failure.
        }
      }
      next(err);
    }
  });

  return router;
}

module.exports = { createUploadRouter };
