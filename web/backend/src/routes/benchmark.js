const express = require('express');
const { validateBenchmarkConfig, validatePositiveQueryLimit } = require('../validation');

function createBenchmarkRouter(store, engine) {
  const router = express.Router();

  router.get('/', (req, res, next) => {
    try {
      const limit = validatePositiveQueryLimit(req.query.limit, 'limit', 10, 50);
      res.json({
        items: store.listBenchmarks(limit),
      });
    } catch (err) {
      next(err);
    }
  });

  router.post('/', async (req, res, next) => {
    try {
      const cfg = validateBenchmarkConfig(req.body || {});
      const saved = await engine.runBenchmark(cfg);
      res.status(201).json(saved);
    } catch (err) {
      next(err);
    }
  });

  return router;
}

module.exports = { createBenchmarkRouter };
