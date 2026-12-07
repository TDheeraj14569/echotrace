import {
  AlertTriangle,
  Download,
  ExternalLink,
  StopCircle,
  Trash2,
} from 'lucide-react';
import { useEffect, useMemo, useState } from 'react';
import {
  cancelAnalysis,
  compareResultPair,
  deleteResult,
  downloadExportReport,
  getAnalysisStatus,
  getResultDetail,
} from '../api/client';
import { RelationshipGraph } from '../components/RelationshipGraph';
import { SimilarityMatrix } from '../components/SimilarityMatrix';
import { SourceCompare } from '../components/SourceCompare';
import type {
  AnalysisResultPayload,
  ExportFormat,
  FunctionMatch,
  JobStatusResponse,
  MatchPair,
} from '../types/api';
import {
  formatBytes,
  formatDateTime,
  formatPct,
  similarityBadgeClass,
  similaritySeverityClass,
} from '../utils/format';

interface ResultsPageProps {
  jobId: string;
  theme?: 'dark' | 'light';
  onOpenHistory: () => void;
  onDeleted: () => void;
}

type ResultTab = 'pairs' | 'matrix' | 'graph' | 'functions' | 'files';

export function ResultsPage({ jobId, theme = 'dark', onOpenHistory, onDeleted }: ResultsPageProps) {
  const [statusData, setStatusData] = useState<JobStatusResponse | null>(null);
  const [result, setResult] = useState<AnalysisResultPayload | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [activeTab, setActiveTab] = useState<ResultTab>('pairs');
  const [selectedMatch, setSelectedMatch] = useState<MatchPair | null>(null);
  const [extraFunctionMatches, setExtraFunctionMatches] = useState<FunctionMatch[]>([]);
  const [pairLoadError, setPairLoadError] = useState<string | null>(null);
  const [comparingPair, setComparingPair] = useState(false);

  const [pairSearch, setPairSearch] = useState('');
  const [langFilter, setLangFilter] = useState('all');
  const [cloneFilter, setCloneFilter] = useState('all');
  const [minScore, setMinScore] = useState(0);
  const [exporting, setExporting] = useState<ExportFormat | null>(null);

  useEffect(() => {
    let active = true;
    let pollTimer: number | null = null;
    const controller = new AbortController();

    setSelectedMatch(null);
    setExtraFunctionMatches([]);
    setPairLoadError(null);
    setResult(null);
    setStatusData(null);
    setError(null);

    const loadCompleted = async () => {
      try {
        const detail = await getResultDetail(jobId, controller.signal);
        if (!active) return;
        setResult(detail);
      } catch (err) {
        if (!active || (err as Error).name === 'AbortError') return;
        setError(err instanceof Error ? err.message : 'Failed to load analysis results');
      }
    };

    const pollStatus = async (consecutiveErrors = 0) => {
      try {
        const st = await getAnalysisStatus(jobId, controller.signal);
        if (!active) return;
        setStatusData(st);
        setError(null);
        if (st.status === 'completed') {
          await loadCompleted();
          return;
        }
        if (st.status === 'pending' || st.status === 'running') {
          pollTimer = window.setTimeout(() => pollStatus(0), 1000);
        }
      } catch (err) {
        if (!active || (err as Error).name === 'AbortError') return;
        if (consecutiveErrors < 2) {
          pollTimer = window.setTimeout(() => pollStatus(consecutiveErrors + 1), 1500);
          return;
        }
        setError(err instanceof Error ? err.message : 'Failed to check analysis status');
      }
    };

    pollStatus(0);

    return () => {
      active = false;
      if (pollTimer !== null) window.clearTimeout(pollTimer);
      controller.abort();
    };
  }, [jobId]);

  const handleCancel = async () => {
    try {
      await cancelAnalysis(jobId);
      const st = await getAnalysisStatus(jobId);
      setStatusData(st);
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Cancellation failed');
    }
  };

  const handleDelete = async () => {
    try {
      await deleteResult(jobId);
      onDeleted();
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Failed to delete analysis job');
    }
  };

  const handleExport = async (fmt: ExportFormat) => {
    setExporting(fmt);
    try {
      await downloadExportReport(jobId, fmt);
    } catch (err) {
      setError(err instanceof Error ? err.message : `Failed to export ${fmt}`);
    } finally {
      setExporting(null);
    }
  };

  const handleSelectEdgePair = async (lhsFileId: string, rhsFileId: string) => {
    if (!result) return;
    const existing = result.matches.find(
      (m) =>
        (m.lhsFileId === lhsFileId && m.rhsFileId === rhsFileId) ||
        (m.lhsFileId === rhsFileId && m.rhsFileId === lhsFileId)
    );
    if (existing) {
      setPairLoadError(null);
      setExtraFunctionMatches([]);
      setSelectedMatch(existing);
      return;
    }

    setPairLoadError(null);
    setComparingPair(true);
    try {
      const res = await compareResultPair(jobId, lhsFileId, rhsFileId);
      if (!res.match) {
        setPairLoadError('Pair comparison returned no overlapping segments.');
        return;
      }
      setExtraFunctionMatches(res.functionMatches || []);
      setSelectedMatch(res.match);
    } catch (err) {
      setPairLoadError(err instanceof Error ? err.message : 'Failed to load pair comparison');
    } finally {
      setComparingPair(false);
    }
  };

  const languages = useMemo(() => {
    if (!result) return [];
    const set = new Set(
      result.files.filter((f) => f.role === 'submission').map((f) => f.language)
    );
    return Array.from(set).sort();
  }, [result]);

  const filteredMatches = useMemo(() => {
    if (!result) return [];
    const q = pairSearch.trim().toLowerCase();
    return result.matches.filter((m) => {
      if (m.similarity < minScore) return false;
      if (langFilter !== 'all' && m.language !== langFilter) return false;
      if (cloneFilter !== 'all' && m.clone_type !== cloneFilter) return false;
      if (
        q &&
        !m.file_a.toLowerCase().includes(q) &&
        !m.file_b.toLowerCase().includes(q)
      ) {
        return false;
      }
      return true;
    });
  }, [result, pairSearch, langFilter, cloneFilter, minScore]);

  if (error) {
    return (
      <div className="panel">
        <div className="alert alert-error">{error}</div>
        <div style={{ marginTop: '12px', display: 'flex', gap: '8px', flexWrap: 'wrap' }}>
          <button type="button" className="btn btn-primary" onClick={onOpenHistory}>
            Return to History
          </button>
          <button type="button" className="btn" onClick={onDeleted}>
            Start New Analysis
          </button>
        </div>
      </div>
    );
  }

  if (!statusData) {
    return <div className="panel">Loading analysis status for {jobId}...</div>;
  }

  if (statusData.status === 'pending' || statusData.status === 'running') {
    return (
      <div className="panel">
        <div className="section-header" style={{ marginBottom: '12px' }}>
          <div>
            <h1 className="section-title">{statusData.name}</h1>
            <p className="section-subtitle">
              Job <span className="mono">{statusData.jobId}</span> · Status:{' '}
              <strong>{statusData.status.toUpperCase()}</strong> ({statusData.stage})
            </p>
          </div>
          <button type="button" className="btn btn-danger" onClick={handleCancel}>
            <StopCircle size={15} />
            <span>Cancel Analysis</span>
          </button>
        </div>

        <div className="alert">
          Running deterministic Tree-sitter parsing, Winnowing fingerprinting, baseline subtraction, matched-region reconstruction, and clone graph clustering across {statusData.filesCount} submission file(s)...
        </div>
      </div>
    );
  }

  if (statusData.status === 'failed' || statusData.status === 'cancelled') {
    return (
      <div className="panel">
        <h1 className="section-title">{statusData.name}</h1>
        <div className="alert alert-error" style={{ marginTop: '12px' }}>
          <strong>Job {statusData.status}:</strong>{' '}
          {statusData.error || 'No diagnostic details recorded.'}
        </div>
        <div style={{ display: 'flex', gap: '8px', marginTop: '14px' }}>
          <button type="button" className="btn" onClick={onOpenHistory}>
            Back to History
          </button>
          <button type="button" className="btn btn-danger" onClick={handleDelete}>
            <Trash2 size={14} />
            <span>Delete Job</span>
          </button>
        </div>
      </div>
    );
  }

  if (!result) {
    return <div className="panel">Loading completed analysis payload...</div>;
  }

  if (selectedMatch) {
    return (
      <SourceCompare
        jobId={jobId}
        match={selectedMatch}
        files={result.files}
        functionMatches={
          extraFunctionMatches.length > 0 ? extraFunctionMatches : result.functionMatches
        }
        onBack={() => {
          setSelectedMatch(null);
          setExtraFunctionMatches([]);
        }}
      />
    );
  }

  const s = result.summary;

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
      <div className="panel">
        <div className="section-header" style={{ marginBottom: '14px' }}>
          <div>
            <h1 className="section-title">{result.job.name}</h1>
            <p className="section-subtitle">
              {formatDateTime(result.job.completedAt)} · Engine v{result.metadata.version} (
              {result.metadata.algorithmVersion}) · mode={result.job.config.mode} · similarity=
              {result.job.config.similarityMode}
            </p>
          </div>

          <div style={{ display: 'flex', gap: '8px', flexWrap: 'wrap' }}>
            {(['html', 'json', 'csv', 'text'] as ExportFormat[]).map((fmt) => (
              <button
                key={fmt}
                type="button"
                className="btn btn-sm"
                disabled={exporting !== null}
                onClick={() => handleExport(fmt)}
              >
                <Download size={13} />
                <span>{exporting === fmt ? 'Exporting...' : `Export ${fmt.toUpperCase()}`}</span>
              </button>
            ))}
            <button type="button" className="btn btn-sm btn-danger" onClick={handleDelete}>
              <Trash2 size={13} />
              <span>Delete</span>
            </button>
          </div>
        </div>

        <div className="grid-cards">
          <div className="stat-card">
            <div className="stat-label">Submission Files</div>
            <div className="stat-value num">{s.files}</div>
            <div className="stat-note">
              {s.same_language_pairs} same-lang pairs ({s.evaluated_pairs} eval / {s.pruned_pairs} pruned)
            </div>
          </div>

          <div className="stat-card">
            <div className="stat-label">Highest Similarity</div>
            <div className={`stat-value ${similaritySeverityClass(s.highest_similarity)}`}>
              {formatPct(s.highest_similarity)}
            </div>
            <div className="stat-note">Average: {formatPct(s.average_similarity)}</div>
          </div>

          <div className="stat-card">
            <div className="stat-label">Reported Pairs</div>
            <div className="stat-value num">{result.matches.length}</div>
            <div className="stat-note">Above threshold: {s.matches_above_threshold}</div>
          </div>

          <div className="stat-card">
            <div className="stat-label">Graph Structure</div>
            <div className="stat-value num">
              {result.graph.summary.cluster_count} clusters
            </div>
            <div className="stat-note">
              {result.graph.summary.component_count} components · {result.graph.summary.isolated_files}{' '}
              isolated
            </div>
          </div>

          <div className="stat-card">
            <div className="stat-label">Baseline Suppression</div>
            <div className="stat-value num">
              {s.baseline_suppressed_token + s.baseline_suppressed_ast}
            </div>
            <div className="stat-note">
              {result.baseline.used
                ? `${result.baseline.file_count} starter file(s)`
                : 'No baseline provided'}
            </div>
          </div>

          <div className="stat-card">
            <div className="stat-label">Pipeline Runtime</div>
            <div className="stat-value num">{s.timings.total_ms.toFixed(1)} ms</div>
            <div className="stat-note">
              Parse {s.timings.parsing_ms.toFixed(1)}ms · Match {s.timings.comparison_ms.toFixed(1)}ms
            </div>
          </div>
        </div>

        <div
          style={{
            marginTop: '14px',
            padding: '10px 12px',
            borderRadius: '6px',
            border: '1px solid var(--border)',
            background: 'var(--bg-subtle)',
            fontSize: '0.8rem',
            color: 'var(--text-secondary)',
          }}
        >
          EchoTrace measures deterministic lexical, AST, and structural overlap. Similarity percentages identify candidate shared code for human review and do not establish copying direction or authorship.
        </div>

        {(result.warnings.length > 0 ||
          s.insufficient_evidence_files > 0 ||
          s.incomplete_parse_files > 0) && (
          <div className="alert alert-warn" style={{ marginTop: '12px' }}>
            <div style={{ fontWeight: 600, marginBottom: '4px' }}>
              <AlertTriangle size={14} style={{ verticalAlign: 'text-bottom', marginRight: '6px' }} />
              Diagnostics &amp; Evidence Warnings
            </div>
            <div>
              Insufficient-evidence files: {s.insufficient_evidence_files} · Incomplete AST parses:{' '}
              {s.incomplete_parse_files}
            </div>
            {result.warnings.slice(0, 5).map((w, idx) => (
              <div key={idx} className="mono" style={{ fontSize: '0.78rem', marginTop: '2px' }}>
                • {w}
              </div>
            ))}
          </div>
        )}
      </div>

      <div className="tabs" role="tablist" aria-label="Result views">
        <button
          type="button"
          role="tab"
          aria-selected={activeTab === 'pairs'}
          className={`tab-btn ${activeTab === 'pairs' ? 'active' : ''}`}
          onClick={() => setActiveTab('pairs')}
        >
          Ranked Pairs ({result.matches.length})
        </button>
        <button
          type="button"
          role="tab"
          aria-selected={activeTab === 'matrix'}
          className={`tab-btn ${activeTab === 'matrix' ? 'active' : ''}`}
          onClick={() => setActiveTab('matrix')}
        >
          Similarity Matrix ({s.files})
        </button>
        <button
          type="button"
          role="tab"
          aria-selected={activeTab === 'graph'}
          className={`tab-btn ${activeTab === 'graph' ? 'active' : ''}`}
          onClick={() => setActiveTab('graph')}
        >
          Relationship Graph ({result.graph.summary.edge_count} edges)
        </button>
        <button
          type="button"
          role="tab"
          aria-selected={activeTab === 'functions'}
          className={`tab-btn ${activeTab === 'functions' ? 'active' : ''}`}
          onClick={() => setActiveTab('functions')}
        >
          Function Matches ({result.functionMatches.length})
        </button>
        <button
          type="button"
          role="tab"
          aria-selected={activeTab === 'files'}
          className={`tab-btn ${activeTab === 'files' ? 'active' : ''}`}
          onClick={() => setActiveTab('files')}
        >
          Files &amp; Diagnostics ({result.files.length})
        </button>
      </div>

      {activeTab === 'pairs' && (
        <div className="panel">
          <div
            style={{
              display: 'flex',
              gap: '10px',
              flexWrap: 'wrap',
              marginBottom: '14px',
              alignItems: 'center',
            }}
          >
            <input
              type="search"
              className="input"
              style={{ maxWidth: '240px' }}
              placeholder="Filter filename..."
              value={pairSearch}
              onChange={(e) => setPairSearch(e.target.value)}
            />
            <select
              className="select"
              style={{ maxWidth: '160px' }}
              aria-label="Filter by language"
              value={langFilter}
              onChange={(e) => setLangFilter(e.target.value)}
            >
              <option value="all">All Languages</option>
              {languages.map((l) => (
                <option key={l} value={l}>
                  {l}
                </option>
              ))}
            </select>
            <select
              className="select"
              style={{ maxWidth: '170px' }}
              aria-label="Filter by clone type"
              value={cloneFilter}
              onChange={(e) => setCloneFilter(e.target.value)}
            >
              <option value="all">All Clone Types</option>
              <option value="Type 1">Type 1 (Exact)</option>
              <option value="Type 2">Type 2 (Renamed)</option>
              <option value="Type 3">Type 3 (Modified)</option>
              <option value="None">None (Below Clone Criteria)</option>
            </select>
            <label style={{ display: 'flex', alignItems: 'center', gap: '6px', fontSize: '0.82rem' }}>
              <span>Min %:</span>
              <input
                type="number"
                className="input"
                style={{ width: '80px' }}
                min={0}
                max={100}
                value={minScore}
                onChange={(e) => setMinScore(Number(e.target.value) || 0)}
              />
            </label>
          </div>

          {filteredMatches.length === 0 ? (
            <div className="alert">No pairs match the current filter criteria.</div>
          ) : (
            <div className="table-wrap">
              <table className="data-table">
                <thead>
                  <tr>
                    <th>#</th>
                    <th>Submission A</th>
                    <th>Submission B</th>
                    <th>Language</th>
                    <th>Primary</th>
                    <th>Token</th>
                    <th>AST</th>
                    <th>Weighted</th>
                    <th>Coverage A / B</th>
                    <th>Class</th>
                    <th>Regions / Fn</th>
                    <th>Inspect</th>
                  </tr>
                </thead>
                <tbody>
                  {filteredMatches.map((m) => (
                    <tr key={`${m.lhs}-${m.rhs}`}>
                      <td className="num">{m.rank}</td>
                      <td className="mono">{m.file_a}</td>
                      <td className="mono">{m.file_b}</td>
                      <td>{m.language}</td>
                      <td className={`num ${similaritySeverityClass(m.similarity)}`}>
                        <strong>{formatPct(m.similarity)}</strong>
                      </td>
                      <td className="num">{formatPct(m.token_similarity, 1)}</td>
                      <td className="num">{formatPct(m.ast_similarity, 1)}</td>
                      <td className="num">{formatPct(m.weighted_similarity, 1)}</td>
                      <td className="num">
                        {formatPct(m.coverage_a, 1)} / {formatPct(m.coverage_b, 1)}
                        {m.max_containment !== undefined && m.max_containment > m.similarity + 15 && (
                          <div style={{ fontSize: '0.7rem', color: 'var(--accent)' }}>
                            Contain {formatPct(m.max_containment, 0)}
                          </div>
                        )}
                      </td>
                      <td>
                        <span
                          className={`badge ${
                            m.clone_type === 'None' ? '' : similarityBadgeClass(m.similarity)
                          }`}
                        >
                          {m.clone_type}
                        </span>
                      </td>
                      <td className="num">
                        {m.region_count} reg / {m.matched_function_count} fn
                      </td>
                      <td>
                        <button
                          type="button"
                          className="btn btn-sm btn-primary"
                          onClick={() => setSelectedMatch(m)}
                        >
                          <ExternalLink size={12} />
                          <span>Compare</span>
                        </button>
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          )}
        </div>
      )}

      {pairLoadError && (
        <div className="alert alert-error" role="alert">
          {pairLoadError}
        </div>
      )}
      {comparingPair && (
        <div className="alert" role="status">
          Computing on-demand side-by-side comparison...
        </div>
      )}

      {activeTab === 'matrix' && (
        <SimilarityMatrix
          files={result.files}
          matches={result.matches}
          graphEdges={result.graph.edges}
          onSelectMatch={setSelectedMatch}
          onSelectEdgePair={handleSelectEdgePair}
          threshold={result.job.config.threshold}
          topN={result.job.config.topN}
          mode={result.job.config.mode}
          prunedPairs={s.pruned_pairs}
        />
      )}

      {activeTab === 'graph' && (
        <RelationshipGraph
          graph={result.graph}
          matches={result.matches}
          onSelectMatch={setSelectedMatch}
          onSelectEdgePair={handleSelectEdgePair}
          theme={theme}
        />
      )}

      {activeTab === 'functions' && (
        <div className="panel">
          {result.functionMatches.length === 0 ? (
            <div className="alert">No matched AST function pairs above threshold.</div>
          ) : (
            <div className="table-wrap">
              <table className="data-table">
                <thead>
                  <tr>
                    <th>File A</th>
                    <th>Function A</th>
                    <th>File B</th>
                    <th>Function B</th>
                    <th>Token %</th>
                    <th>AST %</th>
                    <th>Hybrid %</th>
                    <th>Type</th>
                  </tr>
                </thead>
                <tbody>
                  {result.functionMatches.map((fm, idx) => (
                    <tr key={`${fm.file_a}-${fm.func_a}-${fm.file_b}-${fm.func_b}-${idx}`}>
                      <td className="mono">{fm.file_a}</td>
                      <td className="mono">
                        {fm.func_a} (L{fm.lhs_start_line}-{fm.lhs_end_line})
                      </td>
                      <td className="mono">{fm.file_b}</td>
                      <td className="mono">
                        {fm.func_b} (L{fm.rhs_start_line}-{fm.rhs_end_line})
                      </td>
                      <td className="num">{formatPct(fm.token_similarity)}</td>
                      <td className="num">{formatPct(fm.ast_similarity)}</td>
                      <td className={`num ${similaritySeverityClass(fm.hybrid_similarity)}`}>
                        {formatPct(fm.hybrid_similarity)}
                      </td>
                      <td>
                        <span className="badge">{fm.clone_type}</span>
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          )}
        </div>
      )}

      {activeTab === 'files' && (
        <div className="panel">
          <div className="table-wrap">
            <table className="data-table">
              <thead>
                <tr>
                  <th>Role</th>
                  <th>File Path</th>
                  <th>Language</th>
                  <th>Size</th>
                  <th>Parse</th>
                  <th>Evidence</th>
                  <th>Tokens / AST</th>
                  <th>Fingerprints</th>
                  <th>Baseline Suppr.</th>
                  <th>Functions</th>
                </tr>
              </thead>
              <tbody>
                {result.files.map((f) => (
                  <tr key={f.fileId}>
                    <td>
                      <span className={`badge ${f.role === 'baseline' ? 'badge-accent' : ''}`}>
                        {f.role}
                      </span>
                    </td>
                    <td className="mono">{f.displayPath}</td>
                    <td>{f.language}</td>
                    <td className="num">{formatBytes(f.sizeBytes)}</td>
                    <td>
                      <span
                        className={`badge ${
                          f.parseStatus === 'incomplete' ? 'badge-mid' : ''
                        }`}
                      >
                        {f.parseStatus || '—'}
                      </span>
                    </td>
                    <td>{f.evidenceStatus || '—'}</td>
                    <td className="num">
                      {f.tokens ?? '—'} / {f.astSymbols ?? '—'}
                    </td>
                    <td className="num">{f.fingerprints ?? '—'}</td>
                    <td className="num">
                      {f.baselineSuppressedToken + f.baselineSuppressedAst}
                    </td>
                    <td className="num">{f.functionsExtracted ?? '—'}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </div>
      )}
    </div>
  );
}
