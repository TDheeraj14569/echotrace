#include "echotrace/graph/graph.hpp"
#include "echotrace/utilities/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <queue>
#include <sstream>
#include <unordered_map>

namespace echotrace::graph
{

namespace
{

std::string fmt2(double v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return std::string(buf);
}

std::string fmt4(double v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    return std::string(buf);
}

struct AdjEntry
{
    std::size_t neighbor = 0;
    double weight = 0.0; // similarity / 100.0 in (0, 1]
};

std::vector<std::size_t> assign_components(std::size_t n,
                                           const std::vector<std::vector<AdjEntry>>& adj,
                                           std::size_t& out_count)
{
    std::vector<bool> visited(n, false);
    std::vector<std::vector<std::size_t>> comps;

    for (std::size_t start = 0; start < n; ++start)
    {
        if (visited[start]) continue;
        std::vector<std::size_t> comp;
        std::queue<std::size_t> q;
        visited[start] = true;
        q.push(start);
        while (!q.empty())
        {
            const std::size_t u = q.front();
            q.pop();
            comp.push_back(u);
            for (const auto& e : adj[u])
            {
                if (!visited[e.neighbor])
                {
                    visited[e.neighbor] = true;
                    q.push(e.neighbor);
                }
            }
        }
        std::sort(comp.begin(), comp.end());
        comps.push_back(std::move(comp));
    }

    std::sort(comps.begin(), comps.end(),
              [](const std::vector<std::size_t>& a, const std::vector<std::size_t>& b)
              {
                  if (a.size() != b.size()) return a.size() > b.size();
                  return a.front() < b.front();
              });

    std::vector<std::size_t> comp_id(n, 0);
    for (std::size_t cid = 0; cid < comps.size(); ++cid)
    {
        for (const std::size_t u : comps[cid])
        {
            comp_id[u] = cid;
        }
    }
    out_count = comps.size();
    return comp_id;
}

// Deterministic greedy weighted modularity optimization (Louvain Phase-1).
// Tie-breaks deterministically toward smallest community ID.
std::vector<std::size_t> assign_clusters(std::size_t n,
                                         const std::vector<std::vector<AdjEntry>>& adj,
                                         double total_weight_2m,
                                         double& out_modularity)
{
    std::vector<std::size_t> comm(n);
    std::vector<double> node_strength(n, 0.0);
    std::vector<double> comm_strength(n, 0.0);

    for (std::size_t u = 0; u < n; ++u)
    {
        comm[u] = u;
        double s = 0.0;
        for (const auto& e : adj[u])
        {
            s += e.weight;
        }
        node_strength[u] = s;
        comm_strength[u] = s;
    }

    if (total_weight_2m > 0.0)
    {
        constexpr int kMaxPasses = 32;
        for (int pass = 0; pass < kMaxPasses; ++pass)
        {
            bool moved = false;
            for (std::size_t u = 0; u < n; ++u)
            {
                if (adj[u].empty()) continue;

                const std::size_t old_comm = comm[u];
                const double ku = node_strength[u];

                // Remove u temporarily from old_comm.
                comm_strength[old_comm] -= ku;

                // Accumulate edge weights from u into each neighboring community (ordered map -> deterministic).
                std::map<std::size_t, double> weight_to_comm;
                weight_to_comm[old_comm] = 0.0;
                for (const auto& e : adj[u])
                {
                    weight_to_comm[comm[e.neighbor]] += e.weight;
                }

                std::size_t best_comm = old_comm;
                double best_score = weight_to_comm[old_comm] -
                    (ku * comm_strength[old_comm]) / total_weight_2m;

                for (const auto& [cand_comm, k_u_in] : weight_to_comm)
                {
                    if (cand_comm == old_comm) continue;
                    const double score = k_u_in - (ku * comm_strength[cand_comm]) / total_weight_2m;
                    if (score > best_score + 1e-12 ||
                        (std::abs(score - best_score) <= 1e-12 && cand_comm < best_comm && cand_comm != old_comm &&
                         score > (weight_to_comm[old_comm] - (ku * comm_strength[old_comm]) / total_weight_2m) + 1e-12))
                    {
                        best_score = score;
                        best_comm = cand_comm;
                    }
                }

                comm[u] = best_comm;
                comm_strength[best_comm] += ku;
                if (best_comm != old_comm)
                {
                    moved = true;
                }
            }
            if (!moved)
            {
                break;
            }
        }
    }

    // Group nodes into communities and canonicalize cluster IDs: (-size, min_node_id).
    std::map<std::size_t, std::vector<std::size_t>> groups;
    for (std::size_t u = 0; u < n; ++u)
    {
        groups[comm[u]].push_back(u);
    }

    std::vector<std::vector<std::size_t>> sorted_groups;
    sorted_groups.reserve(groups.size());
    for (auto& [gid, nodes] : groups)
    {
        (void)gid;
        std::sort(nodes.begin(), nodes.end());
        sorted_groups.push_back(std::move(nodes));
    }

    std::sort(sorted_groups.begin(), sorted_groups.end(),
              [](const std::vector<std::size_t>& a, const std::vector<std::size_t>& b)
              {
                  if (a.size() != b.size()) return a.size() > b.size();
                  return a.front() < b.front();
              });

    std::vector<std::size_t> cluster_id(n, 0);
    for (std::size_t cid = 0; cid < sorted_groups.size(); ++cid)
    {
        for (const std::size_t u : sorted_groups[cid])
        {
            cluster_id[u] = cid;
        }
    }

    // Compute exact modularity Q = (1 / 2m) * sum_{u,v in same cluster} (A_uv - k_u*k_v / 2m).
    out_modularity = 0.0;
    if (total_weight_2m > 0.0)
    {
        std::vector<double> internal_weight_2(sorted_groups.size(), 0.0);
        std::vector<double> tot_weight(sorted_groups.size(), 0.0);
        for (std::size_t u = 0; u < n; ++u)
        {
            const std::size_t cu = cluster_id[u];
            tot_weight[cu] += node_strength[u];
            for (const auto& e : adj[u])
            {
                if (cluster_id[e.neighbor] == cu)
                {
                    internal_weight_2[cu] += e.weight;
                }
            }
        }
        double q = 0.0;
        for (std::size_t cid = 0; cid < sorted_groups.size(); ++cid)
        {
            const double norm_tot = tot_weight[cid] / total_weight_2m;
            q += (internal_weight_2[cid] / total_weight_2m) - (norm_tot * norm_tot);
        }
        out_modularity = q;
    }

    return cluster_id;
}

} // namespace

CloneGraph build_clone_graph(const std::vector<ParsedSource>& sources,
                             const std::vector<EdgeInput>& edge_inputs)
{
    CloneGraph g;
    const std::size_t n = sources.size();
    g.nodes.resize(n);

    for (std::size_t i = 0; i < n; ++i)
    {
        auto& node = g.nodes[i];
        node.id = i;
        node.path = sources[i].path;
        node.language = sources[i].language;
        node.parse_status = sources[i].parse_status;
        node.evidence_status = sources[i].evidence_status;
        node.token_count = sources[i].tokens.size();
        node.fingerprint_count = sources[i].effective_token_fp().set.size() +
                                 sources[i].effective_ast_fp().set.size();
    }

    // Deduplicate and filter valid undirected edges.
    std::map<std::pair<std::size_t, std::size_t>, EdgeInput> unique_edges;
    for (const auto& ei : edge_inputs)
    {
        if (ei.lhs >= n || ei.rhs >= n || ei.lhs == ei.rhs) continue;
        if (ei.evidence_status != EvidenceStatus::Sufficient) continue;
        if (ei.similarity <= 0.0 && ei.max_containment <= 0.0) continue;
        if (ei.shared_fingerprints == 0 && ei.ast_similarity <= 0.0 && ei.max_containment <= 0.0) continue;

        const std::size_t u = std::min(ei.lhs, ei.rhs);
        const std::size_t v = std::max(ei.lhs, ei.rhs);
        auto it = unique_edges.find({u, v});
        if (it == unique_edges.end() || ei.similarity > it->second.similarity)
        {
            EdgeInput copy = ei;
            copy.lhs = u;
            copy.rhs = v;
            unique_edges[{u, v}] = std::move(copy);
        }
    }

    std::vector<std::vector<AdjEntry>> adj(n);
    double total_weight_2m = 0.0;
    double edge_sim_sum = 0.0;
    double strongest = 0.0;

    g.edges.reserve(unique_edges.size());
    for (const auto& [pair_key, ei] : unique_edges)
    {
        (void)pair_key;
        GraphEdge ge;
        ge.source = ei.lhs;
        ge.target = ei.rhs;
        ge.source_path = sources[ei.lhs].path;
        ge.target_path = sources[ei.rhs].path;
        ge.similarity = ei.similarity;
        ge.token_similarity = ei.token_similarity;
        ge.ast_similarity = ei.ast_similarity;
        ge.weighted_similarity = ei.weighted_similarity;
        ge.shared_fingerprints = ei.shared_fingerprints;
        ge.region_count = ei.region_count;
        ge.coverage_a = ei.coverage_a;
        ge.coverage_b = ei.coverage_b;
        ge.max_containment = ei.max_containment;
        ge.clone_type = ei.clone_type;

        const double w = std::max(1e-6, ei.similarity / 100.0);
        adj[ei.lhs].push_back({ei.rhs, w});
        adj[ei.rhs].push_back({ei.lhs, w});
        total_weight_2m += 2.0 * w;

        ++g.nodes[ei.lhs].degree;
        ++g.nodes[ei.rhs].degree;
        g.nodes[ei.lhs].weighted_degree += ei.similarity;
        g.nodes[ei.rhs].weighted_degree += ei.similarity;
        g.nodes[ei.lhs].isolated = false;
        g.nodes[ei.rhs].isolated = false;

        edge_sim_sum += ei.similarity;
        if (ei.similarity > strongest) strongest = ei.similarity;

        g.edges.push_back(std::move(ge));
    }

    std::sort(g.edges.begin(), g.edges.end(),
              [](const GraphEdge& a, const GraphEdge& b)
              {
                  if (a.similarity != b.similarity) return a.similarity > b.similarity;
                  if (a.source != b.source) return a.source < b.source;
                  return a.target < b.target;
              });

    std::size_t comp_count = 0;
    const auto comp_ids = assign_components(n, adj, comp_count);
    double modularity = 0.0;
    const auto cluster_ids = assign_clusters(n, adj, total_weight_2m, modularity);

    std::size_t max_cluster = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        auto& node = g.nodes[i];
        node.component_id = comp_ids[i];
        node.cluster_id = cluster_ids[i];
        max_cluster = std::max(max_cluster, cluster_ids[i] + 1);

        if (n > 1)
        {
            node.degree_centrality = static_cast<double>(node.degree) / static_cast<double>(n - 1);
            node.normalized_weighted_degree = node.weighted_degree / (100.0 * static_cast<double>(n - 1));
        }

        if (node.isolated)
        {
            ++g.summary.isolated_files;
            g.summary.isolated_node_ids.push_back(i);
        }
    }

