#ifndef ECHOTRACE_GRAPH_GRAPH_HPP
#define ECHOTRACE_GRAPH_GRAPH_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/core/types.hpp"
#include "echotrace/parsing/document.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace echotrace::graph
{

struct EdgeInput
{
    std::size_t lhs = 0;
    std::size_t rhs = 0;
    double similarity = 0.0;
    double token_similarity = 0.0;
    double ast_similarity = 0.0;
    double weighted_similarity = 0.0;
    std::size_t shared_fingerprints = 0;
    std::size_t region_count = 0;
    double coverage_a = 0.0;
    double coverage_b = 0.0;
    CloneType clone_type = CloneType::None;
    EvidenceStatus evidence_status = EvidenceStatus::InsufficientEvidence;
    double max_containment = 0.0;
};

struct GraphNode
{
    std::size_t id = 0;
    std::string path;
    Language language = Language::Unknown;
    ParseStatus parse_status = ParseStatus::Empty;
    EvidenceStatus evidence_status = EvidenceStatus::InsufficientEvidence;

    std::size_t token_count = 0;
    std::size_t fingerprint_count = 0;

    std::size_t degree = 0;
    double degree_centrality = 0.0;
    double weighted_degree = 0.0;
    double normalized_weighted_degree = 0.0;

    std::size_t component_id = 0;
    std::size_t cluster_id = 0;
    bool isolated = true;
};

struct GraphEdge
{
    std::size_t source = 0;
    std::size_t target = 0;
    std::string source_path;
    std::string target_path;

    double similarity = 0.0;
    double token_similarity = 0.0;
    double ast_similarity = 0.0;
    double weighted_similarity = 0.0;
    std::size_t shared_fingerprints = 0;
    std::size_t region_count = 0;
    double coverage_a = 0.0;
    double coverage_b = 0.0;
    double max_containment = 0.0;
    CloneType clone_type = CloneType::None;
};

struct ClusterStats
{
    std::size_t cluster_id = 0;
    std::size_t node_count = 0;
    std::size_t edge_count = 0;
    double avg_similarity = 0.0;
    double strongest_similarity = 0.0;
    double density = 0.0;
    std::vector<std::size_t> node_ids;
};

struct GraphSummary
{
    std::size_t node_count = 0;
    std::size_t edge_count = 0;
    std::size_t component_count = 0;
    std::size_t cluster_count = 0;
    std::size_t isolated_files = 0;
    double avg_edge_similarity = 0.0;
    double strongest_similarity = 0.0;
    double modularity = 0.0;
    std::vector<std::size_t> isolated_node_ids;
};

struct CloneGraph
{
    std::vector<GraphNode> nodes;
    std::vector<GraphEdge> edges;
    std::vector<ClusterStats> clusters;
    GraphSummary summary;
};

/// Construct undirected code-similarity relationship graph from [sources] and
/// qualifying [edges]. Insufficient-evidence or zero-similarity pairs never create
/// edges, while all analysed files remain represented as nodes.
CloneGraph build_clone_graph(const std::vector<ParsedSource>& sources,
                             const std::vector<EdgeInput>& edge_inputs);

/// Deterministic JSON serialization of the relationship graph.
std::string render_graph_json(const CloneGraph& graph);

} // namespace echotrace::graph

#endif // ECHOTRACE_GRAPH_GRAPH_HPP
