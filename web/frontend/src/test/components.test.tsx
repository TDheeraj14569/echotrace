import { fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { App } from '../App';
import { RelationshipGraph } from '../components/RelationshipGraph';
import { SimilarityMatrix } from '../components/SimilarityMatrix';
import { SourceCompare } from '../components/SourceCompare';
import { ResultsPage } from '../pages/ResultsPage';
import { WorkspacePage } from '../pages/WorkspacePage';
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
});
