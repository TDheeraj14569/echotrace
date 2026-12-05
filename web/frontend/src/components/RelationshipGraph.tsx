import cytoscape from 'cytoscape';
import { Maximize2 } from 'lucide-react';
import { useEffect, useMemo, useRef, useState } from 'react';
import type { CloneGraph, GraphEdge, GraphNode, MatchPair } from '../types/api';
import {
  CLUSTER_PALETTE,
  formatPct,
  similaritySeverityClass,
} from '../utils/format';

interface RelationshipGraphProps {
  graph: CloneGraph;
  matches: MatchPair[];
  onSelectMatch: (match: MatchPair) => void;
  onSelectEdgePair?: (lhsFileId: string, rhsFileId: string) => void;
  theme?: 'dark' | 'light';
}

export function RelationshipGraph({
  graph,
  matches,
  onSelectMatch,
  onSelectEdgePair,
  theme = 'dark',
}: RelationshipGraphProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const cyRef = useRef<cytoscape.Core | null>(null);

  const [minThreshold, setMinThreshold] = useState(0);
  const [selectedCluster, setSelectedCluster] = useState<string>('all');
  const [showIsolated, setShowIsolated] = useState(true);
  const [selectedNodeId, setSelectedNodeId] = useState<number | null>(null);
  const [selectedEdgeKey, setSelectedEdgeKey] = useState<string | null>(null);

  const matchLookup = useMemo(() => {
    const map = new Map<string, MatchPair>();
    for (const m of matches) {
      const key = m.lhs < m.rhs ? `${m.lhs}-${m.rhs}` : `${m.rhs}-${m.lhs}`;
      map.set(key, m);
    }
    return map;
  }, [matches]);

  const filteredEdges = useMemo(
    () =>
      graph.edges.filter((e) => {
        if (e.similarity < minThreshold) return false;
        if (selectedCluster !== 'all') {
          const cid = Number(selectedCluster);
          const sNode = graph.nodes.find((n) => n.id === e.source);
          const tNode = graph.nodes.find((n) => n.id === e.target);
          if (sNode?.cluster_id !== cid || tNode?.cluster_id !== cid) return false;
        }
        return true;
      }),
    [graph.edges, graph.nodes, minThreshold, selectedCluster]
  );

  const connectedInFilter = useMemo(() => {
    const set = new Set<number>();
    for (const e of filteredEdges) {
      set.add(e.source);
      set.add(e.target);
    }
    return set;
  }, [filteredEdges]);

  const filteredNodes = useMemo(
    () =>
      graph.nodes.filter((n) => {
        if (selectedCluster !== 'all' && n.cluster_id !== Number(selectedCluster)) {
          return false;
        }
        if (!showIsolated && !connectedInFilter.has(n.id)) {
          return false;
        }
        return true;
      }),
    [graph.nodes, selectedCluster, showIsolated, connectedInFilter]
  );

  useEffect(() => {
    const container = containerRef.current;
    if (!container) return;

    // Cytoscape skips layout safely when container has zero size (e.g., jsdom tests).
    const rect = container.getBoundingClientRect();
    const hasViewport = rect.width > 0 && rect.height > 0;

    const elements: cytoscape.ElementDefinition[] = [
      ...filteredNodes.map((n, idx) => {
        const angle = (2 * Math.PI * idx) / Math.max(1, filteredNodes.length);
        const radius = Math.max(120, filteredNodes.length * 14);
        return {
          data: {
            id: `n-${n.id}`,
            nodeId: n.id,
            label: n.path.split('/').pop() || n.path,
            fullPath: n.path,
            clusterColor: CLUSTER_PALETTE[n.cluster_id % CLUSTER_PALETTE.length],
            degree: n.degree,
          },
          position: {
            x: 320 + radius * Math.cos(angle),
            y: 240 + radius * Math.sin(angle),
          },
        };
      }),
      ...filteredEdges.map((e) => ({
        data: {
          id: `e-${e.source}-${e.target}`,
          source: `n-${e.source}`,
          target: `n-${e.target}`,
          similarity: e.similarity,
          label: `${e.similarity.toFixed(0)}%`,
          width: Math.max(1.5, Math.min(6, e.similarity / 18)),
        },
      })),
    ];

    const isLight = theme === 'light';
    let instance: cytoscape.Core | null = null;
    try {
      instance = cytoscape({
        container: hasViewport ? container : undefined,
        headless: !hasViewport,
        elements,
        style: [
          {
            selector: 'node',
            style: {
              label: 'data(label)',
              'background-color': 'data(clusterColor)',
              color: isLight ? '#0f172a' : '#ededed',
              'text-outline-color': isLight ? '#f8fafc' : '#0a0a0a',
              'text-outline-width': 2,
              'font-size': '11px',
              'text-valign': 'bottom',
              'text-margin-y': 5,
              width: 24,
              height: 24,
              'border-width': 2,
              'border-color': isLight ? '#ffffff' : '#111111',
            },
          },
          {
            selector: 'edge',
            style: {
              width: 'data(width)',
              'line-color': isLight ? '#94a3b8' : '#52525b',
              'curve-style': 'bezier',
              label: 'data(label)',
              'font-size': '9px',
              color: isLight ? '#334155' : '#a1a1aa',
              'text-outline-color': isLight ? '#f8fafc' : '#0a0a0a',
              'text-outline-width': 1.5,
            },
          },
          {
            selector: ':selected',
            style: {
              'border-color': isLight ? '#2563eb' : '#ffffff',
              'border-width': 3,
              'line-color': isLight ? '#2563eb' : '#58a6ff',
            },
          },
        ],
        layout: {
          name: filteredEdges.length > 0 && hasViewport ? 'cose' : 'preset',
          animate: false,
          randomize: false,
        } as cytoscape.LayoutOptions,
      });

      instance.on('tap', 'node', (evt) => {
        const nid = evt.target.data('nodeId') as number;
        setSelectedNodeId(nid);
        setSelectedEdgeKey(null);
      });

      instance.on('tap', 'edge', (evt) => {
        setSelectedEdgeKey(evt.target.id());
        setSelectedNodeId(null);
      });

      cyRef.current = instance;
    } catch {
      cyRef.current = null;
    }

    return () => {
      if (instance) {
        instance.destroy();
      }
      cyRef.current = null;
    };
  }, [filteredNodes, filteredEdges, theme]);

  const selectedNode: GraphNode | null = useMemo(
    () => graph.nodes.find((n) => n.id === selectedNodeId) || null,
    [graph.nodes, selectedNodeId]
  );

  const selectedEdge: GraphEdge | null = useMemo(
    () => filteredEdges.find((e) => `e-${e.source}-${e.target}` === selectedEdgeKey) || null,
    [filteredEdges, selectedEdgeKey]
  );

  const openMatchForEdge = (edge: GraphEdge) => {
    const key = edge.source < edge.target ? `${edge.source}-${edge.target}` : `${edge.target}-${edge.source}`;
    const found = matchLookup.get(key);
    if (found) {
      onSelectMatch(found);
      return;
    }
    if (onSelectEdgePair) {
      const sNode = graph.nodes.find((n) => n.id === edge.source);
      const tNode = graph.nodes.find((n) => n.id === edge.target);
      if (sNode?.fileId && tNode?.fileId) {
        onSelectEdgePair(sNode.fileId, tNode.fileId);
      }
    }
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
      <div className="panel">
        <div className="section-header" style={{ marginBottom: '12px' }}>
          <div>
            <h3 style={{ margin: 0, fontSize: '1rem' }}>Clone Relationship Graph</h3>
            <p className="section-subtitle">
              Nodes represent files colored by cluster ({graph.summary.cluster_count} clusters,{' '}
              {graph.summary.component_count} connected components, modularity{' '}
              <span className="num">{graph.summary.modularity.toFixed(3)}</span>).
            </p>
          </div>

          <div style={{ display: 'flex', gap: '12px', alignItems: 'center', flexWrap: 'wrap' }}>
            <label style={{ display: 'flex', alignItems: 'center', gap: '6px', fontSize: '0.82rem' }}>
              <span>Min Similarity:</span>
              <input
                type="range"
                min={0}
                max={95}
                step={5}
                value={minThreshold}
                onChange={(e) => setMinThreshold(Number(e.target.value))}
              />
              <span className="num" style={{ minWidth: '38px' }}>
                {minThreshold}%
              </span>
            </label>

            <select
              className="select"
              style={{ width: '165px' }}
              aria-label="Filter by cluster"
              value={selectedCluster}
              onChange={(e) => setSelectedCluster(e.target.value)}
            >
              <option value="all">All Clusters ({graph.clusters.length})</option>
              {graph.clusters.map((c) => (
                <option key={c.cluster_id} value={String(c.cluster_id)}>
                  Cluster #{c.cluster_id} ({c.node_count} files)
                </option>
              ))}
            </select>

            <label style={{ display: 'flex', alignItems: 'center', gap: '6px', fontSize: '0.82rem' }}>
              <input
                type="checkbox"
                checked={showIsolated}
                onChange={(e) => setShowIsolated(e.target.checked)}
              />
              <span>Show Isolated</span>
            </label>

            <button
              type="button"
              className="btn btn-sm"
              onClick={() => cyRef.current?.fit(undefined, 28)}
            >
              <Maximize2 size={14} />
              <span>Fit View</span>
            </button>
          </div>
        </div>

        <div className="graph-layout">
          <div
            ref={containerRef}
            className="graph-canvas"
            aria-label="Interactive clone relationship graph"
          />

          <div className="panel" style={{ margin: 0, background: 'var(--bg-subtle)' }}>
            {selectedEdge ? (
              <div style={{ display: 'flex', flexDirection: 'column', gap: '8px' }}>
                <div className="stat-label">Selected Edge</div>
                <div className="mono" style={{ fontSize: '0.82rem' }}>
                  {selectedEdge.source_path} ↔ {selectedEdge.target_path}
                </div>
                <div className={`stat-value ${similaritySeverityClass(selectedEdge.similarity)}`}>
                  {formatPct(selectedEdge.similarity)}
                </div>
                <div style={{ fontSize: '0.8rem', color: 'var(--text-secondary)' }}>
                  Token: {formatPct(selectedEdge.token_similarity)} · AST:{' '}
                  {formatPct(selectedEdge.ast_similarity)}
                  <br />
                  Shared fingerprints: {selectedEdge.shared_fingerprints} · Regions:{' '}
                  {selectedEdge.region_count}
                  <br />
                  Class: {selectedEdge.clone_type}
                </div>
                <button
                  type="button"
                  className="btn btn-primary btn-sm"
                  onClick={() => openMatchForEdge(selectedEdge)}
                >
                  Compare Side-by-Side
                </button>
              </div>
            ) : selectedNode ? (
              <div style={{ display: 'flex', flexDirection: 'column', gap: '8px' }}>
                <div className="stat-label">Selected File Node</div>
                <div className="mono" style={{ fontSize: '0.85rem', wordBreak: 'break-word' }}>
                  {selectedNode.path}
                </div>
                <div style={{ fontSize: '0.8rem', color: 'var(--text-secondary)' }}>
                  Language: {selectedNode.language}
                  <br />
                  Cluster #{selectedNode.cluster_id} · Component #{selectedNode.component_id}
                  <br />
                  Degree: {selectedNode.degree} (centrality{' '}
                  {selectedNode.degree_centrality.toFixed(3)})
                  <br />
                  Weighted degree: {selectedNode.weighted_degree.toFixed(1)}
                </div>
              </div>
            ) : (
              <div>
                <div className="stat-label">Graph Inspector &amp; Clusters</div>
                <p style={{ fontSize: '0.82rem', color: 'var(--text-secondary)' }}>
                  Click a node or edge in the canvas or table below to inspect degree centrality and pair metrics.
                </p>
                <div style={{ display: 'flex', flexDirection: 'column', gap: '8px', marginTop: '10px' }}>
                  {graph.clusters.map((c) => (
                    <div
                      key={c.cluster_id}
                      style={{
                        padding: '8px 10px',
                        borderRadius: '6px',
                        border: '1px solid var(--border)',
                        background: 'var(--bg-surface)',
                        fontSize: '0.8rem',
                      }}
                    >
                      <div style={{ display: 'flex', justifyContent: 'space-between' }}>
                        <strong>Cluster #{c.cluster_id}</strong>
                        <span className="num">{c.node_count} nodes</span>
                      </div>
                      <div style={{ color: 'var(--text-secondary)', marginTop: '2px' }}>
                        Avg {formatPct(c.avg_similarity)} · Max {formatPct(c.strongest_similarity)} ·
                        Density {c.density.toFixed(3)}
                      </div>
                    </div>
                  ))}
                </div>
              </div>
            )}
          </div>
        </div>
      </div>

      <div className="panel">
        <h3 style={{ margin: '0 0 10px', fontSize: '0.96rem' }}>
          Graph Nodes &amp; Centrality Metrics ({filteredNodes.length} shown · Edges shown: {filteredEdges.length})
        </h3>
        <div className="table-wrap">
          <table className="data-table">
            <thead>
              <tr>
                <th>File</th>
                <th>Language</th>
                <th>Cluster</th>
                <th>Component</th>
                <th>Degree</th>
                <th>Centrality</th>
                <th>Weighted Deg</th>
              </tr>
            </thead>
            <tbody>
              {filteredNodes.map((n) => (
                <tr key={n.id}>
                  <td>
                    <button
                      type="button"
                      className="btn btn-sm"
                      onClick={() => {
                        setSelectedNodeId(n.id);
                        setSelectedEdgeKey(null);
                      }}
                    >
                      <span className="mono">{n.path}</span>
                    </button>
                  </td>
                  <td>{n.language}</td>
                  <td className="num">#{n.cluster_id}</td>
                  <td className="num">#{n.component_id}</td>
                  <td className="num">{n.degree}</td>
                  <td className="num">{n.degree_centrality.toFixed(3)}</td>
                  <td className="num">{n.weighted_degree.toFixed(1)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </div>
    </div>
  );
}
