import { FileCode2, FolderUp, Play, Trash2, UploadCloud } from 'lucide-react';
import { useState, type ChangeEvent, type DragEvent } from 'react';
import { deleteResult, startAnalysis, uploadWorkspace, type UploadEntry } from '../api/client';
import type { AnalysisConfig, ComparisonMode, HeaderLanguage, SimilarityMode } from '../types/api';
import { detectExtensionLanguage, formatBytes } from '../utils/format';

interface WorkspacePageProps {
  onJobStarted: (jobId: string) => void;
}

const DEFAULT_CONFIG: AnalysisConfig = {
  k: 5,
  window: 4,
  threshold: 25,
  topN: 0,
  threads: 0,
  mode: 'indexed',
  similarityMode: 'hybrid',
  weightToken: 0.5,
  weightAst: 0.5,
  normalize: true,
  headerLanguage: 'c',
};

function disambiguateLocalPath(candidate: string, used: Set<string>): string {
  if (!used.has(candidate)) {
    used.add(candidate);
    return candidate;
  }
  const slash = candidate.lastIndexOf('/');
  const dir = slash >= 0 ? candidate.slice(0, slash) : '';
  const baseWithExt = slash >= 0 ? candidate.slice(slash + 1) : candidate;
  const dot = baseWithExt.lastIndexOf('.');
  const base = dot >= 0 ? baseWithExt.slice(0, dot) : baseWithExt;
  const ext = dot >= 0 ? baseWithExt.slice(dot) : '';
  let n = 2;
  while (true) {
    const nextName = `${base} (${n})${ext}`;
    const nextPath = dir ? `${dir}/${nextName}` : nextName;
    if (!used.has(nextPath)) {
      used.add(nextPath);
      return nextPath;
    }
    n += 1;
  }
}

function mergeUploadedFiles(
  existing: UploadEntry[],
  incoming: FileList | File[],
  headerLanguage: HeaderLanguage
): { next: UploadEntry[]; rejected: string[] } {
  const used = new Set(existing.map((e) => e.displayPath));
  const merged = [...existing];
  const rejected: string[] = [];

  for (const file of Array.from(incoming)) {
    const rel = (file as File & { webkitRelativePath?: string }).webkitRelativePath;
    const rawPath = (rel && rel.trim()) ? rel.replace(/\\/g, '/') : file.name;
    if (!detectExtensionLanguage(rawPath, headerLanguage)) {
      rejected.push(rawPath);
      continue;
    }
    const displayPath = disambiguateLocalPath(rawPath, used);
    merged.push({ file, displayPath });
  }

  return { next: merged, rejected };
}

