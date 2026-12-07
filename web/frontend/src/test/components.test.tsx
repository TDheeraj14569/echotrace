import { fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { App } from '../App';
import { RelationshipGraph } from '../components/RelationshipGraph';
import { SimilarityMatrix } from '../components/SimilarityMatrix';
import { SourceCompare } from '../components/SourceCompare';
import { HistoryPage } from '../pages/HistoryPage';
import { ResultsPage } from '../pages/ResultsPage';
import { WorkspacePage } from '../pages/WorkspacePage';
import { metricAccuracyClass } from '../utils/format';
import type {
  AnalysisResultPayload,
  CloneGraph,
  JobFileSummary,
  MatchPair,
} from '../types/api';

function buildFixture() {
  const lhsText = '\uFEFF// 🚀 header\nint add_vals(int x, int y) {\n  return x + y;\n}\nint second_fn(int z) { return z * 2; }';
  const rhsText = '// café α note\nint sum_pair(int a, int b) {\n  return a + b;\n}\nint helper_fn(int k) { return k * 2; }';

  const encoder = new TextEncoder();
  const frag1A = 'int add_vals(int x, int y) {\n  return x + y;\n}';
  const frag1B = 'int sum_pair(int a, int b) {\n  return a + b;\n}';
  const frag2A = 'int second_fn(int z) { return z * 2; }';
  const frag2B = 'int helper_fn(int k) { return k * 2; }';

  const offsetOfBytes = (full: string, sub: string) => {
    const idx = full.indexOf(sub);
    return {
      offset: encoder.encode(full.slice(0, idx)).length,
      length: encoder.encode(sub).length,
    };
  };

  const f1a = offsetOfBytes(lhsText, frag1A);
  const f1b = offsetOfBytes(rhsText, frag1B);
  const f2a = offsetOfBytes(lhsText, frag2A);
  const f2b = offsetOfBytes(rhsText, frag2B);

  const files: JobFileSummary[] = [
    {
      fileId: 'f_a',
      engineId: 0,
      role: 'submission',
      displayPath: 'alice/main.cpp',
      language: 'C++',
      sizeBytes: encoder.encode(lhsText).length,
      sha256: '111',
      parseStatus: 'complete',
      evidenceStatus: 'sufficient',
      tokens: 30,
      astSymbols: 24,
      fingerprints: 15,
      baselineSuppressedToken: 0,
      baselineSuppressedAst: 0,
      functionsExtracted: 2,
      hasSyntaxErrors: false,
      diagnostics: [],
    },
    {
      fileId: 'f_b',
      engineId: 1,
      role: 'submission',
      displayPath: 'bob/main.cpp',
      language: 'C++',
      sizeBytes: encoder.encode(rhsText).length,
      sha256: '222',
      parseStatus: 'complete',
      evidenceStatus: 'sufficient',
      tokens: 30,
      astSymbols: 24,
      fingerprints: 15,
      baselineSuppressedToken: 0,
      baselineSuppressedAst: 0,
      functionsExtracted: 2,
      hasSyntaxErrors: false,
      diagnostics: [],
    },
    {
      fileId: 'f_py',
      engineId: 2,
      role: 'submission',
      displayPath: 'carol/app.py',
      language: 'Python',
      sizeBytes: 40,
      sha256: '333',
      parseStatus: 'complete',
      evidenceStatus: 'sufficient',
      tokens: 18,
      astSymbols: 16,
      fingerprints: 8,
      baselineSuppressedToken: 0,
      baselineSuppressedAst: 0,
      functionsExtracted: 1,
      hasSyntaxErrors: false,
      diagnostics: [],
    },
    {
      fileId: 'f_tiny',
      engineId: 3,
      role: 'submission',
      displayPath: 'dave/tiny.cpp',
      language: 'C++',
      sizeBytes: 10,
      sha256: '444',
      parseStatus: 'complete',
      evidenceStatus: 'insufficient_evidence',
      tokens: 2,
      astSymbols: 2,
      fingerprints: 1,
      baselineSuppressedToken: 0,
      baselineSuppressedAst: 0,
      functionsExtracted: 0,
      hasSyntaxErrors: false,
      diagnostics: [],
    },
  ];

  const match: MatchPair = {
    rank: 1,
    lhs: 0,
    rhs: 1,
    lhsFileId: 'f_a',
    rhsFileId: 'f_b',
    file_a: 'alice/main.cpp',
    file_b: 'bob/main.cpp',
    language: 'C++',
    similarity: 88.4,
    token_similarity: 85.2,
    ast_similarity: 91.6,
    hybrid_similarity: 88.4,
    weighted_similarity: 89.0,
    shared_token_fingerprints: 11,
    shared_ast_fingerprints: 10,
    shared_fingerprints: 21,
    matched_tokens_a: 25,
    matched_tokens_b: 25,
    coverage_a: 83.3,
    coverage_b: 83.3,
    longest_region_tokens: 14,
    region_count: 2,
    matched_function_count: 1,
    clone_type: 'Type 2',
    evidence_status: 'sufficient',
    explanation: 'High normalized token and AST overlap across 2 reconstructed regions.',
    fragments: [
      {
        a_offset: f1a.offset,
        a_length: f1a.length,
        a_start_line: 2,
        a_start_col: 1,
        a_end_line: 4,
        a_end_col: 2,
        a_token_start: 0,
        a_token_end: 14,
        a_text: frag1A,
        b_offset: f1b.offset,
        b_length: f1b.length,
        b_start_line: 2,
        b_start_col: 1,
        b_end_line: 4,
        b_end_col: 2,
        b_token_start: 0,
        b_token_end: 14,
        b_text: frag1B,
        matched_tokens: 14,
        exact_lexical_match: false,
        anchor_count: 4,
      },
      {
        a_offset: f2a.offset,
        a_length: f2a.length,
        a_start_line: 5,
        a_start_col: 1,
        a_end_line: 5,
        a_end_col: 38,
        a_token_start: 14,
        a_token_end: 25,
        a_text: frag2A,
        b_offset: f2b.offset,
        b_length: f2b.length,
        b_start_line: 5,
        b_start_col: 1,
        b_end_line: 5,
        b_end_col: 38,
        b_token_start: 14,
        b_token_end: 25,
        b_text: frag2B,
        matched_tokens: 11,
        exact_lexical_match: false,
        anchor_count: 3,
      },
    ],
  };

  const graph: CloneGraph = {
    summary: {
      node_count: 4,
      edge_count: 1,
      component_count: 3,
      cluster_count: 3,
      isolated_files: 2,
      avg_edge_similarity: 88.4,
      strongest_similarity: 88.4,
      modularity: 0.42,
    },
    nodes: [
      {
        id: 0,
        fileId: 'f_a',
        path: 'alice/main.cpp',
        language: 'C++',
        parse_status: 'complete',
        evidence_status: 'sufficient',
        token_count: 30,
        fingerprint_count: 15,
        degree: 1,
        degree_centrality: 0.333,
        weighted_degree: 88.4,
        normalized_weighted_degree: 0.295,
        component_id: 0,
        cluster_id: 0,
        isolated: false,
      },
      {
        id: 1,
        fileId: 'f_b',
        path: 'bob/main.cpp',
        language: 'C++',
        parse_status: 'complete',
        evidence_status: 'sufficient',
        token_count: 30,
        fingerprint_count: 15,
        degree: 1,
        degree_centrality: 0.333,
        weighted_degree: 88.4,
        normalized_weighted_degree: 0.295,
        component_id: 0,
        cluster_id: 0,
        isolated: false,
      },
      {
        id: 2,
        fileId: 'f_py',
        path: 'carol/app.py',
        language: 'Python',
        parse_status: 'complete',
        evidence_status: 'sufficient',
        token_count: 18,
        fingerprint_count: 8,
        degree: 0,
        degree_centrality: 0,
        weighted_degree: 0,
        normalized_weighted_degree: 0,
        component_id: 1,
        cluster_id: 1,
        isolated: true,
      },
      {
        id: 3,
        fileId: 'f_tiny',
        path: 'dave/tiny.cpp',
        language: 'C++',
        parse_status: 'complete',
        evidence_status: 'insufficient_evidence',
        token_count: 2,
        fingerprint_count: 1,
        degree: 0,
        degree_centrality: 0,
        weighted_degree: 0,
        normalized_weighted_degree: 0,
        component_id: 2,
        cluster_id: 2,
        isolated: true,
      },
    ],
    edges: [
      {
        source: 0,
        target: 1,
        source_path: 'alice/main.cpp',
        target_path: 'bob/main.cpp',
        similarity: 88.4,
        token_similarity: 85.2,
        ast_similarity: 91.6,
        weighted_similarity: 89.0,
        shared_fingerprints: 21,
        region_count: 2,
        coverage_a: 83.3,
        coverage_b: 83.3,
        clone_type: 'Type 2',
      },
    ],
    clusters: [
      {
        cluster_id: 0,
        node_count: 2,
        edge_count: 1,
        avg_similarity: 88.4,
        strongest_similarity: 88.4,
        density: 1.0,
        node_ids: [0, 1],
      },
    ],
  };

  return { lhsText, rhsText, files, match, graph, frag2A };
}

afterEach(() => {
  vi.restoreAllMocks();
});

describe('EchoTrace Frontend Components', () => {
  it('WorkspacePage validates extensions, stages submission & baseline files, and starts job', async () => {
    const fetchMock = vi.fn(async (url: string) => {
      if (url.endsWith('/api/upload')) {
        return new Response(
          JSON.stringify({
            jobId: '11111111-1111-4111-8111-111111111111',
            name: 'Lab 1',
            status: 'pending',
            filesCount: 1,
            baselineCount: 1,
          }),
          { status: 201 }
        );
      }
      if (url.includes('/start')) {
        return new Response(
          JSON.stringify({
            jobId: '11111111-1111-4111-8111-111111111111',
            status: 'pending',
            stage: 'queued',
          }),
          { status: 202 }
        );
      }
      throw new Error(`Unexpected fetch: ${url}`);
    });
    vi.stubGlobal('fetch', fetchMock);

    const onStarted = vi.fn();
    render(<WorkspacePage onJobStarted={onStarted} />);

    const subInput = screen.getByLabelText('Select submission files');
    fireEvent.change(subInput, {
      target: {
        files: [
          new File(['int main(){return 0;}'], 'solution.cpp', { type: 'text/plain' }),
          new File(['ignored'], 'notes.pdf', { type: 'application/pdf' }),
        ],
      },
    });

    expect(screen.getByText('solution.cpp')).toBeInTheDocument();
    expect(screen.getByRole('status')).toHaveTextContent('notes.pdf');

    const baseInput = screen.getByLabelText('Select baseline files');
    fireEvent.change(baseInput, {
      target: {
        files: [new File(['void helper(){}'], 'starter.cpp', { type: 'text/plain' })],
      },
    });
    expect(screen.getByText('starter.cpp')).toBeInTheDocument();

    fireEvent.click(screen.getByRole('button', { name: /Start Analysis/i }));
    await waitFor(() => {
      expect(onStarted).toHaveBeenCalledWith('11111111-1111-4111-8111-111111111111');
    });
  });

  it('SimilarityMatrix displays all files, cross-lang N/A, insufficient evidence, and cell click', () => {
    const { files, match } = buildFixture();
    const onSelect = vi.fn();
    render(<SimilarityMatrix files={files} matches={[match]} onSelectMatch={onSelect} />);

    expect(screen.getAllByText('alice/main.cpp').length).toBeGreaterThanOrEqual(2);
    expect(screen.getAllByText('carol/app.py').length).toBeGreaterThanOrEqual(2);
    expect(screen.getAllByText('dave/tiny.cpp').length).toBeGreaterThanOrEqual(2);
    expect(screen.getAllByText('N/A').length).toBeGreaterThan(0);
    expect(screen.getAllByText('Low ev.').length).toBeGreaterThan(0);

    const scoreBtn = screen.getAllByRole('button', { name: '88.4%' })[0];
    fireEvent.click(scoreBtn);
    expect(onSelect).toHaveBeenCalledWith(match);
  });

  it('SourceCompare renders accurate UTF-8 BOM/emoji highlights and navigates regions', async () => {
    const { lhsText, rhsText, files, match, frag2A } = buildFixture();

    vi.stubGlobal(
      'fetch',
      vi.fn(async (url: string) => {
        if (url.endsWith('/files/f_a')) {
          return new Response(
            JSON.stringify({
              jobId: 'job-1',
              fileId: 'f_a',
              role: 'submission',
              displayPath: 'alice/main.cpp',
              language: 'C++',
              sizeBytes: 100,
              sha256: '111',
              parseStatus: 'complete',
              evidenceStatus: 'sufficient',
              diagnostics: [],
              content: lhsText,
            }),
            { status: 200 }
          );
        }
        return new Response(
          JSON.stringify({
            jobId: 'job-1',
            fileId: 'f_b',
            role: 'submission',
            displayPath: 'bob/main.cpp',
            language: 'C++',
            sizeBytes: 100,
            sha256: '222',
            parseStatus: 'complete',
            evidenceStatus: 'sufficient',
            diagnostics: [],
            content: rhsText,
          }),
          { status: 200 }
        );
      })
    );

    render(
      <SourceCompare
        jobId="job-1"
        match={match}
        files={files}
        functionMatches={[]}
        onBack={() => {}}
      />
    );

    await waitFor(() => {
      expect(screen.getByTestId('compare-pane-left')).toBeInTheDocument();
    });

    const leftPane = screen.getByTestId('compare-pane-left');
    const activeMarksBefore = leftPane.querySelectorAll('mark[data-active-region="true"]');
    expect(activeMarksBefore.length).toBeGreaterThan(0);
    expect(screen.getByText(/Matched Regions \(1 of 2\)/)).toBeInTheDocument();

    // Advance to region #2 (`int second_fn...`) and verify UTF-8 byte offset alignment held
    fireEvent.click(screen.getByRole('button', { name: /Next Region/i }));
    expect(screen.getByText(/Matched Regions \(2 of 2\)/)).toBeInTheDocument();
    const activeAfter = Array.from(
      leftPane.querySelectorAll('mark[data-active-region="true"]')
    )
      .map((el) => el.textContent)
      .join('');
    expect(activeAfter).toBe(frag2A);
  });

  it('RelationshipGraph shows clusters, node centrality table, and threshold filtering', () => {
    const { graph, match } = buildFixture();
    render(
      <RelationshipGraph graph={graph} matches={[match]} onSelectMatch={() => {}} />
    );

    expect(screen.getAllByText(/Cluster #0/i).length).toBeGreaterThanOrEqual(2);
    expect(screen.getByText('alice/main.cpp')).toBeInTheDocument();
    expect(screen.getByText('carol/app.py')).toBeInTheDocument();
  });

  it('ResultsPage handles live cancellation and completed dashboard inspection', async () => {
    const { files, match, graph } = buildFixture();
    const fullPayload: AnalysisResultPayload = {
      job: {
        id: '22222222-2222-4222-8222-222222222222',
        name: 'Course Audit',
        status: 'completed',
        stage: 'done',
        config: {
          k: 5,
          window: 4,
          threshold: 0,
          topN: 0,
          threads: 0,
          mode: 'indexed',
          similarityMode: 'hybrid',
          weightToken: 0.5,
          weightAst: 0.5,
          normalize: true,
          headerLanguage: 'c',
        },
        createdAt: '2026-12-01T10:00:00Z',
        startedAt: '2026-12-01T10:00:01Z',
        completedAt: '2026-12-01T10:00:02Z',
        updatedAt: '2026-12-01T10:00:02Z',
      },
      metadata: {
        schemaVersion: '2.0.0',
        tool: 'EchoTrace',
        version: '2.0.0',
        algorithmVersion: '2.0.0-winnow64-tsast',
        parser: 'tree-sitter 0.27.2',
        timestamp: '2026-12-01T10:00:02Z',
        durationMs: 12.4,
      },
      parameters: {},
      baseline: {
        used: false,
        file_count: 0,
        suppressed_token_fingerprints: 0,
        suppressed_ast_fingerprints: 0,
        files: [],
      },
      summary: {
        files: 4,
        possible_pairs: 6,
        same_language_pairs: 3,
        candidate_pairs: 1,
        evaluated_pairs: 1,
        pruned_pairs: 2,
        comparisons: 1,
        highest_similarity: 88.4,
        average_similarity: 88.4,
        matches_above_threshold: 1,
        total_token_fingerprints: 39,
        total_ast_fingerprints: 30,
        total_fingerprints: 69,
        insufficient_evidence_files: 1,
        incomplete_parse_files: 0,
        baseline_suppressed_token: 0,
        baseline_suppressed_ast: 0,
        normalization: { parens_collapsed: 0 },
        timings: {
          discovery_ms: 0.5,
          baseline_ms: 0,
          parsing_ms: 4.1,
          indexing_ms: 0.8,
          comparison_ms: 1.2,
          fragments_ms: 2.0,
          graph_ms: 0.9,
          total_ms: 12.4,
        },
      },
      warnings: ["insufficient evidence in 'dave/tiny.cpp'"],
      files,
      matches: [match],
      functionMatches: [],
      graph,
    };

    vi.stubGlobal(
      'fetch',
      vi.fn(async (url: string) => {
        if (url.endsWith('/status')) {
          return new Response(
            JSON.stringify({
              jobId: fullPayload.job.id,
              name: fullPayload.job.name,
              status: 'completed',
              stage: 'done',
              cancelRequested: false,
              createdAt: fullPayload.job.createdAt,
              startedAt: fullPayload.job.startedAt,
              completedAt: fullPayload.job.completedAt,
              updatedAt: fullPayload.job.updatedAt,
              error: null,
              filesCount: 4,
              baselineCount: 0,
              config: fullPayload.job.config,
              summary: fullPayload.summary,
            }),
            { status: 200 }
          );
        }
        return new Response(JSON.stringify(fullPayload), { status: 200 });
      })
    );

    render(
      <ResultsPage
        jobId={fullPayload.job.id}
        onOpenHistory={() => {}}
        onDeleted={() => {}}
      />
    );

    await waitFor(() => {
      expect(screen.getByText('Course Audit')).toBeInTheDocument();
    });
    expect(screen.getByText(/do not establish copying direction or authorship/i)).toBeInTheDocument();
    expect(screen.getAllByText('88.40%').length).toBeGreaterThanOrEqual(2);
    expect(screen.getByRole('button', { name: /Export HTML/i })).toBeInTheDocument();
  });

  it('ResultsPage allows cancelling an active running job', async () => {
    const fetchMock = vi.fn(async (url: string) => {
      if (url.endsWith('/cancel')) {
        return new Response(
          JSON.stringify({ jobId: '33333333-3333-4333-8333-333333333333', status: 'cancelled' }),
          { status: 200 }
        );
      }
      if (url.endsWith('/status')) {
        const cancelled = fetchMock.mock.calls.some(([u]) => String(u).endsWith('/cancel'));
        return new Response(
          JSON.stringify({
            jobId: '33333333-3333-4333-8333-333333333333',
            name: 'Long Run',
            status: cancelled ? 'cancelled' : 'running',
            stage: cancelled ? 'cancelled' : 'parsing_and_comparing',
            cancelRequested: cancelled,
            createdAt: '2026-12-01T10:00:00Z',
            startedAt: '2026-12-01T10:00:01Z',
            completedAt: cancelled ? '2026-12-01T10:00:02Z' : null,
            updatedAt: '2026-12-01T10:00:02Z',
            error: cancelled ? 'Cancelled by user request' : null,
            filesCount: 10,
            baselineCount: 0,
            config: {
              k: 5,
              window: 4,
              threshold: 0,
              topN: 0,
              threads: 0,
              mode: 'indexed',
              similarityMode: 'hybrid',
              weightToken: 0.5,
              weightAst: 0.5,
              normalize: true,
              headerLanguage: 'c',
            },
            summary: null,
          }),
          { status: 200 }
        );
      }
      return new Response('{}', { status: 404 });
    });
    vi.stubGlobal('fetch', fetchMock);

    render(
      <ResultsPage
        jobId="33333333-3333-4333-8333-333333333333"
        onOpenHistory={() => {}}
        onDeleted={() => {}}
      />
    );

    const cancelBtn = await screen.findByRole('button', { name: /Cancel Analysis/i });
    fireEvent.click(cancelBtn);
    await waitFor(() => {
      expect(screen.getByText(/Job cancelled:/i)).toBeInTheDocument();
    });
  });

  it('App toggles dark/light themes cleanly', async () => {
    vi.stubGlobal(
      'fetch',
      vi.fn(async () =>
        new Response(
          JSON.stringify({
            status: 'ok',
            service: 'echotrace-backend',
            version: '2.0.0',
            supportedExtensions: ['.cpp'],
            recoveredStaleJobs: 0,
            queue: { activeCount: 0, queuedCount: 0 },
            database: { status: 'ok', jobsCount: 0 },
            engine: { available: true, binary: 'echotrace', version: '2.0.0' },
            limits: {
              maxFileSizeBytes: 1000,
              maxTotalUploadBytes: 10000,
              maxFilesPerJob: 500,
              maxBaselineFiles: 50,
              maxConcurrentAnalyses: 2,
              analysisTimeoutMs: 60000,
            },
          }),
          { status: 200 }
        )
      )
    );

    render(<App />);
    expect(await screen.findByText(/Engine Ready/i)).toBeInTheDocument();
    const toggleBtn = screen.getByRole('button', { name: /Switch to light theme/i });
    fireEvent.click(toggleBtn);
    expect(document.documentElement.getAttribute('data-theme')).toBe('light');
  });

  it('SimilarityMatrix handles empty lists, pagination at 21 files, diagonal evidence, and pruned indicators', () => {
    const { rerender } = render(
      <SimilarityMatrix files={[]} matches={[]} onSelectMatch={() => {}} />
    );
    expect(screen.getByText(/No submission files found/i)).toBeInTheDocument();

    const makeFile = (idx: number, low = false): JobFileSummary => ({
      fileId: `f_${idx}`,
      engineId: idx,
      role: 'submission',
      displayPath: `file_${String(idx).padStart(2, '0')}.cpp`,
      language: 'C++',
      sizeBytes: 50,
      sha256: `h_${idx}`,
      parseStatus: 'complete',
      evidenceStatus: low ? 'insufficient_evidence' : 'sufficient',
      tokens: low ? 1 : 20,
      astSymbols: low ? 1 : 18,
      fingerprints: low ? 0 : 12,
      baselineSuppressedToken: 0,
      baselineSuppressedAst: 0,
      functionsExtracted: 1,
      hasSyntaxErrors: false,
      diagnostics: [],
    });

    const files21 = Array.from({ length: 21 }, (_, idx) => makeFile(idx, idx === 0));
    rerender(
      <SimilarityMatrix
        files={files21}
        matches={[]}
        onSelectMatch={() => {}}
        threshold={0}
        mode="indexed"
        prunedPairs={5}
      />
    );
    expect(screen.getByText('R 1/2')).toBeInTheDocument();
    expect(screen.getAllByText('—').length).toBeGreaterThanOrEqual(1);
    expect(screen.getAllByText('Pruned').length).toBeGreaterThan(0);

    fireEvent.click(screen.getByRole('button', { name: 'Next Rows' }));
    expect(screen.getByText('R 2/2')).toBeInTheDocument();
    expect(screen.getByText('file_20.cpp')).toBeInTheDocument();
  });

  it('WorkspacePage preserves duplicate filenames across multiple drops and retries start without re-uploading', async () => {
    const fetchMock = vi.fn(async (url: string) => {
      if (url.endsWith('/api/upload')) {
        return new Response(
          JSON.stringify({
            jobId: '44444444-4444-4444-8444-444444444444',
            name: 'Retry Job',
            status: 'pending',
            filesCount: 2,
            baselineCount: 0,
          }),
          { status: 201 }
        );
      }
      if (url.includes('/start')) {
        const startCalls = fetchMock.mock.calls.filter(([u]) => String(u).includes('/start')).length;
        if (startCalls === 1) {
          return new Response(JSON.stringify({ error: 'Queue temporarily busy' }), { status: 503 });
        }
        return new Response(
          JSON.stringify({
            jobId: '44444444-4444-4444-8444-444444444444',
            status: 'pending',
            stage: 'queued',
          }),
          { status: 202 }
        );
      }
      throw new Error(`Unexpected URL: ${url}`);
    });
    vi.stubGlobal('fetch', fetchMock);

    const onStarted = vi.fn();
    render(<WorkspacePage onJobStarted={onStarted} />);

    const subInput = screen.getByLabelText('Select submission files');
    fireEvent.change(subInput, {
      target: { files: [new File(['int a(){return 1;}'], 'dup.cpp', { type: 'text/plain' })] },
    });
    fireEvent.change(subInput, {
      target: { files: [new File(['int b(){return 2;}'], 'dup.cpp', { type: 'text/plain' })] },
    });

    expect(screen.getByText('dup.cpp')).toBeInTheDocument();
    expect(screen.getByText('dup (2).cpp')).toBeInTheDocument();

    fireEvent.click(screen.getByRole('button', { name: /Start Analysis/i }));
    const retryBtn = await screen.findByRole('button', { name: /Retry Start Analysis/i });
    expect(screen.getByRole('alert')).toHaveTextContent(/44444444-4444-4444-8444-444444444444/);

    fireEvent.click(retryBtn);
    await waitFor(() => {
      expect(onStarted).toHaveBeenCalledWith('44444444-4444-4444-8444-444444444444');
    });
    expect(fetchMock.mock.calls.filter(([u]) => String(u).endsWith('/api/upload')).length).toBe(1);
    expect(fetchMock.mock.calls.filter(([u]) => String(u).includes('/start')).length).toBe(2);
  });

  it('RelationshipGraph enforces strict intra-cluster edges and metricAccuracyClass reverses clone severity colors', () => {
    const graph2: CloneGraph = {
      summary: {
        node_count: 3,
        edge_count: 2,
        component_count: 1,
        cluster_count: 2,
        isolated_files: 0,
        avg_edge_similarity: 60,
        strongest_similarity: 90,
        modularity: 0.4,
      },
      nodes: [
        { id: 0, fileId: '0', path: 'a.cpp', language: 'C++', parse_status: 'complete', evidence_status: 'sufficient', token_count: 20, fingerprint_count: 10, degree: 2, degree_centrality: 1, weighted_degree: 100, normalized_weighted_degree: 1, component_id: 0, cluster_id: 0, isolated: false },
        { id: 1, fileId: '1', path: 'b.cpp', language: 'C++', parse_status: 'complete', evidence_status: 'sufficient', token_count: 20, fingerprint_count: 10, degree: 1, degree_centrality: 0.5, weighted_degree: 90, normalized_weighted_degree: 0.9, component_id: 0, cluster_id: 0, isolated: false },
        { id: 2, fileId: '2', path: 'c.cpp', language: 'C++', parse_status: 'complete', evidence_status: 'sufficient', token_count: 20, fingerprint_count: 10, degree: 1, degree_centrality: 0.5, weighted_degree: 30, normalized_weighted_degree: 0.3, component_id: 0, cluster_id: 1, isolated: false },
      ],
      edges: [
        { source: 0, target: 1, source_path: 'a.cpp', target_path: 'b.cpp', similarity: 90, token_similarity: 90, ast_similarity: 90, weighted_similarity: 90, shared_fingerprints: 10, region_count: 1, coverage_a: 90, coverage_b: 90, clone_type: 'Type 2' },
        { source: 0, target: 2, source_path: 'a.cpp', target_path: 'c.cpp', similarity: 30, token_similarity: 30, ast_similarity: 30, weighted_similarity: 30, shared_fingerprints: 2, region_count: 1, coverage_a: 30, coverage_b: 30, clone_type: 'Type 3' },
      ],
      clusters: [
        { cluster_id: 0, node_count: 2, edge_count: 1, avg_similarity: 90, strongest_similarity: 90, density: 1, node_ids: [0, 1] },
        { cluster_id: 1, node_count: 1, edge_count: 0, avg_similarity: 0, strongest_similarity: 0, density: 0, node_ids: [2] },
      ],
    };

    render(<RelationshipGraph graph={graph2} matches={[]} onSelectMatch={() => {}} theme="light" />);
    const clusterSelect = screen.getByLabelText(/Filter by cluster/i);
    fireEvent.change(clusterSelect, { target: { value: '0' } });
    // c.cpp belongs to cluster 1 -> must NOT appear in filtered cluster 0, and inter-cluster edge (0,2) must be dropped!
    expect(screen.queryByText('c.cpp')).not.toBeInTheDocument();
    expect(screen.getByText(/Edges shown: 1/i)).toBeInTheDocument();

    expect(metricAccuracyClass(95)).toBe('pct-low');
    expect(metricAccuracyClass(65)).toBe('pct-mid');
    expect(metricAccuracyClass(35)).toBe('pct-high');
  });

  it('HistoryPage uses server-side pagination/status filter and catches export errors cleanly', async () => {
    const fetchMock = vi.fn(async (url: string) => {
      if (url.includes('/export')) {
        return new Response(JSON.stringify({ error: 'Export unavailable' }), { status: 500 });
      }
      return new Response(
        JSON.stringify({
          total: 25,
          items: [
            {
              id: '55555555-5555-4555-8555-555555555555',
              name: 'Server Paged Job',
              status: 'completed',
              stage: 'done',
              filesCount: 4,
              baselineCount: 0,
              config: { k: 5, window: 4, threshold: 0, topN: 0, threads: 0, mode: 'indexed', similarityMode: 'hybrid', weightToken: 0.5, weightAst: 0.5, normalize: true, headerLanguage: 'c' },
              summary: { highest_similarity: 85, matches_above_threshold: 2 },
              error: null,
              createdAt: '2026-12-01T10:00:00Z',
              startedAt: '2026-12-01T10:00:01Z',
              completedAt: '2026-12-01T10:00:02Z',
              updatedAt: '2026-12-01T10:00:02Z',
            },
          ],
        }),
        { status: 200 }
      );
    });
    vi.stubGlobal('fetch', fetchMock);

    render(<HistoryPage onOpenJob={() => {}} />);
    expect(await screen.findByText('Server Paged Job')).toBeInTheDocument();
    expect(screen.getByText('Page 1 / 2')).toBeInTheDocument();

    fireEvent.click(screen.getByRole('button', { name: 'JSON' }));
    await waitFor(() => {
      expect(screen.getByText(/Export unavailable/i)).toBeInTheDocument();
    });
  });

  it('HistoryPage clamps page after deleting last row on page 2, guards stale refresh races, and supports starting uploaded jobs', async () => {
    let callNum = 0;
    const slowHolder: { resolve: ((r: Response) => void) | null } = { resolve: null };
    const requestedUrls: string[] = [];

    const makeItem = (id: string, name: string, status = 'completed', stage = 'done') => ({
      id,
      name,
      status,
      stage,
      filesCount: 2,
      baselineCount: 0,
      config: { k: 5, window: 4, threshold: 0, topN: 0, threads: 0, mode: 'indexed', similarityMode: 'hybrid', weightToken: 0.5, weightAst: 0.5, normalize: true, headerLanguage: 'c' },
      summary: status === 'completed' ? { highest_similarity: 80, matches_above_threshold: 1 } : null,
      error: null,
      createdAt: '2026-12-01T10:00:00Z',
      startedAt: null,
      completedAt: null,
      updatedAt: '2026-12-01T10:00:00Z',
    });

    const fetchMock = vi.fn(async (url: string, init?: RequestInit) => {
      requestedUrls.push(`${init?.method || 'GET'} ${url}`);
      if (init?.method === 'DELETE') {
        return new Response(JSON.stringify({ deleted: true }), { status: 200 });
      }
      if (url.includes('/start')) {
        return new Response(JSON.stringify({ status: 'pending', stage: 'queued' }), { status: 202 });
      }
      callNum += 1;
      if (callNum === 1) {
        return new Response(JSON.stringify({ total: 21, items: [makeItem('id-1', 'Page1 Uploaded', 'pending', 'uploaded')] }), { status: 200 });
      }
      if (callNum === 2) {
        return new Response(JSON.stringify({ total: 21, items: [makeItem('id-21', 'Page2 Lone Job')] }), { status: 200 });
      }
      if (callNum === 3) {
        return new Promise<Response>((resolve) => {
          slowHolder.resolve = resolve;
        });
      }
      return new Response(JSON.stringify({ total: 20, items: [makeItem('id-fresh', 'Fresh Page1 Job')] }), { status: 200 });
    });
    vi.stubGlobal('fetch', fetchMock);

    const onOpenJob = vi.fn();
    const onJobDeleted = vi.fn();
    render(<HistoryPage onOpenJob={onOpenJob} onJobDeleted={onJobDeleted} />);
    expect(await screen.findByText('Page1 Uploaded')).toBeInTheDocument();

    // Start uploaded pending job right from History
    fireEvent.click(screen.getByRole('button', { name: /Start/i }));
    await waitFor(() => expect(onOpenJob).toHaveBeenCalledWith('id-1'));

    // Move to page 2 and delete the lone item -> must clamp back to Page 1 (offset=0)
    fireEvent.click(screen.getByRole('button', { name: 'Next' }));
    expect(await screen.findByText('Page2 Lone Job')).toBeInTheDocument();

    fireEvent.click(screen.getByLabelText('Delete job Page2 Lone Job'));
    await waitFor(() => expect(onJobDeleted).toHaveBeenCalledWith('id-21'));
    // First refresh triggers slow request (#3), immediately trigger manual Refresh (#4) to test stale response rejection
    await waitFor(() => expect(requestedUrls.some((u) => u.includes('offset=0')) && callNum >= 3).toBe(true));
    fireEvent.click(screen.getByRole('button', { name: /Refresh/i }));

    expect(await screen.findByText('Fresh Page1 Job')).toBeInTheDocument();
    // Resolve stale #3 response AFTER #4 -> must NOT overwrite 'Fresh Page1 Job'!
    slowHolder.resolve?.(new Response(JSON.stringify({ total: 99, items: [makeItem('id-stale', 'Stale Phantom Job')] }), { status: 200 }));
    await new Promise((r) => setTimeout(r, 20));
    expect(screen.getByText('Fresh Page1 Job')).toBeInTheDocument();
    expect(screen.queryByText('Stale Phantom Job')).not.toBeInTheDocument();
  });

  it('WorkspacePage deletes orphaned pendingJobId on clear, Matrix opens topN-omitted graph edges, and SourceCompare labels AST evidence', async () => {
    const fetchMock = vi.fn(async (url: string, init?: RequestInit) => {
      if (url.endsWith('/api/upload')) {
        return new Response(JSON.stringify({ jobId: '99999999-9999-4999-8999-999999999999', name: 'T', status: 'pending', filesCount: 1, baselineCount: 0 }), { status: 201 });
      }
      if (url.includes('/start')) {
        return new Response(JSON.stringify({ error: 'Queue full' }), { status: 503 });
      }
      if (init?.method === 'DELETE') {
        return new Response(JSON.stringify({ deleted: true }), { status: 200 });
      }
      if (url.includes('/files/')) {
        return new Response(JSON.stringify({ jobId: 'j1', fileId: 'f1', role: 'submission', displayPath: 'a.cpp', language: 'C++', sizeBytes: 20, sha256: 'abc', parseStatus: 'complete', evidenceStatus: 'sufficient', diagnostics: [], content: 'int a(){return 1;}' }), { status: 200 });
      }
      return new Response('{}', { status: 200 });
    });
    vi.stubGlobal('fetch', fetchMock);

    render(<WorkspacePage onJobStarted={() => {}} />);
    fireEvent.change(screen.getByLabelText('Select submission files'), {
      target: { files: [new File(['int a(){return 1;}'], 'a.cpp', { type: 'text/plain' })] },
    });
    fireEvent.click(screen.getByRole('button', { name: /Start Analysis/i }));
    await waitFor(() => expect(screen.getByRole('alert')).toHaveTextContent(/Queue full/i));

    fireEvent.click(screen.getByRole('button', { name: /Clear/i }));
    await waitFor(() => {
      expect(fetchMock.mock.calls.some(([u, opts]) => String(u).includes('/api/results/99999999-9999-4999-8999-999999999999') && opts?.method === 'DELETE')).toBe(true);
    });

    // SimilarityMatrix renders graph edge cell even when omitted from matches (topN = 1)
    const onSelectEdgePair = vi.fn();
    const { files } = buildFixture();
    render(
      <SimilarityMatrix
        files={files.slice(0, 2)}
        matches={[]}
        graphEdges={[
          {
            source: 0,
            target: 1,
            source_path: 'alice/main.cpp',
            target_path: 'bob/main.cpp',
            similarity: 77.5,
            token_similarity: 75,
            ast_similarity: 80,
            weighted_similarity: 77.5,
            shared_fingerprints: 10,
            region_count: 1,
            coverage_a: 70,
            coverage_b: 70,
            clone_type: 'Type 2',
          },
        ]}
        topN={1}
        onSelectMatch={() => {}}
        onSelectEdgePair={onSelectEdgePair}
      />
    );
    const edgeButtons = screen.getAllByRole('button', { name: '77.5%' });
    fireEvent.click(edgeButtons[0]);
    expect(onSelectEdgePair).toHaveBeenCalledTimes(1);

    // SourceCompare displays AST symbols instead of tokens when region evidence_channel === 'ast'
    const fx = buildFixture();
    const astMatch: MatchPair = {
      ...fx.match,
      longest_region_tokens: 9,
      fragments: [{ ...fx.match.fragments![0], matched_tokens: 9, evidence_channel: 'ast' }],
    };
    render(
      <SourceCompare
        jobId="j-ast"
        match={astMatch}
        files={fx.files}
        functionMatches={[]}
        onBack={() => {}}
      />
    );
    expect(await screen.findByText(/9 AST symbols/i)).toBeInTheDocument();
    expect(screen.getByText(/max 9 AST sym/i)).toBeInTheDocument();
  });

  it('SourceCompare renders preserved matched snippets when server returns 404 for deleted or expired job files', async () => {
    const fetchMock = vi.fn(async () => {
      return new Response(
        JSON.stringify({ error: "Analysis job 'deleted-job-id' not found", code: 'NOT_FOUND' }),
        { status: 404 }
      );
    });
    vi.stubGlobal('fetch', fetchMock);

    const fx = buildFixture();
    render(
      <SourceCompare
        jobId="deleted-job-id"
        match={fx.match}
        files={fx.files}
        functionMatches={[]}
        onBack={() => {}}
      />
    );

    expect(
      await screen.findByText(/Full source files unavailable on server/i)
    ).toBeInTheDocument();
    expect(screen.getByTestId('compare-pane-left')).toHaveTextContent('add_vals');
    expect(screen.getByTestId('compare-pane-right')).toHaveTextContent('sum_pair');
  });
});
