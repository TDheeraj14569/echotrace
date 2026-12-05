const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const express = require('express');
const Busboy = require('busboy');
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

function streamMultipartToDisk(req, config, jobStorageDir) {
  return new Promise((resolve, reject) => {
    const contentType = String(req.headers['content-type'] || '');
    if (!contentType.toLowerCase().includes('multipart/form-data')) {
      reject(new HttpError(400, 'Expected multipart/form-data upload payload', 'NO_FILES'));
      return;
    }

    const contentLength = Number(req.headers['content-length']);
    const multipartBudget = config.maxTotalUploadBytes + 512 * 1024;
    if (Number.isFinite(contentLength) && contentLength > multipartBudget) {
      reject(
        new HttpError(
          413,
          `Total upload payload (${contentLength} bytes) exceeds limit (${config.maxTotalUploadBytes} bytes)`,
          'PAYLOAD_TOO_LARGE'
        )
      );
      return;
    }

    fs.mkdirSync(path.join(jobStorageDir, 'submissions'), { recursive: true });
    fs.mkdirSync(path.join(jobStorageDir, 'baseline'), { recursive: true });

    let bb;
    try {
      bb = Busboy({
        headers: req.headers,
        limits: {
          fieldNameSize: 128,
          fieldSize: 512 * 1024,
          fields: 50,
          fileSize: config.maxFileSizeBytes,
          files: config.maxFilesPerJob + config.maxBaselineFiles,
        },
      });
    } catch (err) {
      reject(new HttpError(400, `Invalid multipart headers: ${err.message}`, 'UPLOAD_ERROR'));
      return;
    }

    const fields = Object.create(null);
    const uploadedSubmissions = [];
    const uploadedBaseline = [];
    const writePromises = [];
    const streamClosePromises = [];
    const activeStreams = new Set();
    const activeFileStreams = new Set();
    let totalBytes = 0;
    let rawBytes = 0;
    let settled = false;

    const fail = (err) => {
      if (settled) return;
      settled = true;
      req.unpipe(bb);
      for (const fsStream of activeFileStreams) {
        try {
          fsStream.resume();
        } catch (_) {
          // Ignore resume failure.
        }
      }
      activeFileStreams.clear();
      for (const ws of activeStreams) {
        try {
          ws.destroy();
        } catch (_) {
          // Ignore destroy failure.
        }
      }
      bb.removeAllListeners();
      req.resume();
      Promise.allSettled(streamClosePromises).finally(() => reject(err));
    };

    bb.on('field', (name, val, info) => {
      if (settled) return;
      if (info?.valueTruncated) {
        fail(new HttpError(400, `Form field '${name}' exceeds maximum metadata size`, 'INVALID_METADATA'));
        return;
      }
      if (name === '__proto__' || name === 'constructor' || name === 'prototype') {
        fail(new HttpError(400, `Forbidden form field name '${name}'`, 'INVALID_METADATA'));
        return;
      }
      fields[name] = val;
    });

    bb.on('filesLimit', () => {
      fail(new HttpError(400, 'Upload exceeds maximum allowed file count', 'TOO_MANY_FILES'));
    });

    bb.on('fieldsLimit', () => {
      fail(new HttpError(400, 'Upload contains too many form fields', 'INVALID_METADATA'));
    });

    bb.on('file', (fieldname, fileStream, info) => {
      if (settled) {
        fileStream.resume();
        return;
      }

      if (fieldname !== 'files' && fieldname !== 'baselineFiles') {
        fileStream.resume();
        fail(new HttpError(400, `Unexpected upload field '${fieldname}'`, 'UPLOAD_ERROR'));
        return;
      }

      const role = fieldname === 'baselineFiles' ? 'baseline' : 'submission';
      if (role === 'submission' && uploadedSubmissions.length >= config.maxFilesPerJob) {
        fileStream.resume();
        fail(new HttpError(400, `Submission exceeds limit of ${config.maxFilesPerJob} files`, 'TOO_MANY_FILES'));
        return;
      }
      if (role === 'baseline' && uploadedBaseline.length >= config.maxBaselineFiles) {
        fileStream.resume();
        fail(new HttpError(400, `Baseline upload exceeds limit of ${config.maxBaselineFiles} files`, 'TOO_MANY_FILES'));
        return;
      }

      const fileId = `f_${crypto.randomBytes(12).toString('hex')}`;
      const origExt = path.posix.extname(String(info?.filename || '')).replace(/[^.a-zA-Z0-9]/g, '').slice(0, 12);
      const storageName = `${fileId}${origExt || '.src'}`;
      const diskPath = path.join(jobStorageDir, role === 'baseline' ? 'baseline' : 'submissions', storageName);

      const hasher = crypto.createHash('sha256');
      const ws = fs.createWriteStream(diskPath, { flags: 'wx' });
      activeStreams.add(ws);
      activeFileStreams.add(fileStream);
      streamClosePromises.push(new Promise((resClose) => ws.once('close', resClose)));
      let fileBytes = 0;

      const entry = {
        id: fileId,
        role,
        originalname: info?.filename || '',
        diskPath,
        sizeBytes: 0,
        sha256: '',
      };

      if (role === 'submission') {
        uploadedSubmissions.push(entry);
      } else {
        uploadedBaseline.push(entry);
      }

      const wp = new Promise((resWrite, rejWrite) => {
        ws.on('finish', () => {
          activeStreams.delete(ws);
          activeFileStreams.delete(fileStream);
          entry.sizeBytes = fileBytes;
          entry.sha256 = hasher.digest('hex');
          resWrite();
        });
        ws.on('error', (err) => {
          activeStreams.delete(ws);
          activeFileStreams.delete(fileStream);
          try {
            fileStream.resume();
          } catch (_) {
            // Ignore resume errors on abort.
          }
          const wrapped = new HttpError(500, `Failed writing uploaded source stream: ${err.message}`, 'UPLOAD_IO_ERROR');
          rejWrite(wrapped);
          fail(wrapped);
        });
      });
      wp.catch(() => {});
      writePromises.push(wp);

      fileStream.on('data', (chunk) => {
        if (settled) return;
        fileBytes += chunk.length;
        totalBytes += chunk.length;
        if (totalBytes > config.maxTotalUploadBytes) {
          ws.destroy();
          fileStream.resume();
          fail(
            new HttpError(
              413,
              `Total upload payload exceeds limit (${config.maxTotalUploadBytes} bytes)`,
              'PAYLOAD_TOO_LARGE'
            )
          );
          return;
        }
        hasher.update(chunk);
        if (!ws.write(chunk)) {
          fileStream.pause();
          ws.once('drain', () => {
            if (!settled) fileStream.resume();
          });
        }
      });

      fileStream.on('limit', () => {
        activeFileStreams.delete(fileStream);
        ws.destroy();
        fail(
          new HttpError(
            413,
            `File exceeds maximum allowed size of ${config.maxFileSizeBytes} bytes`,
            'FILE_TOO_LARGE'
          )
        );
      });

      fileStream.on('error', (err) => {
        activeFileStreams.delete(fileStream);
        ws.destroy();
        fail(new HttpError(400, `Upload stream error: ${err.message}`, 'UPLOAD_ERROR'));
      });

      fileStream.on('end', () => {
        activeFileStreams.delete(fileStream);
        if (!settled) {
          ws.end();
        }
      });
    });

    bb.on('error', (err) => {
      fail(new HttpError(400, `Upload parse error: ${err.message}`, 'UPLOAD_ERROR'));
    });

    bb.on('close', async () => {
      if (settled) return;
      try {
        await Promise.all(writePromises);
        if (settled) return;
        settled = true;
        resolve({ fields, submissions: uploadedSubmissions, baseline: uploadedBaseline });
      } catch (err) {
        fail(err instanceof HttpError ? err : new HttpError(500, 'Failed writing uploaded source stream', 'UPLOAD_IO_ERROR'));
      }
    });

    req.on('data', (chunk) => {
      if (settled) return;
      rawBytes += chunk.length;
      if (rawBytes > multipartBudget) {
        fail(
          new HttpError(
            413,
            `Total multipart request exceeds limit (${multipartBudget} bytes)`,
            'PAYLOAD_TOO_LARGE'
          )
        );
      }
    });

    req.on('close', () => {
      if (!req.complete && !settled) {
        fail(new HttpError(499, 'Upload request aborted by client', 'CLIENT_ABORTED'));
      }
    });

    req.pipe(bb);
  });
}

