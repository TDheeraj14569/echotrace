const express = require('express');
const { HttpError, validateAnalysisConfig } = require('../validation');
const { assertValidUuid } = require('../middleware/security');

function createAnalysisRouter(store, engine) {
  const router = express.Router();

  router.post('/:id/start', (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const job = store.getJobMeta(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      if (job.status !== 'pending') {
        throw new HttpError(
          409,
          `Cannot start job in status '${job.status}' (must be 'pending')`,
          'INVALID_STATE_TRANSITION',
          { status: job.status }
        );
      }

      if (req.body && Object.keys(req.body).length > 0) {
        const currentCfg = JSON.parse(job.config_json);
        const updatedCfg = validateAnalysisConfig(req.body, currentCfg);
        store.updateJobConfig(id, updatedCfg);
      }

      engine.enqueue(id);
      const updated = store.getJobMeta(id);

      res.status(202).json({
        jobId: updated.id,
        status: updated.status,
        stage: updated.stage,
        config: JSON.parse(updated.config_json),
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/:id/status', (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const job = store.getJobMeta(id);
      if (!job) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      const files = store.getJobFiles(id);
      res.json({
        jobId: job.id,
        name: job.name,
        status: job.status,
        stage: job.stage,
        cancelRequested: Boolean(job.cancel_requested),
        createdAt: job.created_at,
        startedAt: job.started_at,
        completedAt: job.completed_at,
        updatedAt: job.updated_at,
        error: job.error_message,
        filesCount: files.filter((f) => f.role === 'submission').length,
        baselineCount: files.filter((f) => f.role === 'baseline').length,
        config: JSON.parse(job.config_json),
        summary: job.summary_json ? JSON.parse(job.summary_json) : null,
      });
    } catch (err) {
      next(err);
    }
  });

  router.post('/:id/cancel', async (req, res, next) => {
    try {
      const id = assertValidUuid(req.params.id, 'id');
      const result = await engine.cancelJob(id);
      if (!result.found) {
        throw new HttpError(404, `Analysis job '${id}' not found`, 'NOT_FOUND');
      }
      if (!result.ok) {
        throw new HttpError(
          409,
          `Cannot cancel job in terminal status '${result.job.status}'`,
          'INVALID_STATE_TRANSITION',
          { status: result.job.status }
        );
      }
      res.json({
        jobId: result.job.id,
        status: result.job.status,
        stage: result.job.stage,
        cancelRequested: true,
      });
    } catch (err) {
      next(err);
    }
  });

  return router;
}

module.exports = { createAnalysisRouter };
