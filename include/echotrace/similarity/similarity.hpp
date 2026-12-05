#ifndef ECHOTRACE_SIMILARITY_SIMILARITY_HPP
#define ECHOTRACE_SIMILARITY_SIMILARITY_HPP

#include "echotrace/core/types.hpp"
#include "echotrace/fingerprint/winnow.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace echotrace::sim
{

struct JaccardDetail
{
    double percent = 0.0;
    std::size_t intersection = 0;
    std::size_t universe = 0;
    EvidenceStatus status = EvidenceStatus::Sufficient;
};

struct WeightedJaccardDetail
{
    double percent = 0.0;
    double intersection_weight = 0.0;
    double union_weight = 0.0;
    std::size_t intersection = 0;
    std::size_t universe = 0;
    EvidenceStatus status = EvidenceStatus::Sufficient;
};

/// Ordinary Jaccard similarity over two fingerprint sets (compact SortedHashSet).
JaccardDetail jaccard_detail(const fingerprint::SortedHashSet& a,
                             const fingerprint::SortedHashSet& b);

double jaccard(const fingerprint::SortedHashSet& a,
               const fingerprint::SortedHashSet& b);

/// Ordinary Jaccard similarity over unordered_set (retained for external callers and unit tests).
JaccardDetail jaccard_detail(const std::unordered_set<std::uint64_t>& a,
                             const std::unordered_set<std::uint64_t>& b);

double jaccard(const std::unordered_set<std::uint64_t>& a,
               const std::unordered_set<std::uint64_t>& b);

/// Compute corpus IDF weights within one language group:
/// IDF(f) = ln((N + 1) / (df(f) + 1)) + 1.0
std::unordered_map<std::uint64_t, double> compute_idf_weights(
    const std::vector<const fingerprint::SortedHashSet*>& docs);

std::unordered_map<std::uint64_t, double> compute_idf_weights(
    const std::vector<const std::unordered_set<std::uint64_t>*>& docs);

/// Corpus-weighted Jaccard similarity using precomputed IDF weights.
WeightedJaccardDetail weighted_jaccard_detail(
    const fingerprint::SortedHashSet& a,
    const fingerprint::SortedHashSet& b,
    const std::unordered_map<std::uint64_t, double>& idf_weights);

WeightedJaccardDetail weighted_jaccard_detail(
    const std::unordered_set<std::uint64_t>& a,
    const std::unordered_set<std::uint64_t>& b,
    const std::unordered_map<std::uint64_t, double>& idf_weights);

/// Compute hybrid engineering score respecting both channel evidence status and weights.
double compute_hybrid_score(double token_similarity,
                            double ast_similarity,
                            double weight_token = 0.5,
                            double weight_ast = 0.5,
                            bool token_sufficient = true,
                            bool ast_sufficient = true);

} // namespace echotrace::sim

#endif // ECHOTRACE_SIMILARITY_SIMILARITY_HPP