export function WorkspacePage({ onJobStarted }: WorkspacePageProps) {
  const [jobName, setJobName] = useState('');
  const [submissions, setSubmissions] = useState<UploadEntry[]>([]);
  const [baseline, setBaseline] = useState<UploadEntry[]>([]);
  const [config, setConfig] = useState<AnalysisConfig>(DEFAULT_CONFIG);
  const [draggingSub, setDraggingSub] = useState(false);
  const [draggingBase, setDraggingBase] = useState(false);
  const [rejectedFiles, setRejectedFiles] = useState<string[]>([]);
  const [error, setError] = useState<string | null>(null);
  const [submitting, setSubmitting] = useState(false);
  const [pendingJobId, setPendingJobId] = useState<string | null>(null);

  const resetPendingUpload = () => {
    if (!pendingJobId) return;
    const staleId = pendingJobId;
    setPendingJobId(null);
    void deleteResult(staleId).catch(() => {});
  };

  const handleFilesAdded = (
    incoming: FileList | null,
    target: 'submission' | 'baseline'
  ) => {
    if (!incoming || incoming.length === 0) return;
    setError(null);
    resetPendingUpload();
    if (target === 'submission') {
      const { next, rejected } = mergeUploadedFiles(
        submissions,
        incoming,
        config.headerLanguage
      );
      setSubmissions(next);
      setRejectedFiles(rejected);
    } else {
      const { next, rejected } = mergeUploadedFiles(
        baseline,
        incoming,
        config.headerLanguage
      );
      setBaseline(next);
      setRejectedFiles(rejected);
    }
  };

  const handleDrop = (
    e: DragEvent<HTMLDivElement>,
    target: 'submission' | 'baseline'
  ) => {
    e.preventDefault();
    if (target === 'submission') setDraggingSub(false);
    else setDraggingBase(false);
    handleFilesAdded(e.dataTransfer.files, target);
  };

  const handleStart = async () => {
    setError(null);
    if (submissions.length === 0) {
      setError('Select at least one supported source file before starting analysis.');
      return;
    }
    if (config.k < 1 || config.k > 20 || config.window < 1 || config.window > 50) {
      setError('k-gram size must be 1–20 and winnowing window must be 1–50.');
      return;
    }
    if (config.similarityMode === 'hybrid' && config.weightToken + config.weightAst <= 0) {
      setError('Hybrid token and AST weights must sum to greater than zero.');
      return;
    }

    setSubmitting(true);
    let currentJobId = pendingJobId;
    try {
      if (!currentJobId) {
        const up = await uploadWorkspace({
          name: jobName,
          submissions,
          baseline,
          config,
        });
        currentJobId = up.jobId;
        setPendingJobId(currentJobId);
      }
      await startAnalysis(currentJobId, config);
      setPendingJobId(null);
      onJobStarted(currentJobId);
    } catch (err) {
      const msg = err instanceof Error ? err.message : 'Upload or analysis launch failed.';
      setError(
        currentJobId
          ? `Upload saved (job ${currentJobId}); start failed: ${msg}`
          : msg
      );
      setSubmitting(false);
    }
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '18px' }}>
      <div className="panel">
        <div className="section-header" style={{ marginBottom: '12px' }}>
          <div>
            <h1 className="section-title">New Code-Clone &amp; Provenance Analysis</h1>
            <p className="section-subtitle">
              Upload multi-language source submissions (.c, .cpp, .h, .py, .java, .js, .ts) and optional instructor starter code to run deterministic Tree-sitter AST + 64-bit winnowed fingerprint analysis.
            </p>
          </div>
          <button
            type="button"
            className="btn btn-primary"
            disabled={submitting || submissions.length === 0}
            onClick={handleStart}
          >
            <Play size={15} />
            <span>
              {submitting
                ? pendingJobId
                  ? 'Retrying Start...'
                  : 'Uploading & Starting...'
                : pendingJobId
                  ? 'Retry Start Analysis'
                  : 'Start Analysis'}
            </span>
          </button>
        </div>

        <div className="field" style={{ maxWidth: '460px' }}>
          <label htmlFor="analysis-name-input" className="field-label">
            Analysis Name (optional)
          </label>
          <input
            id="analysis-name-input"
            type="text"
            className="input"
            maxLength={120}
            placeholder="e.g., CS201 Lab 4 — Graph Search Submissions"
            value={jobName}
            onChange={(e) => setJobName(e.target.value)}
          />
        </div>
      </div>

      {error && (
        <div className="alert alert-error" role="alert">
          {error}
        </div>
      )}

      {rejectedFiles.length > 0 && (
        <div className="alert alert-warn" role="status">
          Skipped {rejectedFiles.length} unsupported file(s):{' '}
          <span className="mono">{rejectedFiles.slice(0, 6).join(', ')}</span>
          {rejectedFiles.length > 6 ? ` (+${rejectedFiles.length - 6} more)` : ''}
        </div>
      )}

      <div className="two-col">
        <div className="panel">
          <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: '10px' }}>
            <div>
              <h2 style={{ margin: 0, fontSize: '1rem' }}>Submission Source Files</h2>
              <div style={{ fontSize: '0.8rem', color: 'var(--text-secondary)' }}>
                {submissions.length} file(s) staged
              </div>
            </div>
            {submissions.length > 0 && (
              <button
                type="button"
                className="btn btn-sm"
                onClick={() => {
                  setSubmissions([]);
                  resetPendingUpload();
                }}
              >
                <Trash2 size={13} />
                <span>Clear</span>
              </button>
            )}
          </div>

          <div
            className={`dropzone ${draggingSub ? 'dragging' : ''}`}
            onDragOver={(e) => {
              e.preventDefault();
              setDraggingSub(true);
            }}
            onDragLeave={() => setDraggingSub(false)}
            onDrop={(e) => handleDrop(e, 'submission')}
          >
            <UploadCloud size={24} style={{ color: 'var(--accent)', marginBottom: '6px' }} />
            <div style={{ fontSize: '0.9rem', fontWeight: 600 }}>
              Drop submission files or folders here
            </div>
            <div style={{ fontSize: '0.78rem', color: 'var(--text-muted)', margin: '4px 0 12px' }}>
              Supports C, C++, Python, Java, JavaScript, TypeScript
            </div>
            <div style={{ display: 'flex', gap: '8px', justifyContent: 'center', flexWrap: 'wrap' }}>
              <label className="btn btn-sm">
                <FileCode2 size={14} />
                <span>Select Files</span>
                <input
                  type="file"
                  multiple
                  aria-label="Select submission files"
                  style={{ display: 'none' }}
                  onChange={(e: ChangeEvent<HTMLInputElement>) => {
                    handleFilesAdded(e.target.files, 'submission');
                    e.target.value = '';
                  }}
                />
              </label>
              <label className="btn btn-sm">
                <FolderUp size={14} />
                <span>Select Folder</span>
                <input
                  type="file"
                  multiple
                  aria-label="Select submission folder"
                  style={{ display: 'none' }}
                  {...({ webkitdirectory: '' } as Record<string, string>)}
                  onChange={(e: ChangeEvent<HTMLInputElement>) => {
                    handleFilesAdded(e.target.files, 'submission');
                    e.target.value = '';
                  }}
                />
              </label>
            </div>
          </div>

          {submissions.length > 0 && (
            <div className="file-list" aria-label="Staged submission files">
              {submissions.map((item) => (
                <div className="file-row" key={item.displayPath}>
                  <span className="mono" style={{ overflow: 'hidden', textOverflow: 'ellipsis' }}>
                    {item.displayPath}
                  </span>
                  <span style={{ display: 'flex', gap: '8px', alignItems: 'center', flexShrink: 0 }}>
                    <span className="badge">
                      {detectExtensionLanguage(item.displayPath, config.headerLanguage)}
                    </span>
                    <span className="num" style={{ color: 'var(--text-muted)' }}>
                      {formatBytes(item.file.size)}
                    </span>
                    <button
                      type="button"
                      className="btn btn-sm"
                      aria-label={`Remove ${item.displayPath}`}
                      onClick={() => {
                        setSubmissions((prev) =>
                          prev.filter((x) => x.displayPath !== item.displayPath)
                        );
                        resetPendingUpload();
                      }}
                    >
                      ×
                    </button>
                  </span>
                </div>
              ))}
            </div>
          )}
        </div>

        <div className="panel">
          <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: '10px' }}>
            <div>
              <h2 style={{ margin: 0, fontSize: '1rem' }}>
                Baseline / Starter Code (Optional)
              </h2>
              <div style={{ fontSize: '0.8rem', color: 'var(--text-secondary)' }}>
                {baseline.length} starter file(s) staged for fingerprint suppression
              </div>
            </div>
            {baseline.length > 0 && (
              <button
                type="button"
                className="btn btn-sm"
                onClick={() => {
                  setBaseline([]);
                  resetPendingUpload();
                }}
              >
                <Trash2 size={13} />
                <span>Clear</span>
              </button>
            )}
          </div>

          <div
            className={`dropzone ${draggingBase ? 'dragging' : ''}`}
            onDragOver={(e) => {
              e.preventDefault();
              setDraggingBase(true);
            }}
            onDragLeave={() => setDraggingBase(false)}
            onDrop={(e) => handleDrop(e, 'baseline')}
          >
            <UploadCloud size={24} style={{ color: 'var(--text-muted)', marginBottom: '6px' }} />
            <div style={{ fontSize: '0.9rem', fontWeight: 600 }}>
              Drop instructor starter templates here
            </div>
            <div style={{ fontSize: '0.78rem', color: 'var(--text-muted)', margin: '4px 0 12px' }}>
              Matching token &amp; AST fingerprints are excluded per language to prevent boilerplate inflation
            </div>
            <div style={{ display: 'flex', gap: '8px', justifyContent: 'center', flexWrap: 'wrap' }}>
              <label className="btn btn-sm">
                <FileCode2 size={14} />
                <span>Select Baseline Files</span>
                <input
                  type="file"
                  multiple
                  aria-label="Select baseline files"
                  style={{ display: 'none' }}
                  onChange={(e: ChangeEvent<HTMLInputElement>) => {
                    handleFilesAdded(e.target.files, 'baseline');
                    e.target.value = '';
                  }}
                />
              </label>
              <label className="btn btn-sm">
                <FolderUp size={14} />
                <span>Select Baseline Folder</span>
                <input
                  type="file"
                  multiple
                  aria-label="Select baseline folder"
                  style={{ display: 'none' }}
                  {...({ webkitdirectory: '' } as Record<string, string>)}
                  onChange={(e: ChangeEvent<HTMLInputElement>) => {
                    handleFilesAdded(e.target.files, 'baseline');
                    e.target.value = '';
                  }}
                />
              </label>
            </div>
          </div>

          {baseline.length > 0 && (
            <div className="file-list" aria-label="Staged baseline files">
              {baseline.map((item) => (
                <div className="file-row" key={item.displayPath}>
                  <span className="mono" style={{ overflow: 'hidden', textOverflow: 'ellipsis' }}>
                    {item.displayPath}
                  </span>
                  <span style={{ display: 'flex', gap: '8px', alignItems: 'center', flexShrink: 0 }}>
                    <span className="badge">
                      {detectExtensionLanguage(item.displayPath, config.headerLanguage)}
                    </span>
                    <button
                      type="button"
                      className="btn btn-sm"
                      aria-label={`Remove baseline ${item.displayPath}`}
                      onClick={() => {
                        setBaseline((prev) =>
                          prev.filter((x) => x.displayPath !== item.displayPath)
                        );
                        resetPendingUpload();
                      }}
                    >
                      ×
                    </button>
                  </span>
                </div>
              ))}
            </div>
          )}
        </div>
      </div>

      <div className="panel">
        <h2 style={{ margin: '0 0 12px', fontSize: '1rem' }}>Algorithm &amp; Engine Parameters</h2>
        <div className="form-grid">
          <div className="field">
            <label htmlFor="cfg-similarity" className="field-label">
              Scoring Technique
            </label>
            <select
              id="cfg-similarity"
              className="select"
              value={config.similarityMode}
              onChange={(e) =>
                setConfig((c) => ({ ...c, similarityMode: e.target.value as SimilarityMode }))
              }
            >
              <option value="hybrid">Hybrid (Normalized Token + AST)</option>
              <option value="token">Normalized Token Winnowing</option>
              <option value="ast">Canonical AST Structural</option>
            </select>
          </div>

          <div className="field">
            <label htmlFor="cfg-mode" className="field-label">
              Comparison Strategy
            </label>
            <select
              id="cfg-mode"
              className="select"
              value={config.mode}
              onChange={(e) =>
                setConfig((c) => ({ ...c, mode: e.target.value as ComparisonMode }))
              }
            >
              <option value="indexed">Inverted Fingerprint Index (Fast)</option>
              <option value="exhaustive">Exhaustive Same-Language All Pairs</option>
            </select>
          </div>

          <div className="field">
            <label htmlFor="cfg-k" className="field-label">
              K-Gram Size (1–20)
            </label>
            <input
              id="cfg-k"
              type="number"
              className="input"
              min={1}
              max={20}
              value={config.k}
              onChange={(e) => setConfig((c) => ({ ...c, k: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="cfg-window" className="field-label">
              Winnowing Window (1–50)
            </label>
            <input
              id="cfg-window"
              type="number"
              className="input"
              min={1}
              max={50}
              value={config.window}
              onChange={(e) => setConfig((c) => ({ ...c, window: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="cfg-threshold" className="field-label">
              Min Similarity Threshold %
            </label>
            <input
              id="cfg-threshold"
              type="number"
              className="input"
              min={0}
              max={100}
              step={1}
              value={config.threshold}
              onChange={(e) => setConfig((c) => ({ ...c, threshold: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="cfg-topn" className="field-label">
              Top N Matches (0 = All)
            </label>
            <input
              id="cfg-topn"
              type="number"
              className="input"
              min={0}
              max={10000}
              value={config.topN}
              onChange={(e) => setConfig((c) => ({ ...c, topN: Number(e.target.value) }))}
            />
          </div>

          <div className="field">
            <label htmlFor="cfg-header" className="field-label">
              Header (.h) Language Default
            </label>
            <select
              id="cfg-header"
              className="select"
              value={config.headerLanguage}
              onChange={(e) =>
                setConfig((c) => ({ ...c, headerLanguage: e.target.value as HeaderLanguage }))
              }
            >
              <option value="c">Treat .h as C (default)</option>
              <option value="cpp">Treat .h as C++</option>
            </select>
          </div>

          <div className="field">
            <label htmlFor="cfg-threads" className="field-label">
              Worker Threads (0 = Auto)
            </label>
            <input
              id="cfg-threads"
              type="number"
              className="input"
              min={0}
              max={64}
              value={config.threads}
              onChange={(e) => setConfig((c) => ({ ...c, threads: Number(e.target.value) }))}
            />
          </div>

          {config.similarityMode === 'hybrid' && (
            <>
              <div className="field">
                <label htmlFor="cfg-wtok" className="field-label">
                  Token Weight
                </label>
                <input
                  id="cfg-wtok"
                  type="number"
                  className="input"
                  min={0}
                  max={1}
                  step={0.1}
                  value={config.weightToken}
                  onChange={(e) =>
                    setConfig((c) => ({ ...c, weightToken: Number(e.target.value) }))
                  }
                />
              </div>

              <div className="field">
                <label htmlFor="cfg-wast" className="field-label">
                  AST Weight
                </label>
                <input
                  id="cfg-wast"
                  type="number"
                  className="input"
                  min={0}
                  max={1}
                  step={0.1}
                  value={config.weightAst}
                  onChange={(e) =>
                    setConfig((c) => ({ ...c, weightAst: Number(e.target.value) }))
                  }
                />
              </div>
            </>
          )}
        </div>

        <label
          style={{
            display: 'inline-flex',
            alignItems: 'center',
            gap: '8px',
            marginTop: '14px',
            fontSize: '0.86rem',
          }}
        >
          <input
            type="checkbox"
            checked={config.normalize}
            onChange={(e) => setConfig((c) => ({ ...c, normalize: e.target.checked }))}
          />
          <span>
            Normalize identifiers/literals &amp; collapse redundant AST parentheses
          </span>
        </label>
      </div>
    </div>
  );
}