    g.clusters.resize(max_cluster);
    for (std::size_t cid = 0; cid < max_cluster; ++cid)
    {
        g.clusters[cid].cluster_id = cid;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        auto& cs = g.clusters[g.nodes[i].cluster_id];
        ++cs.node_count;
        cs.node_ids.push_back(i);
    }

    std::vector<double> cluster_sim_sum(max_cluster, 0.0);
    for (const auto& e : g.edges)
    {
        const std::size_t ca = g.nodes[e.source].cluster_id;
        const std::size_t cb = g.nodes[e.target].cluster_id;
        if (ca == cb)
        {
            auto& cs = g.clusters[ca];
            ++cs.edge_count;
            cluster_sim_sum[ca] += e.similarity;
            if (e.similarity > cs.strongest_similarity)
            {
                cs.strongest_similarity = e.similarity;
            }
        }
    }

    for (std::size_t cid = 0; cid < max_cluster; ++cid)
    {
        auto& cs = g.clusters[cid];
        if (cs.edge_count > 0)
        {
            cs.avg_similarity = cluster_sim_sum[cid] / static_cast<double>(cs.edge_count);
        }
        if (cs.node_count > 1)
        {
            const double possible = static_cast<double>(cs.node_count * (cs.node_count - 1)) / 2.0;
            cs.density = static_cast<double>(cs.edge_count) / possible;
        }
    }

