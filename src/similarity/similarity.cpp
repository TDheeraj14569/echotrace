#include "echotrace/similarity/similarity.hpp"

#include <cmath>

namespace echotrace::sim
{

JaccardDetail jaccard_detail(const std::unordered_set<std::uint64_t>& a,
                             const std::unordered_set<std::uint64_t>& b)
{
    if (a.empty() || b.empty())
    {
        return {0.0, 0, a.size() + b.size(), EvidenceStatus::InsufficientEvidence};
    }

    const auto& small = (a.size() < b.size()) ? a : b;
    const auto& large = (a.size() < b.size()) ? b : a;

    std::size_t intersection = 0;
    for (const auto h : small)
    {
        if (large.find(h) != large.end())
        {
            ++intersection;
        }
    }

    const std::size_t uni = a.size() + b.size() - intersection;
    const double pct = (uni == 0)
        ? 0.0
        : (100.0 * static_cast<double>(intersection)) / static_cast<double>(uni);
    return {pct, intersection, uni, EvidenceStatus::Sufficient};
}

double jaccard(const std::unordered_set<std::uint64_t>& a,
               const std::unordered_set<std::uint64_t>& b)
{
    return jaccard_detail(a, b).percent;
}

std::unordered_map<std::uint64_t, double> compute_idf_weights(
    const std::vector<const std::unordered_set<std::uint64_t>*>& docs)
{
    std::unordered_map<std::uint64_t, std::size_t> df;
    const std::size_t n = docs.size();
    for (const auto* doc : docs)
    {
        if (!doc) continue;
        for (const auto h : *doc)
        {
            ++df[h];
        }
    }

    std::unordered_map<std::uint64_t, double> weights;
    weights.reserve(df.size());
    const double numer = static_cast<double>(n) + 1.0;
    for (const auto& [h, freq] : df)
    {
        const double idf = std::log(numer / (static_cast<double>(freq) + 1.0)) + 1.0;
        weights.emplace(h, idf);
    }
    return weights;
}

WeightedJaccardDetail weighted_jaccard_detail(
    const std::unordered_set<std::uint64_t>& a,
    const std::unordered_set<std::uint64_t>& b,
    const std::unordered_map<std::uint64_t, double>& idf_weights)
{
    if (a.empty() || b.empty())
    {
        return {0.0, 0.0, 0.0, 0, a.size() + b.size(), EvidenceStatus::InsufficientEvidence};
    }

    auto weight_of = [&idf_weights](std::uint64_t h) -> double
    {
        const auto it = idf_weights.find(h);
        return (it != idf_weights.end()) ? it->second : 1.0;
    };

    double sum_a = 0.0;
    double sum_b = 0.0;
    for (const auto h : a) sum_a += weight_of(h);
    for (const auto h : b) sum_b += weight_of(h);

    const auto& small = (a.size() < b.size()) ? a : b;
    const auto& large = (a.size() < b.size()) ? b : a;

    std::size_t inter_count = 0;
    double inter_weight = 0.0;
    for (const auto h : small)
    {
        if (large.find(h) != large.end())
        {
            ++inter_count;
            inter_weight += weight_of(h);
        }
    }

    const std::size_t uni_count = a.size() + b.size() - inter_count;
    const double uni_weight = sum_a + sum_b - inter_weight;
    const double pct = (uni_weight <= 0.0) ? 0.0 : (100.0 * inter_weight / uni_weight);
    return {pct, inter_weight, uni_weight, inter_count, uni_count, EvidenceStatus::Sufficient};
}

double compute_hybrid_score(double token_similarity,
                            double ast_similarity,
                            double weight_token,
                            double weight_ast,
                            bool token_sufficient,
                            bool ast_sufficient)
{
    if (!token_sufficient && !ast_sufficient)
    {
        return 0.0;
    }
    if (!ast_sufficient)
    {
        return token_similarity;
    }
    if (!token_sufficient)
    {
        return ast_similarity;
    }
    const double sum = weight_token + weight_ast;
    if (sum <= 0.0)
    {
        return 0.5 * token_similarity + 0.5 * ast_similarity;
    }
    return (weight_token / sum) * token_similarity + (weight_ast / sum) * ast_similarity;
}

} // namespace echotrace::sim
