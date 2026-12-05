#include "echotrace/similarity/similarity.hpp"

#include <algorithm>
#include <cmath>

namespace echotrace::sim
{

namespace
{

double lookup_idf(const std::unordered_map<std::uint64_t, double>& weights, std::uint64_t h)
{
    const auto it = weights.find(h);
    return (it != weights.end()) ? it->second : 1.0;
}

} // namespace

JaccardDetail jaccard_detail(const fingerprint::SortedHashSet& a,
                             const fingerprint::SortedHashSet& b)
{
    if (a.empty() || b.empty())
    {
        return {0.0, 0, a.size() + b.size(), EvidenceStatus::InsufficientEvidence};
    }

    std::size_t i = 0;
    std::size_t j = 0;
    std::size_t inter = 0;
    const auto& va = a.data;
    const auto& vb = b.data;
    while (i < va.size() && j < vb.size())
    {
        if (va[i] == vb[j])
        {
            ++inter;
            ++i;
            ++j;
        }
        else if (va[i] < vb[j])
        {
            ++i;
        }
        else
        {
            ++j;
        }
    }

    const std::size_t uni = va.size() + vb.size() - inter;
    const double pct = (uni == 0)
        ? 0.0
        : (100.0 * static_cast<double>(inter) / static_cast<double>(uni));
    return {pct, inter, uni, EvidenceStatus::Sufficient};
}

double jaccard(const fingerprint::SortedHashSet& a,
               const fingerprint::SortedHashSet& b)
{
    return jaccard_detail(a, b).percent;
}

JaccardDetail jaccard_detail(const std::unordered_set<std::uint64_t>& a,
                             const std::unordered_set<std::uint64_t>& b)
{
    if (a.empty() || b.empty())
    {
        return {0.0, 0, a.size() + b.size(), EvidenceStatus::InsufficientEvidence};
    }

    const auto& smaller = (a.size() <= b.size()) ? a : b;
    const auto& larger  = (a.size() <= b.size()) ? b : a;

    std::size_t inter = 0;
    for (const auto x : smaller)
    {
        if (larger.find(x) != larger.end())
        {
            ++inter;
        }
    }

    const std::size_t uni = a.size() + b.size() - inter;
    const double pct = (uni == 0)
        ? 0.0
        : (100.0 * static_cast<double>(inter) / static_cast<double>(uni));
    return {pct, inter, uni, EvidenceStatus::Sufficient};
}

double jaccard(const std::unordered_set<std::uint64_t>& a,
               const std::unordered_set<std::uint64_t>& b)
{
    return jaccard_detail(a, b).percent;
}

std::unordered_map<std::uint64_t, double> compute_idf_weights(
    const std::vector<const fingerprint::SortedHashSet*>& docs)
{
    std::unordered_map<std::uint64_t, std::size_t> df;
    std::size_t non_empty_docs = 0;

    for (const auto* set_ptr : docs)
    {
        if (!set_ptr || set_ptr->empty())
        {
            continue;
        }
        ++non_empty_docs;
        for (const auto h : *set_ptr)
        {
            ++df[h];
        }
    }

    std::unordered_map<std::uint64_t, double> weights;
    weights.reserve(df.size());
    const double n_plus_1 = static_cast<double>(non_empty_docs) + 1.0;

    for (const auto& [h, freq] : df)
    {
        const double idf = std::log(n_plus_1 / (static_cast<double>(freq) + 1.0)) + 1.0;
        weights.emplace(h, idf);
    }
    return weights;
}

std::unordered_map<std::uint64_t, double> compute_idf_weights(
    const std::vector<const std::unordered_set<std::uint64_t>*>& docs)
{
    std::unordered_map<std::uint64_t, std::size_t> df;
    std::size_t non_empty_docs = 0;

    for (const auto* set_ptr : docs)
    {
        if (!set_ptr || set_ptr->empty())
        {
            continue;
        }
        ++non_empty_docs;
        for (const auto h : *set_ptr)
        {
            ++df[h];
        }
    }

    std::unordered_map<std::uint64_t, double> weights;
    weights.reserve(df.size());
    const double n_plus_1 = static_cast<double>(non_empty_docs) + 1.0;

    for (const auto& [h, freq] : df)
    {
        const double idf = std::log(n_plus_1 / (static_cast<double>(freq) + 1.0)) + 1.0;
        weights.emplace(h, idf);
    }
    return weights;
}

WeightedJaccardDetail weighted_jaccard_detail(
    const fingerprint::SortedHashSet& a,
    const fingerprint::SortedHashSet& b,
    const std::unordered_map<std::uint64_t, double>& idf_weights)
{
    if (a.empty() || b.empty())
    {
        return {0.0, 0.0, 0.0, 0, a.size() + b.size(), EvidenceStatus::InsufficientEvidence};
    }

    double sum_a = 0.0;
    for (const auto h : a) sum_a += lookup_idf(idf_weights, h);
    double sum_b = 0.0;
    for (const auto h : b) sum_b += lookup_idf(idf_weights, h);

    double inter_weight = 0.0;
    std::size_t inter_count = 0;
    std::size_t i = 0;
    std::size_t j = 0;
    const auto& va = a.data;
    const auto& vb = b.data;
    while (i < va.size() && j < vb.size())
    {
        if (va[i] == vb[j])
        {
            inter_weight += lookup_idf(idf_weights, va[i]);
            ++inter_count;
            ++i;
            ++j;
        }
        else if (va[i] < vb[j])
        {
            ++i;
        }
        else
        {
            ++j;
        }
    }

    const std::size_t uni_count = a.size() + b.size() - inter_count;
    const double uni_weight = sum_a + sum_b - inter_weight;
    const double pct = (uni_weight <= 0.0) ? 0.0 : (100.0 * inter_weight / uni_weight);
    return {pct, inter_weight, uni_weight, inter_count, uni_count, EvidenceStatus::Sufficient};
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

    const auto& smaller = (a.size() <= b.size()) ? a : b;
    const auto& larger  = (a.size() <= b.size()) ? b : a;

    double sum_a = 0.0;
    for (const auto h : a) sum_a += lookup_idf(idf_weights, h);
    double sum_b = 0.0;
    for (const auto h : b) sum_b += lookup_idf(idf_weights, h);

    double inter_weight = 0.0;
    std::size_t inter_count = 0;
    for (const auto h : smaller)
    {
        if (larger.find(h) != larger.end())
        {
            inter_weight += lookup_idf(idf_weights, h);
            ++inter_count;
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
    const bool use_tok = token_sufficient && weight_token > 0.0;
    const bool use_ast = ast_sufficient && weight_ast > 0.0;

    if (!use_tok && !use_ast)
    {
        // Only fall back to equal blending if caller passed zero weights with both valid.
        if (token_sufficient && ast_sufficient && weight_token <= 0.0 && weight_ast <= 0.0)
        {
            return 0.5 * token_similarity + 0.5 * ast_similarity;
        }
        return 0.0;
    }
    if (!use_ast)
    {
        return token_similarity;
    }
    if (!use_tok)
    {
        return ast_similarity;
    }
    const double sum = weight_token + weight_ast;
    return (weight_token / sum) * token_similarity + (weight_ast / sum) * ast_similarity;
}

} // namespace echotrace::sim
