import { ArrowLeft, ChevronLeft, ChevronRight, FileWarning } from 'lucide-react';
import { useEffect, useMemo, useRef, useState } from 'react';
import { getFileContent } from '../api/client';
import type {
  FileContentResponse,
  FunctionMatch,
  JobFileSummary,
  MatchPair,
} from '../types/api';
import {
  formatPct,
  similarityBadgeClass,
  similaritySeverityClass,
} from '../utils/format';
import { buildHighlightedLines } from '../utils/utf8';

interface SourceCompareProps {
  jobId: string;
  match: MatchPair;
  files: JobFileSummary[];
  functionMatches: FunctionMatch[];
  onBack: () => void;
}

export function SourceCompare({
  jobId,
  match,
  files,
  functionMatches,
  onBack,
}: SourceCompareProps) {
  const [lhsContent, setLhsContent] = useState<FileContentResponse | null>(null);
  const [rhsContent, setRhsContent] = useState<FileContentResponse | null>(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [activeRegion, setActiveRegion] = useState(0);

  const lhsPaneRef = useRef<HTMLDivElement | null>(null);
  const rhsPaneRef = useRef<HTMLDivElement | null>(null);

  const lhsMeta = useMemo(
    () =>
      files.find((f) => f.fileId === match.lhsFileId || f.displayPath === match.file_a) || null,
    [files, match]
  );
  const rhsMeta = useMemo(
    () =>
      files.find((f) => f.fileId === match.rhsFileId || f.displayPath === match.file_b) || null,
    [files, match]
  );

  const lhsId = match.lhsFileId || lhsMeta?.fileId || '';
  const rhsId = match.rhsFileId || rhsMeta?.fileId || '';

  useEffect(() => {
    setActiveRegion(0);
    if (!lhsId || !rhsId) {
      setError('Missing collision-safe file identifiers for side-by-side fetch.');
      setLoading(false);
      return;
    }

    const controller = new AbortController();
    setLoading(true);
    setError(null);

    Promise.all([
      getFileContent(jobId, lhsId, controller.signal),
      getFileContent(jobId, rhsId, controller.signal),
    ])
      .then(([left, right]) => {
        setLhsContent(left);
        setRhsContent(right);
        setLoading(false);
      })
      .catch((err) => {
        if ((err as Error).name === 'AbortError') return;
        setError(err instanceof Error ? err.message : 'Failed to load source files');
        setLoading(false);
      });

    return () => controller.abort();
  }, [jobId, lhsId, rhsId]);

  const regions = match.fragments || [];

  useEffect(() => {
    const scrollActive = (container: HTMLDivElement | null) => {
      if (!container) return;
      const target = container.querySelector('[data-active-region="true"]');
      if (target && typeof target.scrollIntoView === 'function') {
        target.scrollIntoView({ block: 'center', behavior: 'smooth' });
      }
    };
    scrollActive(lhsPaneRef.current);
    scrollActive(rhsPaneRef.current);
  }, [activeRegion, lhsContent, rhsContent]);

  const lhsLines = useMemo(() => {
    if (!lhsContent) return [];
    const spans = regions.map((r, idx) => ({
      offset: r.a_offset,
      length: r.a_length,
      regionIndex: idx,
    }));
    return buildHighlightedLines(lhsContent.content, spans, regions.length > 0 ? activeRegion : null);
  }, [lhsContent, regions, activeRegion]);

  const rhsLines = useMemo(() => {
    if (!rhsContent) return [];
    const spans = regions.map((r, idx) => ({
      offset: r.b_offset,
      length: r.b_length,
      regionIndex: idx,
    }));
    return buildHighlightedLines(rhsContent.content, spans, regions.length > 0 ? activeRegion : null);
  }, [rhsContent, regions, activeRegion]);

  const pairFunctions = useMemo(() => {
    return functionMatches.filter(
      (fm) =>
        (fm.file_a === match.file_a && fm.file_b === match.file_b) ||
        (fm.file_a === match.file_b && fm.file_b === match.file_a)
    );
  }, [functionMatches, match]);

  const currentRegion = regions[activeRegion] || null;

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
      <div className="panel">
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'flex-start',
            gap: '12px',
            flexWrap: 'wrap',
          }}
        >
          <div>
            <button type="button" className="btn btn-sm" onClick={onBack}>
              <ArrowLeft size={14} />
              <span>Back to Results</span>
            </button>
            <h2 style={{ margin: '10px 0 4px', fontSize: '1.15rem' }}>
              <span className="mono">{match.file_a}</span>
              <span style={{ color: 'var(--text-muted)', margin: '0 8px' }}>↔</span>
              <span className="mono">{match.file_b}</span>
            </h2>
            <p className="section-subtitle">{match.explanation}</p>
          </div>

          <div style={{ display: 'flex', gap: '8px', alignItems: 'center', flexWrap: 'wrap' }}>
            <span className={`badge ${similarityBadgeClass(match.similarity)}`}>
              {match.clone_type}
            </span>
            <span className="badge">{match.language}</span>
            <span className="badge">{match.evidence_status}</span>
          </div>
        </div>

        <div className="grid-cards" style={{ marginTop: '14px' }}>
          <div className="stat-card">
            <div className="stat-label">Primary Similarity</div>
            <div className={`stat-value ${similaritySeverityClass(match.similarity)}`}>
              {formatPct(match.similarity)}
            </div>
          </div>
          <div className="stat-card">
            <div className="stat-label">Token / AST</div>
            <div className="stat-value num" style={{ fontSize: '1.1rem' }}>
              {formatPct(match.token_similarity, 1)} / {formatPct(match.ast_similarity, 1)}
            </div>
            <div className="stat-note">IDF weighted: {formatPct(match.weighted_similarity, 1)}</div>
          </div>
          <div className="stat-card">
            <div className="stat-label">Directional Coverage</div>
            <div className="stat-value num" style={{ fontSize: '1.1rem' }}>
              {formatPct(match.coverage_a, 1)} / {formatPct(match.coverage_b, 1)}
            </div>
            <div className="stat-note">
              Matched tokens: {match.matched_tokens_a} / {match.matched_tokens_b}
            </div>
          </div>
          <div className="stat-card">
            <div className="stat-label">Shared Fingerprints</div>
            <div className="stat-value num" style={{ fontSize: '1.1rem' }}>
              {match.shared_fingerprints}
            </div>
            <div className="stat-note">
              {match.region_count} region(s) · max {match.longest_region_tokens}{' '}
              {regions.length > 0 && regions.every((r) => r.evidence_channel === 'ast')
                ? 'AST sym'
                : regions.some((r) => r.evidence_channel === 'ast')
                  ? 'units'
                  : 'tok'}
            </div>
          </div>
        </div>
      </div>

      {regions.length > 0 && (
        <div className="panel" style={{ padding: '12px 16px' }}>
          <div
            style={{
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'center',
              gap: '12px',
              flexWrap: 'wrap',
            }}
          >
            <div style={{ display: 'flex', gap: '8px', alignItems: 'center', flexWrap: 'wrap' }}>
              <strong style={{ fontSize: '0.88rem' }}>
                Matched Regions ({activeRegion + 1} of {regions.length})
              </strong>
              {currentRegion && (
                <span className="badge badge-accent">
                  A L{currentRegion.a_start_line}-{currentRegion.a_end_line} ↔ B L
                  {currentRegion.b_start_line}-{currentRegion.b_end_line} ·{' '}
                  {currentRegion.matched_tokens}{' '}
                  {currentRegion.evidence_channel === 'ast' ? 'AST symbols' : 'tokens'} ·{' '}
                  {currentRegion.exact_lexical_match ? 'Exact lexical' : 'Structural/Renamed'}
                </span>
              )}
            </div>

            <div style={{ display: 'flex', gap: '6px' }}>
              <button
                type="button"
                className="btn btn-sm"
                disabled={activeRegion <= 0}
                onClick={() => setActiveRegion((r) => Math.max(0, r - 1))}
              >
                <ChevronLeft size={14} />
                <span>Prev Region</span>
              </button>
              <button
                type="button"
                className="btn btn-sm"
                disabled={activeRegion + 1 >= regions.length}
                onClick={() => setActiveRegion((r) => Math.min(regions.length - 1, r + 1))}
              >
                <span>Next Region</span>
                <ChevronRight size={14} />
              </button>
            </div>
          </div>

          <div style={{ display: 'flex', gap: '6px', flexWrap: 'wrap', marginTop: '10px' }}>
            {regions.map((r, idx) => (
              <button
                key={`${r.a_offset}-${r.b_offset}-${idx}`}
                type="button"
                className={`btn btn-sm ${idx === activeRegion ? 'btn-primary' : ''}`}
                onClick={() => setActiveRegion(idx)}
              >
                #{idx + 1}: L{r.a_start_line}-{r.a_end_line} ↔ L{r.b_start_line}-{r.b_end_line}
              </button>
            ))}
          </div>
        </div>
      )}

      {error && regions.length === 0 && <div className="alert alert-error">{error}</div>}
      {error && regions.length > 0 && (
        <div className="alert alert-warn" role="status">
          <strong>Full source files unavailable on server:</strong> {error}. Showing{' '}
          {regions.length} preserved matched snippet(s) captured in this report below (re-upload files or select an active job in History for full source context).
        </div>
      )}
      {loading && <div className="panel">Loading source files for comparison...</div>}

      {!loading && error && regions.length > 0 && (
        <div className="compare-grid">
          <div className="code-pane">
            <div className="code-pane-head">
              <strong className="mono">{match.file_a}</strong>
              <span className="badge">{match.language} · matched snippets</span>
            </div>
            <div className="code-scroll" ref={lhsPaneRef} data-testid="compare-pane-left">
              {regions.map((reg, idx) =>
                (reg.a_text || '(empty snippet)').split(/\r?\n/).map((txt, lineOffset) => {
                  const isActive = idx === activeRegion;
                  return (
                    <div
                      key={`fallback-a-${idx}-${lineOffset}`}
                      className={`code-line has-hl ${isActive ? 'has-active-hl' : ''}`}
                    >
                      <span className="code-ln">{reg.a_start_line + lineOffset}</span>
                      <span className="code-text">
                        <mark
                          className={`code-hl ${isActive ? 'active' : ''}`}
                          data-active-region={isActive && lineOffset === 0 ? 'true' : undefined}
                        >
                          {txt}
                        </mark>
                      </span>
                    </div>
                  );
                })
              )}
            </div>
          </div>

          <div className="code-pane">
            <div className="code-pane-head">
              <strong className="mono">{match.file_b}</strong>
              <span className="badge">{match.language} · matched snippets</span>
            </div>
            <div className="code-scroll" ref={rhsPaneRef} data-testid="compare-pane-right">
              {regions.map((reg, idx) =>
                (reg.b_text || '(empty snippet)').split(/\r?\n/).map((txt, lineOffset) => {
                  const isActive = idx === activeRegion;
                  return (
                    <div
                      key={`fallback-b-${idx}-${lineOffset}`}
                      className={`code-line has-hl ${isActive ? 'has-active-hl' : ''}`}
                    >
                      <span className="code-ln">{reg.b_start_line + lineOffset}</span>
                      <span className="code-text">
                        <mark
                          className={`code-hl ${isActive ? 'active' : ''}`}
                          data-active-region={isActive && lineOffset === 0 ? 'true' : undefined}
                        >
                          {txt}
                        </mark>
                      </span>
                    </div>
                  );
                })
              )}
            </div>
          </div>
        </div>
      )}

      {!loading && lhsContent && rhsContent && (
        <div className="compare-grid">
          <div className="code-pane">
            <div className="code-pane-head">
              <strong className="mono">{lhsContent.displayPath}</strong>
              <span className="badge">
                {lhsContent.language} · {lhsContent.parseStatus || 'parsed'}
              </span>
            </div>
            {lhsContent.diagnostics.length > 0 && (
              <div
                style={{
                  padding: '6px 12px',
                  fontSize: '0.78rem',
                  background: 'var(--sim-mid-bg)',
                  borderBottom: '1px solid var(--border)',
                }}
              >
                <FileWarning size={13} style={{ verticalAlign: 'text-bottom', marginRight: '5px' }} />
                {lhsContent.diagnostics.length} parse diagnostic(s) (first at L
                {lhsContent.diagnostics[0].line}:{lhsContent.diagnostics[0].column})
              </div>
            )}
            <div className="code-scroll" ref={lhsPaneRef} data-testid="compare-pane-left">
              {lhsLines.map((line) => (
                <div
                  key={line.lineNumber}
                  className={`code-line ${line.hasHighlight ? 'has-hl' : ''} ${
                    line.hasActiveHighlight ? 'has-active-hl' : ''
                  }`}
                >
                  <span className="code-ln">{line.lineNumber}</span>
                  <span className="code-text">
                    {line.segments.map((seg, sIdx) =>
                      seg.highlighted ? (
                        <mark
                          key={sIdx}
                          className={`code-hl ${seg.active ? 'active' : ''}`}
                          data-active-region={seg.active ? 'true' : undefined}
                        >
                          {seg.text}
                        </mark>
                      ) : (
                        <span key={sIdx}>{seg.text}</span>
                      )
                    )}
                  </span>
                </div>
              ))}
            </div>
          </div>

          <div className="code-pane">
            <div className="code-pane-head">
              <strong className="mono">{rhsContent.displayPath}</strong>
              <span className="badge">
                {rhsContent.language} · {rhsContent.parseStatus || 'parsed'}
              </span>
            </div>
            {rhsContent.diagnostics.length > 0 && (
              <div
                style={{
                  padding: '6px 12px',
                  fontSize: '0.78rem',
                  background: 'var(--sim-mid-bg)',
                  borderBottom: '1px solid var(--border)',
                }}
              >
                <FileWarning size={13} style={{ verticalAlign: 'text-bottom', marginRight: '5px' }} />
                {rhsContent.diagnostics.length} parse diagnostic(s) (first at L
                {rhsContent.diagnostics[0].line}:{rhsContent.diagnostics[0].column})
              </div>
            )}
            <div className="code-scroll" ref={rhsPaneRef} data-testid="compare-pane-right">
              {rhsLines.map((line) => (
                <div
                  key={line.lineNumber}
                  className={`code-line ${line.hasHighlight ? 'has-hl' : ''} ${
                    line.hasActiveHighlight ? 'has-active-hl' : ''
                  }`}
                >
                  <span className="code-ln">{line.lineNumber}</span>
                  <span className="code-text">
                    {line.segments.map((seg, sIdx) =>
                      seg.highlighted ? (
                        <mark
                          key={sIdx}
                          className={`code-hl ${seg.active ? 'active' : ''}`}
                          data-active-region={seg.active ? 'true' : undefined}
                        >
                          {seg.text}
                        </mark>
                      ) : (
                        <span key={sIdx}>{seg.text}</span>
                      )
                    )}
                  </span>
                </div>
              ))}
            </div>
          </div>
        </div>
      )}

      {pairFunctions.length > 0 && (
        <div className="panel">
          <h3 style={{ margin: '0 0 10px', fontSize: '0.96rem' }}>
            Matched Functions ({pairFunctions.length})
          </h3>
          <div className="table-wrap">
            <table className="data-table">
              <thead>
                <tr>
                  <th>Function A</th>
                  <th>Lines</th>
                  <th>Function B</th>
                  <th>Lines</th>
                  <th>Token %</th>
                  <th>AST %</th>
                  <th>Hybrid %</th>
                  <th>Type</th>
                </tr>
              </thead>
              <tbody>
                {pairFunctions.map((fm, idx) => (
                  <tr key={`${fm.func_a}-${fm.func_b}-${idx}`}>
                    <td className="mono">{fm.func_a}</td>
                    <td className="num">
                      L{fm.lhs_start_line}-{fm.lhs_end_line}
                    </td>
                    <td className="mono">{fm.func_b}</td>
                    <td className="num">
                      L{fm.rhs_start_line}-{fm.rhs_end_line}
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
        </div>
      )}
    </div>
  );
}
