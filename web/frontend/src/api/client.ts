import type {
  AnalysisConfig,
  AnalysisResultPayload,
  BenchmarkConfigInput,
  BenchmarkRunRecord,
  ExportFormat,
  FileContentResponse,
  FunctionMatch,
  HealthResponse,
  HistoryJobItem,
  JobStatusResponse,
  MatchPair,
} from '../types/api';

const API_BASE = '/api';
const API_KEY_STORAGE = 'echotrace_api_key';

export class ApiError extends Error {
  status: number;
  code: string;
  details?: unknown;

  constructor(status: number, message: string, code = 'API_ERROR', details?: unknown) {
    super(message);
    this.name = 'ApiError';
    this.status = status;
    this.code = code;
    this.details = details;
  }
}

export function getStoredApiKey(): string {
  try {
    return window.sessionStorage.getItem(API_KEY_STORAGE) || '';
  } catch {
    return '';
  }
}

export function setStoredApiKey(key: string): void {
  try {
    if (!key.trim()) {
      window.sessionStorage.removeItem(API_KEY_STORAGE);
    } else {
      window.sessionStorage.setItem(API_KEY_STORAGE, key.trim());
    }
  } catch {
    // Ignore storage unavailability in restricted contexts.
  }
}

async function requestJson<T>(
  path: string,
  init: RequestInit = {}
): Promise<T> {
  const headers = new Headers(init.headers);
  const apiKey = getStoredApiKey();
  if (apiKey && !headers.has('x-api-key')) {
    headers.set('x-api-key', apiKey);
  }

  const res = await fetch(`${API_BASE}${path}`, {
    ...init,
    headers,
  });

  if (!res.ok) {
    let errBody: { error?: string; code?: string; details?: unknown } = {};
    try {
      errBody = await res.json();
    } catch {
      errBody = { error: res.statusText || `HTTP ${res.status}` };
    }
    throw new ApiError(
      res.status,
      errBody.error || `Request failed with HTTP ${res.status}`,
      errBody.code || 'HTTP_ERROR',
      errBody.details
    );
  }

  return res.json() as Promise<T>;
}

export interface UploadEntry {
  file: File;
  displayPath: string;
}

export function getHealth(signal?: AbortSignal): Promise<HealthResponse> {
  return requestJson<HealthResponse>('/health', { signal });
}

export function uploadWorkspace(params: {
  name?: string;
  submissions: UploadEntry[];
  baseline: UploadEntry[];
  config: AnalysisConfig;
  signal?: AbortSignal;
}): Promise<{
  jobId: string;
  name: string;
  status: string;
  filesCount: number;
  baselineCount: number;
}> {
  const form = new FormData();
  if (params.name && params.name.trim()) {
    form.append('name', params.name.trim());
  }
  form.append('config', JSON.stringify(params.config));

  const filePaths: string[] = [];
  for (const item of params.submissions) {
    form.append('files', item.file, item.file.name);
    filePaths.push(item.displayPath || item.file.name);
  }
  form.append('filePaths', JSON.stringify(filePaths));

  if (params.baseline.length > 0) {
    const baselinePaths: string[] = [];
    for (const item of params.baseline) {
      form.append('baselineFiles', item.file, item.file.name);
      baselinePaths.push(item.displayPath || item.file.name);
    }
    form.append('baselinePaths', JSON.stringify(baselinePaths));
  }

  return requestJson('/upload', {
    method: 'POST',
    body: form,
    signal: params.signal,
  });
}

export function startAnalysis(
  jobId: string,
  config?: Partial<AnalysisConfig>,
  signal?: AbortSignal
): Promise<{ jobId: string; status: string; stage: string }> {
  return requestJson(`/analysis/${encodeURIComponent(jobId)}/start`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(config || {}),
    signal,
  });
}

export function getAnalysisStatus(
  jobId: string,
  signal?: AbortSignal
): Promise<JobStatusResponse> {
  return requestJson<JobStatusResponse>(
    `/analysis/${encodeURIComponent(jobId)}/status`,
    { signal }
  );
}

export function cancelAnalysis(jobId: string): Promise<{ jobId: string; status: string }> {
  return requestJson(`/analysis/${encodeURIComponent(jobId)}/cancel`, {
    method: 'POST',
  });
}

export function getResultsList(
  params?: { limit?: number; offset?: number; status?: string },
  signal?: AbortSignal
): Promise<{
  total: number;
  items: HistoryJobItem[];
}> {
  const sp = new URLSearchParams();
  if (params?.limit !== undefined) sp.set('limit', String(params.limit));
  if (params?.offset !== undefined) sp.set('offset', String(params.offset));
  if (params?.status) sp.set('status', params.status);
  const qs = sp.toString();
  return requestJson(`/results${qs ? `?${qs}` : ''}`, { signal });
}

export function getResultDetail(
  jobId: string,
  signal?: AbortSignal
): Promise<AnalysisResultPayload> {
  return requestJson<AnalysisResultPayload>(
    `/results/${encodeURIComponent(jobId)}`,
    { signal }
  );
}

export function getFileContent(
  jobId: string,
  fileId: string,
  signal?: AbortSignal
): Promise<FileContentResponse> {
  return requestJson<FileContentResponse>(
    `/results/${encodeURIComponent(jobId)}/files/${encodeURIComponent(fileId)}`,
    { signal }
  );
}

export function compareResultPair(
  jobId: string,
  lhsFileId: string,
  rhsFileId: string,
  signal?: AbortSignal
): Promise<{
  jobId: string;
  lhsFileId: string;
  rhsFileId: string;
  match: MatchPair | null;
  functionMatches: FunctionMatch[];
}> {
  const qs = new URLSearchParams({ lhsFileId, rhsFileId }).toString();
  return requestJson(`/results/${encodeURIComponent(jobId)}/compare?${qs}`, { signal });
}

export function deleteResult(jobId: string): Promise<{ deleted: boolean; jobId: string }> {
  return requestJson(`/results/${encodeURIComponent(jobId)}`, {
    method: 'DELETE',
  });
}

export async function downloadExportReport(
  jobId: string,
  format: ExportFormat
): Promise<void> {
  const headers = new Headers();
  const apiKey = getStoredApiKey();
  if (apiKey) headers.set('x-api-key', apiKey);

  const res = await fetch(
    `${API_BASE}/results/${encodeURIComponent(jobId)}/export?format=${encodeURIComponent(format)}`,
    { headers }
  );

  if (!res.ok) {
    let msg = `Export failed with HTTP ${res.status}`;
    try {
      const json = await res.json();
      if (json.error) msg = json.error;
    } catch {
      // Ignore non-JSON body.
    }
    throw new ApiError(res.status, msg, 'EXPORT_FAILED');
  }

  const blob = await res.blob();
  const ext = format === 'text' ? 'txt' : format;
  const url = URL.createObjectURL(blob);
  const anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = `echotrace-${jobId}.${ext}`;
  document.body.appendChild(anchor);
  anchor.click();
  anchor.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export function listBenchmarks(signal?: AbortSignal): Promise<{ items: BenchmarkRunRecord[] }> {
  return requestJson('/benchmark', { signal });
}

export function runBenchmark(
  config: BenchmarkConfigInput,
  signal?: AbortSignal
): Promise<BenchmarkRunRecord> {
  return requestJson<BenchmarkRunRecord>('/benchmark', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(config),
    signal,
  });
}
