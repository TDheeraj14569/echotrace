#include "test_framework.hpp"
#include "echotrace/graph/graph.hpp"
#include "echotrace/parsing/document.hpp"

#include <nlohmann/json.hpp>
#include <vector>

using namespace echotrace;
using namespace echotrace::graph;

TEST(GraphConnectedComponentsClusteringCentralityAndIsolatedNodes)
{
    std::vector<ParsedSource> srcs;
    for (int i = 0; i < 7; ++i)
    {
        srcs.push_back(parse_source("int f() { return 1; }", Language::Cpp, "file" + std::to_string(i) + ".cpp"));
    }
    // File 6 is empty -> insufficient evidence, must remain isolated with 0 edges
    srcs[6] = parse_source("// empty", Language::Cpp, "empty6.cpp");

    // Barbell graph: clique {0,1,2} at 95% + clique {3,4,5} at 90% joined by weak 15% bridge (2,3),
    // plus an invalid insufficient-evidence edge candidate (0, 6) that MUST be ignored.
    std::vector<EdgeInput> edges = {
        {0, 1, 95.0, 95.0, 95.0, 94.0, 20, 1, 95.0, 95.0, CloneType::Type1, EvidenceStatus::Sufficient},
        {0, 2, 95.0, 95.0, 95.0, 94.0, 20, 1, 95.0, 95.0, CloneType::Type1, EvidenceStatus::Sufficient},
        {1, 2, 95.0, 95.0, 95.0, 94.0, 20, 1, 95.0, 95.0, CloneType::Type1, EvidenceStatus::Sufficient},
        {3, 4, 90.0, 90.0, 90.0, 88.0, 18, 1, 90.0, 90.0, CloneType::Type2, EvidenceStatus::Sufficient},
        {3, 5, 90.0, 90.0, 90.0, 88.0, 18, 1, 90.0, 90.0, CloneType::Type2, EvidenceStatus::Sufficient},
        {4, 5, 90.0, 90.0, 90.0, 88.0, 18, 1, 90.0, 90.0, CloneType::Type2, EvidenceStatus::Sufficient},
        {2, 3, 15.0, 15.0, 15.0, 14.0,  2, 1, 20.0, 20.0, CloneType::Type3, EvidenceStatus::Sufficient},
        // Must be dropped: InsufficientEvidence
        {0, 6, 100.0, 100.0, 100.0, 100.0, 0, 0, 0.0, 0.0, CloneType::None, EvidenceStatus::InsufficientEvidence}
    };

    auto g1 = build_clone_graph(srcs, edges);
    auto g2 = build_clone_graph(srcs, edges);

    ASSERT_EQ(g1.summary.node_count, static_cast<std::size_t>(7));
    ASSERT_EQ(g1.summary.edge_count, static_cast<std::size_t>(7));
    ASSERT_EQ(g1.summary.component_count, static_cast<std::size_t>(2)); // {0..5} and isolated {6}
    ASSERT_EQ(g1.summary.isolated_files, static_cast<std::size_t>(1));
    ASSERT_EQ(g1.nodes[6].degree, static_cast<std::size_t>(0));
    ASSERT_TRUE(g1.nodes[6].isolated);

    // Modularity clustering splits barbell cliques {0,1,2} and {3,4,5} into 2 communities (+ singleton {6} = 3 clusters)
    ASSERT_EQ(g1.summary.cluster_count, static_cast<std::size_t>(3));
    ASSERT_EQ(g1.nodes[0].cluster_id, g1.nodes[1].cluster_id);
    ASSERT_EQ(g1.nodes[1].cluster_id, g1.nodes[2].cluster_id);
    ASSERT_EQ(g1.nodes[3].cluster_id, g1.nodes[4].cluster_id);
    ASSERT_EQ(g1.nodes[4].cluster_id, g1.nodes[5].cluster_id);
    ASSERT_NE(g1.nodes[0].cluster_id, g1.nodes[3].cluster_id);
    ASSERT_GT(g1.summary.modularity, 0.3);

    // Degree centrality check on bridge node 2 (degree 3 / 6 = 0.5)
    ASSERT_EQ(g1.nodes[2].degree, static_cast<std::size_t>(3));
    ASSERT_NEAR(g1.nodes[2].degree_centrality, 0.5, 1e-6);

    // Determinism & JSON serialization validation via nlohmann::json
    const std::string j1 = render_graph_json(g1);
    const std::string j2 = render_graph_json(g2);
    ASSERT_EQ(j1, j2);
    auto parsed = nlohmann::json::parse(j1);
    ASSERT_EQ(parsed["nodes"].size(), static_cast<std::size_t>(7));
    ASSERT_EQ(parsed["edges"].size(), static_cast<std::size_t>(7));
    ASSERT_EQ(parsed["clusters"].size(), static_cast<std::size_t>(3));
}
