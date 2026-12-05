import { Play } from 'lucide-react';
import { useEffect, useState } from 'react';
import { listBenchmarks, runBenchmark } from '../api/client';
import type {
  BenchmarkConfigInput,
  BenchmarkRunRecord,
  SimilarityMode,
} from '../types/api';
import { formatBytes, formatDateTime, formatPct, metricAccuracyClass } from '../utils/format';

export function BenchmarkPage() {
  const [config, setConfig] = useState<BenchmarkConfigInput>({
    files: 40,
    lines: 60,
    seed: 42,
    threshold: 35,
    similarityMode: 'hybrid',
    threads: 0,
  });

  const [history, setHistory] = useState<BenchmarkRunRecord[]>([]);
  const [active, setActive] = useState<BenchmarkRunRecord | null>(null);
  const [running, setRunning] = useState(false);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    const controller = new AbortController();
    listBenchmarks(controller.signal)
      .then((res) => {
        setHistory(res.items);
        if (res.items.length > 0) setActive(res.items[0]);
      })
      .catch((err) => {
        if ((err as Error).name !== 'AbortError') {
          setError(err instanceof Error ? err.message : 'Failed to fetch benchmark history');
        }
      });
    return () => controller.abort();
  }, []);

  const handleRun = async () => {
    setError(null);
    setRunning(true);
    try {
      const saved = await runBenchmark(config);
      setActive(saved);
      setHistory((prev) => [saved, ...prev.filter((p) => p.id !== saved.id)].slice(0, 20));
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Benchmark failed');
    } finally {
      setRunning(false);
    }
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
      <div className="panel">
        <div className="section-header" style={{ marginBottom: '12px' }}>
          <div>
            <h1 className="section-title">Reproducible Benchmark Laboratory</h1>
            <p className="section-subtitle">
              Executes the compiled C++20 engine directly on a seeded synthetic labeled corpus (Type 1, Type 2, Type 3, Cross-Language Negative, and Unrelated Pairs) and compares Indexed vs Exhaustive scaling.
            </p>
          </div>
          <button
            type="button"
            className="btn btn-primary"
            disabled={running}
            onClick={handleRun}
          >
            <Play size={14} />
            <span>{running ? 'Running Benchmark...' : 'Run Benchmark Suite'}</span>
          </button>
        </div>

        <div className="form-grid">
          <div className="field">
            <label htmlFor="bench-files" className="field-label">
              Corpus Files (10–200)
            </label>
            <input
              id="bench-files"
              type="number"
              className="input"
              min={10}
              max={200}
              value={config.files}
              onChange={(e) => setConfig((c) => ({ ...c, files: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="bench-lines" className="field-label">
              Approx Lines / File (20–200)
            </label>
            <input
              id="bench-lines"
              type="number"
              className="input"
              min={20}
              max={200}
              value={config.lines}
              onChange={(e) => setConfig((c) => ({ ...c, lines: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="bench-seed" className="field-label">
              PRNG Seed
            </label>
            <input
              id="bench-seed"
              type="number"
              className="input"
              min={0}
              value={config.seed}
              onChange={(e) => setConfig((c) => ({ ...c, seed: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="bench-threshold" className="field-label">
              Detection Threshold %
            </label>
            <input
              id="bench-threshold"
              type="number"
              className="input"
              min={0}
              max={100}
              value={config.threshold}
              onChange={(e) => setConfig((c) => ({ ...c, threshold: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="bench-sim" className="field-label">
              Scoring Technique
            </label>
            <select
              id="bench-sim"
              className="select"
              value={config.similarityMode}
              onChange={(e) =>
                setConfig((c) => ({ ...c, similarityMode: e.target.value as SimilarityMode }))
              }
            >
              <option value="hybrid">Hybrid</option>
              <option value="token">Token</option>
              <option value="ast">AST</option>
            </select>
          </div>
        </div>
      </div>

      {error && <div className="alert alert-error">{error}</div>}

      {active && (
        <>
          <div className="panel">
            <div style={{ marginBottom: '12px', fontSize: '0.84rem', color: 'var(--text-secondary)' }}>
              Run <span className="mono">{active.id}</span> · {formatDateTime(active.createdAt)} ·{' '}
              {active.report.environment}
            </div>
            <div className="grid-cards">
              <div className="stat-card">
                <div className="stat-label">Precision</div>
                <div className={`stat-value ${metricAccuracyClass(active.report.quality.precision * 100)}`}>
                  {formatPct(active.report.quality.precision * 100)}
                </div>
                <div className="stat-note">
                  TP {active.report.quality.tp} / FP {active.report.quality.fp}
                </div>
              </div>
              <div className="stat-card">
                <div className="stat-label">Recall</div>
                <div className={`stat-value ${metricAccuracyClass(active.report.quality.recall * 100)}`}>
                  {formatPct(active.report.quality.recall * 100)}
                </div>
                <div className="stat-note">
                  FN {active.report.quality.fn} / TN {active.report.quality.tn}
                </div>
              </div>
              <div className="stat-card">
                <div className="stat-label">F1 Score</div>
                <div className={`stat-value ${metricAccuracyClass(active.report.quality.f1 * 100)}`}>
                  {formatPct(active.report.quality.f1 * 100)}
                </div>
                <div className="stat-note">
                  Seed {active.config.seed} · {active.config.similarityMode}
                </div>
              </div>
              <div className="stat-card">
                <div className="stat-label">Corpus Size</div>
                <div className="stat-value num">{active.report.corpus.files} files</div>
                <div className="stat-note">
                  {formatBytes(active.report.corpus.total_bytes)} ·{' '}
                  {active.report.corpus.total_tokens} tokens
                </div>
              </div>
            </div>
          </div>

          <div className="two-col">
            <div className="panel">
              <h2 style={{ margin: '0 0 10px', fontSize: '0.96rem' }}>Quality by Clone Category</h2>
              <div className="table-wrap">
                <table className="data-table">
                  <thead>
                    <tr>
                      <th>Category</th>
                      <th>Pairs</th>
                      <th>Detected</th>
                      <th>Rate</th>
                      <th>Avg Sim</th>
                    </tr>
                  </thead>
                  <tbody>
                    {active.report.by_category.map((c) => (
                      <tr key={c.category}>
                        <td>{c.category}</td>
                        <td className="num">{c.total_pairs}</td>
                        <td className="num">{c.detected}</td>
                        <td className="num">{formatPct(c.detection_rate * 100, 1)}</td>
                        <td className="num">{formatPct(c.avg_similarity)}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            </div>

            <div className="panel">
              <h2 style={{ margin: '0 0 10px', fontSize: '0.96rem' }}>Quality by Language</h2>
              <div className="table-wrap">
                <table className="data-table">
                  <thead>
                    <tr>
                      <th>Language</th>
                      <th>Files</th>
                      <th>Precision</th>
                      <th>Recall</th>
                      <th>F1</th>
                    </tr>
                  </thead>
                  <tbody>
                    {active.report.by_language.map((l) => (
                      <tr key={l.language}>
                        <td>{l.language}</td>
                        <td className="num">{l.file_count}</td>
                        <td className={`num ${metricAccuracyClass(l.precision * 100)}`}>
                          {formatPct(l.precision * 100, 1)}
                        </td>
                        <td className={`num ${metricAccuracyClass(l.recall * 100)}`}>
                          {formatPct(l.recall * 100, 1)}
                        </td>
                        <td className={`num ${metricAccuracyClass(l.f1 * 100)}`}>
                          {formatPct(l.f1 * 100, 1)}
                        </td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            </div>
          </div>

          <div className="panel">
            <h2 style={{ margin: '0 0 10px', fontSize: '0.96rem' }}>
              Stage Timings &amp; Indexed vs Exhaustive Scaling
            </h2>
            <div className="table-wrap">
              <table className="data-table">
                <thead>
                  <tr>
                    <th>Configuration</th>
                    <th>Mode</th>
                    <th>Eval / Pruned Pairs</th>
                    <th>Index (ms)</th>
                    <th>Compare (ms)</th>
                    <th>Fragments (ms)</th>
                    <th>Graph (ms)</th>
                    <th>Total (ms)</th>
                  </tr>
                </thead>
                <tbody>
                  {active.report.performance.map((p) => (
                    <tr key={p.label}>
                      <td>{p.label}</td>
                      <td>{p.mode}</td>
                      <td className="num">
                        {p.evaluated_pairs} / {p.pruned_pairs}
                      </td>
                      <td className="num">{p.timings.indexing_ms.toFixed(2)}</td>
                      <td className="num">{p.timings.comparison_ms.toFixed(2)}</td>
                      <td className="num">{p.timings.fragments_ms.toFixed(2)}</td>
                      <td className="num">{p.timings.graph_ms.toFixed(2)}</td>
                      <td className="num">
                        <strong>{p.timings.total_ms.toFixed(2)}</strong>
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </div>
        </>
      )}

      {history.length > 1 && (
        <div className="panel">
          <h2 style={{ margin: '0 0 10px', fontSize: '0.96rem' }}>Saved Benchmark Runs</h2>
          <div style={{ display: 'flex', gap: '8px', flexWrap: 'wrap' }}>
            {history.map((run) => (
              <button
                key={run.id}
                type="button"
                className={`btn btn-sm ${active?.id === run.id ? 'btn-primary' : ''}`}
                onClick={() => setActive(run)}
              >
                {run.config.files} files · {run.config.similarityMode} · F1{' '}
                {(run.report.quality.f1 * 100).toFixed(1)}%
              </button>
            ))}
          </div>
        </div>
      )}
    </div>
  );
}