function createUploadRouter(config, store) {
  const router = express.Router();

  router.post('/', async (req, res, next) => {
    const jobId = crypto.randomUUID();
    const jobStorageDir = path.resolve(config.uploadDir, jobId);

    try {
      const parsed = await streamMultipartToDisk(req, config, jobStorageDir);
      const { fields, submissions: submissionRaw, baseline: baselineRaw } = parsed;

      if (submissionRaw.length === 0) {
        throw new HttpError(400, 'At least one submission source file is required in field "files"', 'NO_FILES');
      }

      let configInput = {};
      if (fields.config !== undefined && fields.config !== '') {
        try {
          configInput = JSON.parse(fields.config);
        } catch (_) {
          throw new HttpError(400, 'Field "config" must be valid JSON', 'INVALID_CONFIG');
        }
        if (!configInput || typeof configInput !== 'object' || Array.isArray(configInput)) {
          throw new HttpError(400, 'Field "config" must be a JSON object', 'INVALID_CONFIG');
        }
      }

      const mergedConfigInput = { ...fields, ...configInput };
      const validatedConfig = validateAnalysisConfig(mergedConfigInput);

      const filePaths = parseOptionalJsonArray(fields.filePaths, 'filePaths');
      if (filePaths && filePaths.length !== submissionRaw.length) {
        throw new HttpError(400, 'filePaths array length must match uploaded files count', 'INVALID_METADATA');
      }

      const baselinePaths = parseOptionalJsonArray(fields.baselinePaths, 'baselinePaths');
      if (baselinePaths && baselinePaths.length !== baselineRaw.length) {
        throw new HttpError(400, 'baselinePaths array length must match baselineFiles count', 'INVALID_METADATA');
      }

      const usedSubmissionPaths = new Set();
      const usedBaselinePaths = new Set();
      const preparedFiles = [];

      const prepareGroup = (items, customPaths, role, usedSet) => {
        items.forEach((item, idx) => {
          const candidateName = (customPaths && typeof customPaths[idx] === 'string' && customPaths[idx].trim())
            ? customPaths[idx]
            : item.originalname;

          const { displayPath } = sanitizeDisplayPath(candidateName);
          const uniqueDisplay = disambiguateDisplayPath(displayPath, usedSet);

          preparedFiles.push({
            id: item.id,
            job_id: jobId,
            role,
            display_path: uniqueDisplay,
            original_name: String(item.originalname || uniqueDisplay).slice(0, 260),
            disk_path: item.diskPath,
            language: detectPreviewLanguage(uniqueDisplay, validatedConfig.headerLanguage),
            size_bytes: item.sizeBytes,
            sha256: item.sha256,
          });
        });
      };

      prepareGroup(submissionRaw, filePaths, 'submission', usedSubmissionPaths);
      prepareGroup(baselineRaw, baselinePaths, 'baseline', usedBaselinePaths);

      if (baselineRaw.length === 0) {
        try {
          fs.rmdirSync(path.join(jobStorageDir, 'baseline'));
        } catch (_) {
          // Ignore optional empty baseline dir cleanup.
        }
      }

      const rawName = typeof fields.name === 'string' ? fields.name.trim() : '';
      const jobName = rawName
        ? rawName.slice(0, 120)
        : `Analysis (${submissionRaw.length} file${submissionRaw.length === 1 ? '' : 's'})`;

      const now = new Date().toISOString();
      store.createJobWithFiles(
        {
          id: jobId,
          name: jobName,
          status: 'pending',
          stage: 'uploaded',
          config_json: JSON.stringify(validatedConfig),
          manifest_path: null,
          storage_dir: jobStorageDir,
          created_at: now,
          updated_at: now,
        },
        preparedFiles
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
      if (fs.existsSync(jobStorageDir)) {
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
