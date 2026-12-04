import { ExternalLink, RefreshCw, Trash2 } from 'lucide-react';
import { useEffect, useMemo, useState } from 'react';
import { deleteResult, downloadExportReport, getResultsList } from '../api/client';
import type { HistoryJobItem } from '../types/api';
import {
  formatDateTime,
  formatPct,
  similaritySeverityClass,
} from '../utils/format';

interface HistoryPageProps {
  onOpenJob: (jobId: string) => void;
}

export function HistoryPage({ onOpenJob }: HistoryPageProps) {
  const [items, setItems] = useState<HistoryJobItem[]>([]);
  const [statusFilter, setStatusFilter] = useState('all');
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);

  const load = async (signal?: AbortSignal) => {
    setLoading(true);
    setError(null);
    try {
      const res = await getResultsList(signal);
      setItems(res.items);
    } catch (err) {
      if ((err as Error).name === 'AbortError') return;
      setError(err instanceof Error ? err.message : 'Failed to load job history');
    } finally {
      setLoading(false);
    }
  };

  useEffect(() => {
    const controller = new AbortController();
    load(controller.signal);
    return () => controller.abort();
  }, []);

  const filtered = useMemo(() => {
    if (statusFilter === 'all') return items;
    return items.filter((i) => i.status === statusFilter);
  }, [items, statusFilter]);

  const handleDelete = async (jobId: string) => {
    try {
      await deleteResult(jobId);
      setItems((prev) => prev.filter((item) => item.id !== jobId));
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Failed to delete job');
    }
  };

  return (
    <div className="panel">
      <div className="section-header" style={{ marginBottom: '14px' }}>
        <div>
          <h1 className="section-title">Analysis Job History</h1>
          <p className="section-subtitle">
            Persistent SQLite record of uploaded workspaces, engine parameters, and results.
          </p>
        </div>

        <div style={{ display: 'flex', gap: '8px', alignItems: 'center' }}>
          <select
            className="select"
            style={{ width: '160px' }}
            aria-label="Filter jobs by status"
            value={statusFilter}
            onChange={(e) => setStatusFilter(e.target.value)}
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
      ) : filtered.length === 0 ? (
        <div className="alert">No analysis jobs match the current filter.</div>
      ) : (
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
              {filtered.map((item) => (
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
                          onClick={() => downloadExportReport(item.id, 'json')}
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
      )}
    </div>
  );
}
