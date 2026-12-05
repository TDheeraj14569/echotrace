export type ComparisonMode = 'indexed' | 'exhaustive';
export type SimilarityMode = 'hybrid' | 'token' | 'ast';
export type HeaderLanguage = 'c' | 'cpp';
export type JobStatus = 'pending' | 'running' | 'completed' | 'failed' | 'cancelled';
export type ExportFormat = 'json' | 'csv' | 'html' | 'text';

export interface AnalysisConfig {
  k: number;
  window: number;
  threshold: number;
  topN: number;
  threads: number;
  mode: ComparisonMode;
  similarityMode: SimilarityMode;
  weightToken: number;
  weightAst: number;
  normalize: boolean;
  headerLanguage: HeaderLanguage;
}

export interface HealthResponse {
  status: 'ok' | 'degraded';
  service: string;
  version: string;
  supportedExtensions: string[];
  recoveredStaleJobs: number;
  queue: {
    activeCount: number;
    queuedCount: number;
  };
  database: {
    status: 'ok' | 'error';
    jobsCount: number;
  };
  engine: {
    available: boolean;
    binary: string;
    version?: string;
    algorithmVersion?: string;
    schemaVersion?: string;
    parser?: string;
    languages?: string;
    error?: string;
  };
  limits: {
    maxFileSizeBytes: number;
    maxTotalUploadBytes: number;
    maxFilesPerJob: number;
    maxBaselineFiles: number;
    maxConcurrentAnalyses: number;
    analysisTimeoutMs: number;
  };
}

export interface DiagnosticItem {
  message: string;
  line: number;
  column: number;
  offset: number;
  length: number;
}

export interface JobFileSummary {
  fileId: string;
  engineId?: number | null;
  role: 'submission' | 'baseline';
  displayPath: string;
  language: string;
  languageSlug?: string;
  sizeBytes: number;
  sha256: string;
  parseStatus: string | null;
  evidenceStatus: string | null;
  tokens: number | null;
  astSymbols: number | null;
  tokenFingerprints?: number;
  astFingerprints?: number;
  fingerprints: number | null;
  baselineSuppressedToken: number;
  baselineSuppressedAst: number;
  functionsExtracted: number | null;
  hasSyntaxErrors: boolean;
  diagnostics: DiagnosticItem[];
}

export interface MatchedRegion {
  a_offset: number;
  a_length: number;
  a_start_line: number;
  a_start_col: number;
  a_end_line: number;
  a_end_col: number;
  a_token_start: number;
  a_token_end: number;
  a_text: string;
  b_offset: number;
  b_length: number;
  b_start_line: number;
  b_start_col: number;
  b_end_line: number;
  b_end_col: number;
  b_token_start: number;
  b_token_end: number;
  b_text: string;
  matched_tokens: number;
  exact_lexical_match: boolean;
  anchor_count: number;
  evidence_channel?: string;
}

export interface MatchPair {
  rank: number;
  lhs: number;
  rhs: number;
  lhsFileId: string | null;
  rhsFileId: string | null;
  file_a: string;
  file_b: string;
  language: string;
  similarity: number;
  token_similarity: number;
  ast_similarity: number;
  hybrid_similarity: number;
  weighted_similarity: number;
  shared_token_fingerprints: number;
  shared_ast_fingerprints: number;
  shared_fingerprints: number;
  matched_tokens_a: number;
  matched_tokens_b: number;
  coverage_a: number;
  coverage_b: number;
  containment_a?: number;
  containment_b?: number;
  max_containment?: number;
  longest_region_tokens: number;
  region_count: number;
  matched_function_count: number;
  clone_type: string;
  evidence_status: string;
  explanation: string;
  fragments?: MatchedRegion[];
}

export interface FunctionMatch {
  lhs_file: number;
  rhs_file: number;
  lhsFileId: string | null;
  rhsFileId: string | null;
  file_a: string;
  file_b: string;
  func_a: string;
  func_b: string;
  kind: string;
  lhs_start_line: number;
  lhs_end_line: number;
  rhs_start_line: number;
  rhs_end_line: number;
  token_similarity: number;
  ast_similarity: number;
  hybrid_similarity: number;
  clone_type: string;
}

export interface GraphNode {
  id: number;
  fileId: string | null;
  path: string;
  language: string;
  parse_status: string;
  evidence_status: string;
  token_count: number;
  fingerprint_count: number;
  degree: number;
  degree_centrality: number;
  weighted_degree: number;
  normalized_weighted_degree: number;
  component_id: number;
  cluster_id: number;
  isolated: boolean;
}

export interface GraphEdge {
  source: number;
  target: number;
  source_path: string;
  target_path: string;
  similarity: number;
  token_similarity: number;
  ast_similarity: number;
  weighted_similarity: number;
  shared_fingerprints: number;
  region_count: number;
  coverage_a: number;
  coverage_b: number;
  max_containment?: number;
  clone_type: string;
}

