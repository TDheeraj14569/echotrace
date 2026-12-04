const fs = require('node:fs');
const path = require('node:path');
const express = require('express');
const { HttpError, validateExportFormat } = require('../validation');
const { assertValidUuid, assertValidFileId } = require('../middleware/security');

function isPathInside(parentDir, targetPath) {
  const base = path.resolve(parentDir);
  const resolved = path.resolve(targetPath);
  const baseNorm = process.platform === 'win32' ? base.toLowerCase() : base;
  const targetNorm = process.platform === 'win32' ? resolved.toLowerCase() : resolved;
  return targetNorm === baseNorm || targetNorm.startsWith(baseNorm + path.sep);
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
      const limit = req.query.limit !== undefined ? Number(req.query.limit) : 50;
      const offset = req.query.offset !== undefined ? Number(req.query.offset) : 0;
      const status = typeof req.query.status === 'string' ? req.query.status.trim().toLowerCase() : '';

      const rows = store.listJobs({ limit, offset, status });
      res.json({
        total: store.countJobs(),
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
