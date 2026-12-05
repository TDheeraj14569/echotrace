const fs = require('node:fs');
const path = require('node:path');
const express = require('express');
const { HttpError, validateExportFormat, validateListJobsQuery } = require('../validation');
const { assertValidUuid, assertValidFileId } = require('../middleware/security');

function isPathInside(parentDir, targetPath) {
  const baseLex = path.resolve(parentDir);
  const targetLex = path.resolve(targetPath);
  const baseNormLex = process.platform === 'win32' ? baseLex.toLowerCase() : baseLex;
  const targetNormLex = process.platform === 'win32' ? targetLex.toLowerCase() : targetLex;

  if (targetNormLex !== baseNormLex && !targetNormLex.startsWith(baseNormLex + path.sep)) {
    return false;
  }

  // When paths exist on disk, verify symlink-resolved real paths also stay confined inside parentDir.
  if (fs.existsSync(baseLex) && fs.existsSync(targetLex)) {
    try {
      const baseReal = fs.realpathSync(baseLex);
      const targetReal = fs.realpathSync(targetLex);
      const bNorm = process.platform === 'win32' ? baseReal.toLowerCase() : baseReal;
      const tNorm = process.platform === 'win32' ? targetReal.toLowerCase() : targetReal;
      return tNorm === bNorm || tNorm.startsWith(bNorm + path.sep);
    } catch (_) {
      return false;
    }
  }

  return true;
}

function buildApiResultPayload(job, dbFiles, report) {
  const fileByPath = new Map();
  const reportFileByPath = new Map();
  for (const rf of report.files || []) {
    reportFileByPath.set(rf.path, rf);
  }

  const files = dbFiles.map((df) => {
    if (df.role === 'submission') {
      fileByPath.set(df.display_path, df.id);
    }
    const rf = df.role === 'submission' ? reportFileByPath.get(df.display_path) : null;
    return {
      fileId: df.id,
      engineId: rf ? rf.id : null,
      role: df.role,
      displayPath: df.display_path,
      language: rf ? rf.language : df.language,
      languageSlug: rf ? rf.language_slug : undefined,
      sizeBytes: df.size_bytes,
      sha256: df.sha256,
      parseStatus: rf ? rf.parse_status : df.parse_status,
      evidenceStatus: rf ? rf.evidence_status : df.evidence_status,
      tokens: rf ? rf.tokens : df.token_count,
      astSymbols: rf ? rf.ast_symbols : df.ast_symbol_count,
      tokenFingerprints: rf ? rf.token_fingerprints : undefined,
      astFingerprints: rf ? rf.ast_fingerprints : undefined,
      fingerprints: df.fingerprint_count ?? ((rf?.token_fingerprints ?? 0) + (rf?.ast_fingerprints ?? 0)),
      baselineSuppressedToken: rf ? rf.baseline_suppressed_token : 0,
      baselineSuppressedAst: rf ? rf.baseline_suppressed_ast : 0,
      functionsExtracted: rf ? rf.functions_extracted : df.function_count,
      hasSyntaxErrors: rf ? Boolean(rf.has_syntax_errors) : false,
      diagnostics: rf ? (rf.diagnostics || []) : JSON.parse(df.diagnostics_json || '[]'),
    };
  });

  const matches = (report.matches || []).map((m) => ({
    ...m,
    lhsFileId: fileByPath.get(m.file_a) || null,
    rhsFileId: fileByPath.get(m.file_b) || null,
  }));

  const functionMatches = (report.function_matches || []).map((fm) => ({
    ...fm,
    lhsFileId: fileByPath.get(fm.file_a) || null,
    rhsFileId: fileByPath.get(fm.file_b) || null,
  }));

  const rawGraph = report.graph || { summary: {}, nodes: [], edges: [], clusters: [] };
  const graph = {
    ...rawGraph,
    nodes: (rawGraph.nodes || []).map((n) => ({
      ...n,
      fileId: fileByPath.get(n.path) || null,
    })),
  };

  return {
    job: {
      id: job.id,
      name: job.name,
      status: job.status,
      stage: job.stage,
      config: JSON.parse(job.config_json),
      createdAt: job.created_at,
      startedAt: job.started_at,
      completedAt: job.completed_at,
      updatedAt: job.updated_at,
    },
    metadata: {
      schemaVersion: report.schema_version,
      tool: report.tool,
      version: report.version,
      algorithmVersion: report.algorithm_version,
      parser: report.parser,
      timestamp: report.timestamp,
      durationMs: report.duration_ms,
    },
    parameters: report.parameters,
    baseline: report.baseline,
    summary: report.summary,
    warnings: report.warnings || [],
    files,
    matches,
    functionMatches,
    graph,
  };
}