export interface GraphCluster {
  cluster_id: number;
  node_count: number;
  edge_count: number;
  avg_similarity: number;
  strongest_similarity: number;
  density: number;
  node_ids: number[];
}

export interface CloneGraph {
  summary: {
    node_count: number;
    edge_count: number;
    component_count: number;
    cluster_count: number;
    isolated_files: number;
    avg_edge_similarity: number;
    strongest_similarity: number;
    modularity: number;
  };
  nodes: GraphNode[];
  edges: GraphEdge[];
  clusters: GraphCluster[];
}

export interface ReportSummary {
  files: number;
  possible_pairs: number;
  same_language_pairs: number;
  candidate_pairs: number;
  evaluated_pairs: number;
  pruned_pairs: number;
  comparisons: number;
  highest_similarity: number;
  average_similarity: number;
  matches_above_threshold: number;
  total_token_fingerprints: number;
  total_ast_fingerprints: number;
  total_fingerprints: number;
  insufficient_evidence_files: number;
  incomplete_parse_files: number;
  baseline_suppressed_token: number;
  baseline_suppressed_ast: number;
  normalization: {
    parens_collapsed: number;
  };
  timings: {
    discovery_ms: number;
    baseline_ms: number;
    parsing_ms: number;
    indexing_ms: number;
    comparison_ms: number;
    fragments_ms: number;
    graph_ms: number;
    total_ms: number;
  };
}

export interface AnalysisResultPayload {
  job: {
    id: string;
    name: string;
    status: JobStatus;
    stage: string;
    config: AnalysisConfig;
    createdAt: string;
    startedAt: string | null;
    completedAt: string | null;
    updatedAt: string;
  };
  metadata: {
    schemaVersion: string;
    tool: string;
    version: string;
    algorithmVersion: string;
    parser: string;
    timestamp: string;
    durationMs: number;
  };
  parameters: Record<string, unknown>;
  baseline: {
    used: boolean;
    file_count: number;
    suppressed_token_fingerprints: number;
    suppressed_ast_fingerprints: number;
    files: Array<{
      path: string;
      language: string;
      parse_status: string;
      token_fingerprints: number;
      ast_fingerprints: number;
    }>;
  };
  summary: ReportSummary;
  warnings: string[];
  files: JobFileSummary[];
  matches: MatchPair[];
  functionMatches: FunctionMatch[];
  graph: CloneGraph;
}

export interface JobStatusResponse {
  jobId: string;
  name: string;
  status: JobStatus;
  stage: string;
  cancelRequested: boolean;
  createdAt: string;
  startedAt: string | null;
  completedAt: string | null;
  updatedAt: string;
  error: string | null;
  filesCount: number;
  baselineCount: number;
  config: AnalysisConfig;
  summary: ReportSummary | null;
}

export interface HistoryJobItem {
  id: string;
  name: string;
  status: JobStatus;
  stage: string;
  filesCount: number;
  baselineCount: number;
  config: AnalysisConfig;
  summary: ReportSummary | null;
  error: string | null;
  createdAt: string;
  startedAt: string | null;
  completedAt: string | null;
  updatedAt: string;
}

export interface FileContentResponse {
  jobId: string;
  fileId: string;
  role: 'submission' | 'baseline';
  displayPath: string;
  language: string;
  sizeBytes: number;
  sha256: string;
  parseStatus: string | null;
  evidenceStatus: string | null;
  diagnostics: DiagnosticItem[];
  content: string;
}

export interface BenchmarkConfigInput {
  files: number;
  lines: number;
  seed: number;
  threshold: number;
  similarityMode: SimilarityMode;
  threads: number;
}

export interface BenchmarkRunRecord {
  id: string;
  createdAt: string;
  config: BenchmarkConfigInput;
  report: {
    tool: string;
    version: string;
    algorithm_version: string;
    environment: string;
    corpus: {
      files: number;
      total_bytes: number;
      total_tokens: number;
      total_ast_symbols: number;
      total_fingerprints: number;
    };
    quality: {
      tp: number;
      fp: number;
      tn: number;
      fn: number;
      precision: number;
      recall: number;
      f1: number;
    };
    by_category: Array<{
      category: string;
      total_pairs: number;
      detected: number;
      detection_rate: number;
      avg_similarity: number;
    }>;
    by_language: Array<{
      language: string;
      file_count: number;
      tp: number;
      fp: number;
      tn: number;
      fn: number;
      precision: number;
      recall: number;
      f1: number;
    }>;
    performance: Array<{
      label: string;
      mode: string;
      threads: number;
      possible_pairs: number;
      same_language_pairs: number;
      candidate_pairs: number;
      evaluated_pairs: number;
      pruned_pairs: number;
      timings: {
        indexing_ms: number;
        comparison_ms: number;
        fragments_ms: number;
        graph_ms: number;
        total_ms: number;
      };
    }>;
  };
}