    g.summary.node_count = n;
    g.summary.edge_count = g.edges.size();
    g.summary.component_count = comp_count;
    g.summary.cluster_count = g.clusters.size();
    g.summary.modularity = modularity;
    g.summary.strongest_similarity = strongest;
    g.summary.avg_edge_similarity = g.edges.empty()
        ? 0.0
        : (edge_sim_sum / static_cast<double>(g.edges.size()));

    return g;
}

std::string render_graph_json(const CloneGraph& graph)
{
    std::ostringstream os;
    os << "{\n";
    os << "  \"summary\": {\n";
    os << "    \"node_count\": " << graph.summary.node_count << ",\n";
    os << "    \"edge_count\": " << graph.summary.edge_count << ",\n";
    os << "    \"component_count\": " << graph.summary.component_count << ",\n";
    os << "    \"cluster_count\": " << graph.summary.cluster_count << ",\n";
    os << "    \"isolated_files\": " << graph.summary.isolated_files << ",\n";
    os << "    \"avg_edge_similarity\": " << fmt2(graph.summary.avg_edge_similarity) << ",\n";
    os << "    \"strongest_similarity\": " << fmt2(graph.summary.strongest_similarity) << ",\n";
    os << "    \"modularity\": " << fmt4(graph.summary.modularity) << "\n";
    os << "  },\n";

    os << "  \"nodes\": [\n";
    for (std::size_t i = 0; i < graph.nodes.size(); ++i)
    {
        const auto& n = graph.nodes[i];
        os << "    {\"id\":" << n.id
           << ",\"path\":\"" << text::json_escape(n.path) << "\""
           << ",\"language\":\"" << text::json_escape(language_name(n.language)) << "\""
           << ",\"parse_status\":\"" << parse_status_name(n.parse_status) << "\""
           << ",\"evidence_status\":\"" << evidence_status_name(n.evidence_status) << "\""
           << ",\"token_count\":" << n.token_count
           << ",\"fingerprint_count\":" << n.fingerprint_count
           << ",\"degree\":" << n.degree
           << ",\"degree_centrality\":" << fmt4(n.degree_centrality)
           << ",\"weighted_degree\":" << fmt2(n.weighted_degree)
           << ",\"normalized_weighted_degree\":" << fmt4(n.normalized_weighted_degree)
           << ",\"component_id\":" << n.component_id
           << ",\"cluster_id\":" << n.cluster_id
           << ",\"isolated\":" << (n.isolated ? "true" : "false")
           << "}";
        if (i + 1 < graph.nodes.size()) os << ',';
        os << '\n';
    }
    os << "  ],\n";

    os << "  \"edges\": [\n";
    for (std::size_t i = 0; i < graph.edges.size(); ++i)
    {
        const auto& e = graph.edges[i];
        os << "    {\"source\":" << e.source
           << ",\"target\":" << e.target
           << ",\"source_path\":\"" << text::json_escape(e.source_path) << "\""
           << ",\"target_path\":\"" << text::json_escape(e.target_path) << "\""
           << ",\"similarity\":" << fmt2(e.similarity)
           << ",\"token_similarity\":" << fmt2(e.token_similarity)
           << ",\"ast_similarity\":" << fmt2(e.ast_similarity)
           << ",\"weighted_similarity\":" << fmt2(e.weighted_similarity)
           << ",\"shared_fingerprints\":" << e.shared_fingerprints
           << ",\"region_count\":" << e.region_count
           << ",\"coverage_a\":" << fmt2(e.coverage_a)
           << ",\"coverage_b\":" << fmt2(e.coverage_b)
           << ",\"max_containment\":" << fmt2(e.max_containment)
           << ",\"clone_type\":\"" << clone_type_name(e.clone_type) << "\""
           << "}";
        if (i + 1 < graph.edges.size()) os << ',';
        os << '\n';
    }
    os << "  ],\n";

    os << "  \"clusters\": [\n";
    for (std::size_t i = 0; i < graph.clusters.size(); ++i)
    {
        const auto& c = graph.clusters[i];
        os << "    {\"cluster_id\":" << c.cluster_id
           << ",\"node_count\":" << c.node_count
           << ",\"edge_count\":" << c.edge_count
           << ",\"avg_similarity\":" << fmt2(c.avg_similarity)
           << ",\"strongest_similarity\":" << fmt2(c.strongest_similarity)
           << ",\"density\":" << fmt4(c.density)
           << ",\"node_ids\":[";
        for (std::size_t j = 0; j < c.node_ids.size(); ++j)
        {
            if (j > 0) os << ',';
            os << c.node_ids[j];
        }
        os << "]}";
        if (i + 1 < graph.clusters.size()) os << ',';
        os << '\n';
    }
    os << "  ]\n";
    os << "}\n";
    return os.str();
}

} // namespace echotrace::graph
