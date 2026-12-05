import { useMemo, useState } from 'react';
import type { GraphEdge, JobFileSummary, MatchPair } from '../types/api';
import { formatPct, similaritySeverityClass } from '../utils/format';

interface SimilarityMatrixProps {
  files: JobFileSummary[];
  matches: MatchPair[];
  graphEdges?: GraphEdge[];
  onSelectMatch: (match: MatchPair) => void;
  onSelectEdgePair?: (lhsFileId: string, rhsFileId: string) => void;
  threshold?: number;
  topN?: number;
  mode?: 'indexed' | 'exhaustive';
  prunedPairs?: number;
}

function pairKey(a: string, b: string): string {
  return a < b ? `${a}\u0000${b}` : `${b}\u0000${a}`;
}

const PAGE_SIZE = 20;

export function SimilarityMatrix({
  files,
  matches,
  graphEdges = [],
  onSelectMatch,
  onSelectEdgePair,
  threshold = 0,
  topN = 0,
  mode = 'indexed',
  prunedPairs = 0,
}: SimilarityMatrixProps) {
  const [search, setSearch] = useState('');
  const [rowPage, setRowPage] = useState(0);
  const [colPage, setColPage] = useState(0);

  const submissionFiles = useMemo(
    () => files.filter((f) => f.role === 'submission'),
    [files]
  );

  const filteredFiles = useMemo(() => {
    const q = search.trim().toLowerCase();
    if (!q) return submissionFiles;
    return submissionFiles.filter(
      (f) =>
        f.displayPath.toLowerCase().includes(q) ||
        f.language.toLowerCase().includes(q)
    );
  }, [submissionFiles, search]);

  const matchMap = useMemo(() => {
    const m = new Map<string, MatchPair>();
    for (const pair of matches) {
      m.set(pairKey(pair.file_a, pair.file_b), pair);
    }
    return m;
  }, [matches]);

  const edgeMap = useMemo(() => {
    const m = new Map<string, GraphEdge>();
    for (const edge of graphEdges) {
      m.set(pairKey(edge.source_path, edge.target_path), edge);
    }
    return m;
  }, [graphEdges]);

  const totalRowPages = Math.max(1, Math.ceil(filteredFiles.length / PAGE_SIZE));
  const totalColPages = Math.max(1, Math.ceil(filteredFiles.length / PAGE_SIZE));
  const safeRowPage = Math.min(rowPage, totalRowPages - 1);
  const safeColPage = Math.min(colPage, totalColPages - 1);

  const visibleRows = useMemo(
    () =>
      filteredFiles.slice(
        safeRowPage * PAGE_SIZE,
        safeRowPage * PAGE_SIZE + PAGE_SIZE
      ),
    [filteredFiles, safeRowPage]
  );

  const visibleCols = useMemo(
    () =>
      filteredFiles.slice(
        safeColPage * PAGE_SIZE,
        safeColPage * PAGE_SIZE + PAGE_SIZE
      ),
    [filteredFiles, safeColPage]
  );

  if (submissionFiles.length === 0) {
    return <div className="alert">No submission files found in this analysis.</div>;
  }

  return (
    <div className="panel">
      <div className="section-header" style={{ marginBottom: '12px' }}>
        <div>
          <h3 style={{ margin: 0, fontSize: '1rem' }}>
            All-Files Similarity Matrix ({submissionFiles.length} analyzed files)
          </h3>
          <p className="section-subtitle">
            Every submitted file is represented. Cross-language pairs and insufficient-evidence files are explicitly marked; click any scored cell to open side-by-side comparison.
          </p>
        </div>

        <div style={{ display: 'flex', gap: '8px', alignItems: 'center', flexWrap: 'wrap' }}>
          <input
            type="search"
            className="input"
            style={{ width: '230px' }}
            placeholder="Filter matrix files..."
            aria-label="Filter matrix files"
            value={search}
            onChange={(e) => {
              setSearch(e.target.value);
              setRowPage(0);
              setColPage(0);
            }}
          />
          {totalRowPages > 1 && (
            <div style={{ display: 'flex', gap: '6px', alignItems: 'center', fontSize: '0.8rem' }}>
              <button
                type="button"
                className="btn btn-sm"
                disabled={safeRowPage === 0}
                onClick={() => setRowPage((p) => Math.max(0, p - 1))}
              >
                Prev Rows
              </button>
              <span className="num">
                R {safeRowPage + 1}/{totalRowPages}
              </span>
              <button
                type="button"
                className="btn btn-sm"
                disabled={safeRowPage + 1 >= totalRowPages}
                onClick={() => setRowPage((p) => p + 1)}
              >
                Next Rows
              </button>
              <button
                type="button"
                className="btn btn-sm"
                disabled={safeColPage === 0}
                onClick={() => setColPage((p) => Math.max(0, p - 1))}
              >
                Prev Cols
              </button>
              <span className="num">
                C {safeColPage + 1}/{totalColPages}
              </span>
              <button
                type="button"
                className="btn btn-sm"
                disabled={safeColPage + 1 >= totalColPages}
                onClick={() => setColPage((p) => p + 1)}
              >
                Next Cols
              </button>
            </div>
          )}
        </div>
      </div>

      <div className="matrix-scroll">
        <table className="matrix-table" aria-label="Similarity matrix">
          <thead>
            <tr>
              <th>Submission File</th>
              {visibleCols.map((col) => (
                <th key={col.fileId} title={`${col.displayPath} (${col.language})`}>
                  {col.displayPath}
                </th>
              ))}
            </tr>
          </thead>
          <tbody>
            {visibleRows.map((row) => (
              <tr key={row.fileId}>
                <th title={`${row.displayPath} | ${row.language} | ${row.evidenceStatus || 'unknown'}`}>
                  <div>{row.displayPath}</div>
                  <div style={{ fontSize: '0.7rem', color: 'var(--text-muted)', fontWeight: 400 }}>
                    {row.language}
                    {row.evidenceStatus === 'insufficient_evidence' ? ' · Low evidence' : ''}
                    {row.parseStatus === 'incomplete' ? ' · Incomplete AST' : ''}
                  </div>
                </th>
                {visibleCols.map((col) => {
                  if (row.fileId === col.fileId) {
                    const noSelfEvidence =
                      row.evidenceStatus === 'insufficient_evidence' ||
                      row.evidenceStatus === 'baseline_only';
                    return (
                      <td
                        key={col.fileId}
                        className={noSelfEvidence ? 'matrix-na' : 'matrix-diag'}
                        title={
                          noSelfEvidence
                            ? 'Insufficient non-baseline fingerprint evidence for self-comparison'
                            : 'Self comparison'
                        }
                      >
                        {noSelfEvidence ? '—' : '100%'}
                      </td>
                    );
                  }
                  if (row.language !== col.language) {
                    return (
                      <td
                        key={col.fileId}
                        className="matrix-na"
                        title={`Cross-language (${row.language} vs ${col.language}) excluded`}
                      >
                        N/A
                      </td>
                    );
                  }
                  if (
                    row.evidenceStatus === 'insufficient_evidence' ||
                    col.evidenceStatus === 'insufficient_evidence' ||
                    row.evidenceStatus === 'baseline_only' ||
                    col.evidenceStatus === 'baseline_only'
                  ) {
                    return (
                      <td
                        key={col.fileId}
                        className="matrix-na"
                        title="Insufficient non-baseline tokens/fingerprints in one or both files"
                      >
                        Low ev.
                      </td>
                    );
                  }

                  const match = matchMap.get(pairKey(row.displayPath, col.displayPath));
                  if (!match) {
                    const edge = edgeMap.get(pairKey(row.displayPath, col.displayPath));
                    if (edge) {
                      const canInspect = Boolean(onSelectEdgePair && row.fileId && col.fileId);
                      return (
                        <td key={col.fileId} style={{ padding: '2px' }}>
                          <button
                            type="button"
                            className={`matrix-cell-btn ${similaritySeverityClass(edge.similarity)}`}
                            disabled={!canInspect}
                            onClick={() => canInspect && onSelectEdgePair?.(row.fileId!, col.fileId!)}
                            title={
                              canInspect
                                ? `${row.displayPath} ↔ ${col.displayPath}: ${formatPct(edge.similarity)} (Top ${topN > 0 ? topN : ''} match list omitted full precompute; click to inspect pair)`
                                : `${row.displayPath} ↔ ${col.displayPath}: ${formatPct(edge.similarity)}`
                            }
                          >
                            {edge.similarity.toFixed(1)}%
                          </button>
                        </td>
                      );
                    }
                    if (threshold > 0) {
                      return (
                        <td
                          key={col.fileId}
                          className="matrix-na num"
                          title={`Pair below ${threshold}% analysis threshold`}
                        >
                          &lt;{threshold}%
                        </td>
                      );
                    }
                    if (mode === 'indexed' && prunedPairs > 0) {
                      return (
                        <td
                          key={col.fileId}
                          className="matrix-na"
                          title="Pruned by indexed candidate search (0 shared fingerprints)"
                        >
                          Pruned
                        </td>
                      );
                    }
                    return (
                      <td key={col.fileId} className="pct-low num" title="0.00% measured similarity">
                        0.0%
                      </td>
                    );
                  }

                  return (
                    <td key={col.fileId} style={{ padding: '2px' }}>
                      <button
                        type="button"
                        className={`matrix-cell-btn ${similaritySeverityClass(match.similarity)}`}
                        onClick={() => onSelectMatch(match)}
                        title={`Compare ${match.file_a} and ${match.file_b} (${formatPct(match.similarity)})`}
                      >
                        {match.similarity.toFixed(1)}%
                      </button>
                    </td>
                  );
                })}
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </div>
  );
}
