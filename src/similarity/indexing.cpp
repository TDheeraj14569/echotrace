#include "echotrace/similarity/indexing.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>

namespace echotrace::indexing
{

namespace
{

std::uint64_t pack_pair(std::size_t u, std::size_t v) noexcept
{
    return (static_cast<std::uint64_t>(u) << 32) | static_cast<std::uint64_t>(v);
}

std::pair<std::size_t, std::size_t> unpack_pair(std::uint64_t key) noexcept
{
    return {static_cast<std::size_t>(key >> 32),
            static_cast<std::size_t>(key & 0xFFFFFFFFULL)};
}

void accumulate_postings(
    const std::unordered_map<std::uint64_t, std::vector<std::size_t>>& postings,
    std::unordered_map<std::uint64_t, std::size_t>& counts)
{
    for (const auto& [hash, doc_indices] : postings)
    {
        (void)hash;
        if (doc_indices.size() < 2)
        {
            continue;
        }
        for (std::size_t i = 0; i + 1 < doc_indices.size(); ++i)
        {
            for (std::size_t j = i + 1; j < doc_indices.size(); ++j)
            {
                std::size_t u = doc_indices[i];
                std::size_t v = doc_indices[j];
                if (u == v) continue;
                if (u > v) std::swap(u, v);
                ++counts[pack_pair(u, v)];
            }
        }
    }
}

} // namespace

InvertedIndex build_index(const std::vector<ParsedSource>& sources,
                          SimilarityMode sim_mode)
{
    InvertedIndex idx;
    idx.total_files = sources.size();

    const bool use_token = (sim_mode == SimilarityMode::Token || sim_mode == SimilarityMode::Hybrid);
    const bool use_ast   = (sim_mode == SimilarityMode::Ast   || sim_mode == SimilarityMode::Hybrid);

    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& src = sources[i];
        if (src.language == Language::Unknown ||
            src.evidence_status != EvidenceStatus::Sufficient)
        {
            continue;
        }

        auto& lang_idx = idx.by_language[static_cast<int>(src.language)];
        if (use_token)
        {
            for (const auto h : src.effective_token_fp.set)
            {
                lang_idx.token_postings[h].push_back(i);
            }
        }
        if (use_ast)
        {
            for (const auto h : src.effective_ast_fp.set)
            {
                lang_idx.ast_postings[h].push_back(i);
            }
        }
    }

    return idx;
}

std::vector<std::pair<std::size_t, std::size_t>> candidate_pairs(
    const InvertedIndex& index,
    std::size_t min_shared,
    SimilarityMode sim_mode)
{
    const std::size_t effective_min = std::max<std::size_t>(1, min_shared);
    const bool use_token = (sim_mode == SimilarityMode::Token || sim_mode == SimilarityMode::Hybrid);
    const bool use_ast   = (sim_mode == SimilarityMode::Ast   || sim_mode == SimilarityMode::Hybrid);

    std::vector<std::pair<std::size_t, std::size_t>> result;

    for (const auto& [lang_key, lang_idx] : index.by_language)
    {
        (void)lang_key;
        std::unordered_map<std::uint64_t, std::size_t> token_counts;
        std::unordered_map<std::uint64_t, std::size_t> ast_counts;

        if (use_token)
        {
            accumulate_postings(lang_idx.token_postings, token_counts);
        }
        if (use_ast)
        {
            accumulate_postings(lang_idx.ast_postings, ast_counts);
        }

        if (use_token && !use_ast)
        {
            for (const auto& [k, cnt] : token_counts)
            {
                if (cnt >= effective_min) result.push_back(unpack_pair(k));
            }
        }
        else if (use_ast && !use_token)
        {
            for (const auto& [k, cnt] : ast_counts)
            {
                if (cnt >= effective_min) result.push_back(unpack_pair(k));
            }
        }
        else
        {
            // Hybrid: candidate qualifies if EITHER token OR AST stream meets min_shared.
            std::unordered_map<std::uint64_t, std::size_t> qualified;
            qualified.reserve(token_counts.size() + ast_counts.size());
            for (const auto& [k, cnt] : token_counts)
            {
                if (cnt >= effective_min) qualified[k] = cnt;
            }
            for (const auto& [k, cnt] : ast_counts)
            {
                if (cnt >= effective_min) qualified[k] = std::max(qualified[k], cnt);
            }
            for (const auto& [k, cnt] : qualified)
            {
                (void)cnt;
                result.push_back(unpack_pair(k));
            }
        }
    }

    std::sort(result.begin(), result.end(),
              [](const auto& lhs, const auto& rhs)
              {
                  if (lhs.first != rhs.first) return lhs.first < rhs.first;
                  return lhs.second < rhs.second;
              });

    return result;
}

} // namespace echotrace::indexing
