import { ExternalLink, Play, RefreshCw, Trash2 } from 'lucide-react';
import { useCallback, useEffect, useRef, useState } from 'react';
import {
  deleteResult,
  downloadExportReport,
  getResultsList,
  startAnalysis,
} from '../api/client';
import type { HistoryJobItem } from '../types/api';
import {
  formatDateTime,
  formatPct,
  similaritySeverityClass,
} from '../utils/format';

interface HistoryPageProps {
  onOpenJob: (jobId: string) => void;
  onJobDeleted?: (jobId: string) => void;
}

const HISTORY_PAGE_SIZE = 20;

export function HistoryPage({ onOpenJob, onJobDeleted }: HistoryPageProps) {
  const [items, setItems] = useState<HistoryJobItem[]>([]);
  const [total, setTotal] = useState(0);
  const [page, setPage] = useState(0);
  const [statusFilter, setStatusFilter] = useState('all');
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const activeAbortRef = useRef<AbortController | null>(null);
  const reqSeqRef = useRef(0);

  const load = useCallback(
    async (externalSignal?: AbortSignal) => {
      const seq = ++reqSeqRef.current;
      activeAbortRef.current?.abort();
      const controller = new AbortController();
      activeAbortRef.current = controller;

      if (externalSignal) {
        if (externalSignal.aborted) {
          controller.abort();
          return;
        }
        externalSignal.addEventListener('abort', () => controller.abort(), { once: true });
      }

      setLoading(true);
      setError(null);
      try {
        const res = await getResultsList(
          {
            limit: HISTORY_PAGE_SIZE,
            offset: page * HISTORY_PAGE_SIZE,
            status: statusFilter === 'all' ? undefined : statusFilter,
          },
          controller.signal
        );
        if (seq !== reqSeqRef.current || controller.signal.aborted) return;
        setItems(res.items);
        setTotal(res.total);
      } catch (err) {
        if (seq !== reqSeqRef.current || (err as Error).name === 'AbortError') return;
        setError(err instanceof Error ? err.message : 'Failed to load job history');
      } finally {
        if (seq === reqSeqRef.current && !controller.signal.aborted) {
          setLoading(false);
        }
      }
    },
    [page, statusFilter]
  );

  useEffect(() => {
    const controller = new AbortController();
    load(controller.signal);
    return () => {
      controller.abort();
      activeAbortRef.current?.abort();
    };
  }, [load]);

  const handleDelete = async (jobId: string) => {
    setError(null);
    try {
      await deleteResult(jobId);
      onJobDeleted?.(jobId);
      const nextTotal = Math.max(0, total - 1);
      const maxValidPage = Math.max(0, Math.ceil(nextTotal / HISTORY_PAGE_SIZE) - 1);
      if (page > maxValidPage) {
        setTotal(nextTotal);
        setPage(maxValidPage);
      } else {
        await load();
      }
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Failed to delete job');
    }
  };

  const handleStartUploaded = async (jobId: string) => {
    setError(null);
    try {
      await startAnalysis(jobId);
      onOpenJob(jobId);
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Failed to start uploaded job');
    }
  };

  const handleExportJson = async (jobId: string) => {
    setError(null);
    try {
      await downloadExportReport(jobId, 'json');
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Failed to export JSON report');
    }
  };

  const totalPages = Math.max(1, Math.ceil(total / HISTORY_PAGE_SIZE));

  return (
    <div className="panel">
      <div className="section-header" style={{ marginBottom: '14px' }}>
        <div>
          <h1 className="section-title">Analysis Job History</h1>
          <p className="section-subtitle">
            Persistent SQLite record of uploaded workspaces, engine parameters, and results ({total} total).
          </p>
        </div>

        <div style={{ display: 'flex', gap: '8px', alignItems: 'center' }}>
          <select
            className="select"
            style={{ width: '160px' }}
            aria-label="Filter jobs by status"
            value={statusFilter}
            onChange={(e) => {
              setPage(0);
              setStatusFilter(e.target.value);
            }}
          >
            <option value="all">All Statuses</option>
            <option value="completed">Completed</option>
            <option value="running">Running</option>
            <option value="pending">Pending</option>
            <option value="failed">Failed</option>
            <option value="cancelled">Cancelled</option>
          </select>

          <button type="button" className="btn btn-sm" onClick={() => load()}>
            <RefreshCw size={14} />
            <span>Refresh</span>
          </button>
        </div>
      </div>

      {error && <div className="alert alert-error">{error}</div>}
      {loading ? (
        <div className="alert">Loading saved analyses...</div>
      ) : items.length === 0 ? (
        <div className="alert">No analysis jobs match the current filter.</div>
      ) : (
        <>
          <div className="table-wrap">
            <table className="data-table">
              <thead>
                <tr>
                  <th>Name</th>
                  <th>Status</th>
                  <th>Files</th>
                  <th>Highest %</th>
                  <th>Matches</th>
                  <th>Mode / Technique</th>
                  <th>Created</th>
                  <th>Actions</th>
                </tr>
              </thead>
              <tbody>
                {items.map((item) => (
                  <tr key={item.id}>
                    <td>
                      <div style={{ fontWeight: 600 }}>{item.name}</div>
                      <div className="mono" style={{ fontSize: '0.73rem', color: 'var(--text-muted)' }}>
                        {item.id}
                      </div>
                    </td>
                    <td>
                      <span
                        className={`badge ${
                          item.status === 'completed'
                            ? 'badge-low'
                            : item.status === 'failed'
                              ? 'badge-high'
                              : 'badge-mid'
                        }`}
                      >
                        {item.status}
                      </span>
                    </td>
                    <td className="num">
                      {item.filesCount}
                      {item.baselineCount > 0 ? ` (+${item.baselineCount} base)` : ''}
                    </td>
                    <td
                      className={`num ${
                        item.summary
                          ? similaritySeverityClass(item.summary.highest_similarity)
                          : ''
                      }`}
                    >
                      {item.summary ? formatPct(item.summary.highest_similarity) : '—'}
                    </td>
                    <td className="num">{item.summary ? item.summary.matches_above_threshold : '—'}</td>
                    <td>
                      {item.config.mode} / {item.config.similarityMode}
                    </td>
                    <td>{formatDateTime(item.createdAt)}</td>
                    <td>
                      <div style={{ display: 'flex', gap: '6px' }}>
                        {item.status === 'pending' && item.stage === 'uploaded' && (
                          <button
                            type="button"
                            className="btn btn-sm btn-primary"
                            onClick={() => handleStartUploaded(item.id)}
                          >
                            <Play size={12} />
                            <span>Start</span>
                          </button>
                        )}
                        <button
                          type="button"
                          className="btn btn-sm btn-primary"
                          onClick={() => onOpenJob(item.id)}
                        >
                          <ExternalLink size={12} />
                          <span>Open</span>
                        </button>
                        {item.status === 'completed' && (
                          <button
                            type="button"
                            className="btn btn-sm"
                            onClick={() => handleExportJson(item.id)}
                          >
                            JSON
                          </button>
                        )}
                        <button
                          type="button"
                          className="btn btn-sm btn-danger"
                          aria-label={`Delete job ${item.name}`}
                          onClick={() => handleDelete(item.id)}
                        >
                          <Trash2 size={12} />
                        </button>
                      </div>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          {totalPages > 1 && (
            <div style={{ display: 'flex', gap: '8px', justifyContent: 'flex-end', alignItems: 'center', marginTop: '12px', fontSize: '0.82rem' }}>
              <button
                type="button"
                className="btn btn-sm"
                disabled={page === 0}
                onClick={() => setPage((p) => Math.max(0, p - 1))}
              >
                Prev
              </button>
              <span className="num">Page {page + 1} / {totalPages}</span>
              <button
                type="button"
                className="btn btn-sm"
                disabled={page + 1 >= totalPages}
                onClick={() => setPage((p) => p + 1)}
              >
                Next
              </button>
            </div>
          )}
        </>
      )}
    </div>
  );
}