function createResultsRouter(store, engine) {
  const router = express.Router();

  router.get('/', (req, res, next) => {
    try {
      const { limit, offset, status } = validateListJobsQuery(req.query);
      const rows = store.listJobs({ limit, offset, status });
      res.json({
        total: store.countJobs({ status }),
        items: rows.map((r) => ({
          id: r.id,
          name: r.name,
          status: r.status,
          stage: r.stage,
          filesCount: r.submission_count,
          baselineCount: r.baseline_count,
          config: JSON.parse(r.config_json),
          summary: r.summary_json ? JSON.parse(r.summary_json) : null,
          error: r.error_message,
          createdAt: r.created_at,
          startedAt: r.started_at,
          completedAt: r.completed_at,
          updatedAt: r.updated_at,
        })),
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/:id', (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const job = store.getJob(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      if (job.status !== 'completed' || !job.report_json) {
        throw new HttpError(
          409,
          job.error_message || `Job is currently '${job.status}'`,
          'JOB_NOT_COMPLETED',
          { status: job.status, stage: job.stage, error: job.error_message }
        );
      }

      const dbFiles = store.getJobFiles(id);
      const report = JSON.parse(job.report_json);
      res.json(buildApiResultPayload(job, dbFiles, report));
    } catch (err) {
      next(err);
    }
  });

  router.get('/:id/graph', (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const job = store.getJob(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      if (job.status !== 'completed' || !job.graph_json) {
        throw new HttpError(
          409,
          `Graph is unavailable because job status is '${job.status}'`,
          'JOB_NOT_COMPLETED',
          { status: job.status }
        );
      }
      const dbFiles = store.getJobFiles(id);
      const fileByPath = new Map(
        dbFiles.filter((f) => f.role === 'submission').map((f) => [f.display_path, f.id])
      );
      const rawGraph = JSON.parse(job.graph_json);
      res.json({
        jobId: id,
        graph: {
          ...rawGraph,
          nodes: (rawGraph.nodes || []).map((n) => ({
            ...n,
            fileId: fileByPath.get(n.path) || null,
          })),
        },
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/:id/files/:fileId', (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const fileId = assertValidFileId(req.params.fileId);

      const job = store.getJobMeta(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      const file = store.getJobFileById(id, fileId);
      if (!file) {
        throw new HttpError(404, `File '${fileId}' not found in job '${id}'`, 'FILE_NOT_FOUND');
      }
      if (!isPathInside(job.storage_dir, file.disk_path)) {
        throw new HttpError(403, 'Refused access outside job storage directory', 'PATH_TRAVERSAL');
      }
      if (!fs.existsSync(file.disk_path)) {
        throw new HttpError(404, 'Stored source file no longer exists on disk', 'FILE_MISSING');
      }

      const content = fs.readFileSync(file.disk_path, 'utf8');
      res.json({
        jobId: id,
        fileId: file.id,
        role: file.role,
        displayPath: file.display_path,
        language: file.language,
        sizeBytes: file.size_bytes,
        sha256: file.sha256,
        parseStatus: file.parse_status,
        evidenceStatus: file.evidence_status,
        diagnostics: JSON.parse(file.diagnostics_json || '[]'),
        content,
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/:id/compare', async (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const lhsFileId = assertValidFileId(req.query.lhsFileId);
      const rhsFileId = assertValidFileId(req.query.rhsFileId);
      if (lhsFileId === rhsFileId) {
        throw new HttpError(400, 'Cannot compare a submission file against itself', 'INVALID_COMPARE_PAIR');
      }

      const job = store.getJobMeta(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      if (job.status !== 'completed') {
        throw new HttpError(409, `Comparison requires a completed job (currently '${job.status}')`, 'JOB_NOT_COMPLETED', {
          status: job.status,
        });
      }

      const lhs = store.getJobFileById(id, lhsFileId);
      const rhs = store.getJobFileById(id, rhsFileId);
      if (!lhs || !rhs) {
        throw new HttpError(404, 'Requested submission file(s) not found in job', 'FILE_NOT_FOUND');
      }
      if (lhs.role !== 'submission' || rhs.role !== 'submission') {
        throw new HttpError(400, 'Pair comparison is only supported between submission files', 'INVALID_COMPARE_PAIR');
      }
      if (!isPathInside(job.storage_dir, lhs.disk_path) || !isPathInside(job.storage_dir, rhs.disk_path)) {
        throw new HttpError(403, 'Refused access outside job storage directory', 'PATH_TRAVERSAL');
      }
      if (!fs.existsSync(lhs.disk_path) || !fs.existsSync(rhs.disk_path)) {
        throw new HttpError(404, 'Stored source file(s) no longer exist on disk', 'FILE_MISSING');
      }

      const jobConfig = JSON.parse(job.config_json);
      const comparison = await engine.comparePair(lhs, rhs, jobConfig);
      res.json({
        jobId: id,
        lhsFileId: lhs.id,
        rhsFileId: rhs.id,
        ...comparison,
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/:id/export', async (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const format = validateExportFormat(req.query.format);

      const job = store.getJob(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }

      const exported = await engine.exportReport(job, format);
      res.setHeader('Content-Type', exported.contentType);
      res.setHeader('Content-Disposition', `attachment; filename="${exported.filename}"`);
      if (format === 'html') {
        res.setHeader('Content-Security-Policy', "default-src 'none'; style-src 'unsafe-inline';");
      }
      res.send(exported.body);
    } catch (err) {
      next(err);
    }
  });

  router.delete('/:id', async (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const job = store.getJobMeta(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }

      if (job.status === 'pending' || job.status === 'running') {
        await engine.cancelJob(id);
      }

      const deleted = store.deleteJob(id);
      if (job.storage_dir && fs.existsSync(job.storage_dir)) {
        fs.rmSync(job.storage_dir, { recursive: true, force: true });
      }

      res.json({ deleted, jobId: id });
    } catch (err) {
      next(err);
    }
  });

  return router;
}

module.exports = { createResultsRouter, isPathInside };
