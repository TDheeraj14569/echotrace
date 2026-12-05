export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return '0 B';
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatPct(val: number | undefined | null, digits = 2): string {
  if (val === undefined || val === null || !Number.isFinite(val)) return '0.00%';
  return `${val.toFixed(digits)}%`;
}

export function similaritySeverityClass(val: number): 'pct-high' | 'pct-mid' | 'pct-low' {
  if (val >= 70) return 'pct-high';
  if (val >= 30) return 'pct-mid';
  return 'pct-low';
}

export function similarityBadgeClass(val: number): 'badge-high' | 'badge-mid' | 'badge-low' {
  if (val >= 70) return 'badge-high';
  if (val >= 30) return 'badge-mid';
  return 'badge-low';
}

export function metricAccuracyClass(pct: number): 'pct-high' | 'pct-mid' | 'pct-low' {
  if (pct >= 80) return 'pct-low';
  if (pct >= 50) return 'pct-mid';
  return 'pct-high';
}

export function formatDateTime(iso: string | null | undefined): string {
  if (!iso) return '—';
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return iso;
  return d.toLocaleString();
}

export function detectExtensionLanguage(filename: string, headerLang: 'c' | 'cpp' = 'c'): string | null {
  const lower = filename.toLowerCase();
  const dot = lower.lastIndexOf('.');
  if (dot < 0) return null;
  const ext = lower.slice(dot);
  switch (ext) {
    case '.c': return 'C';
    case '.h': return headerLang === 'cpp' ? 'C++' : 'C';
    case '.cpp':
    case '.cc':
    case '.cxx':
    case '.hpp':
    case '.hh':
    case '.hxx':
      return 'C++';
    case '.py':
    case '.pyw':
      return 'Python';
    case '.java':
      return 'Java';
    case '.js':
    case '.jsx':
      return 'JavaScript';
    case '.ts':
    case '.tsx':
      return 'TypeScript';
    default:
      return null;
  }
}

export const CLUSTER_PALETTE = [
  '#58a6ff',
  '#8b5cf6',
  '#3fb950',
  '#f78166',
  '#39c5cf',
  '#d29922',
  '#bc8cff',
  '#ff7b72',
];
