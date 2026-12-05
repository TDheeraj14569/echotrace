#include "echotrace/similarity/indexing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace echotrace::indexing
{

namespace
{

std::uint64_t pack_pair(std::size_t a, std::size_t b) noexcept
{
    const std::uint64_t lo = static_cast<std::uint64_t>(std::min(a, b));
    const std::uint64_t hi = static_cast<std::uint64_t>(std::max(a, b));
    return (lo << 32) | (hi & 0xFFFFFFFFULL);
}

std::pair<std::size_t, std::size_t> unpack_pair(std::uint64_t key) noexcept
{
    return {static_cast<std::size_t>(key >> 32),
            static_cast<std::size_t>(key & 0xFFFFFFFFULL)};
}

std::size_t accumulate_postings(
    const std::unordered_map<std::uint64_t, std::vector<std::size_t>>& postings,
    std::size_t lang_doc_count,
    const IndexingOptions& opts,
    bool dedup_during_collect,
    std::vector<std::uint64_t>& hit_keys)
{
    std::size_t pruned_hashes = 0;
    const std::size_t df_limit = (lang_doc_count >= opts.min_docs_for_df_prune && opts.max_df_ratio > 0.0)
        ? std::max<std::size_t>(2, static_cast<std::size_t>(std::floor(static_cast<double>(lang_doc_count) * opts.max_df_ratio)))
        : std::size_t{0};
    std::size_t compact_threshold = 262144;

    for (const auto& [hash, doc_indices] : postings)
    {
        (void)hash;
        if (doc_indices.size() < 2)
        {
            continue;
        }
        if (df_limit > 0 && doc_indices.size() > df_limit)
        {
            ++pruned_hashes;
            continue;
        }
        for (std::size_t p = 0; p < doc_indices.size(); ++p)
        {
            const std::size_t i = doc_indices[p];
            for (std::size_t q = p + 1; q < doc_indices.size(); ++q)
            {
                const std::size_t j = doc_indices[q];
                if (i != j)
                {
                    hit_keys.push_back(pack_pair(i, j));
                }
            }
        }
        if (dedup_during_collect && hit_keys.size() >= compact_threshold)
        {
            std::sort(hit_keys.begin(), hit_keys.end());
            hit_keys.erase(std::unique(hit_keys.begin(), hit_keys.end()), hit_keys.end());
            compact_threshold = std::max<std::size_t>(262144, hit_keys.size() * 2);
        }
    }
    return pruned_hashes;
}

} // namespace

InvertedIndex build_index(const std::vector<ParsedSource>& sources, SimilarityMode sim_mode)
{
    InvertedIndex idx;
    idx.total_files = sources.size();

    const bool use_tok = (sim_mode == SimilarityMode::Token || sim_mode == SimilarityMode::Hybrid);
    const bool use_ast = (sim_mode == SimilarityMode::Ast   || sim_mode == SimilarityMode::Hybrid);

    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& src = sources[i];
        if (src.language == Language::Unknown || src.evidence_status != EvidenceStatus::Sufficient)
        {
            continue;
        }

        auto& lidx = idx.by_language[static_cast<int>(src.language)];
        ++lidx.document_count;

        if (use_tok)
        {
            for (const auto h : src.effective_token_fp().set)
            {
                lidx.token_postings[h].push_back(i);
            }
        }
        if (use_ast)
        {
            for (const auto h : src.effective_ast_fp().set)
            {
                lidx.ast_postings[h].push_back(i);
            }
        }
    }

    return idx;
}

std::vector<std::pair<std::size_t, std::size_t>> candidate_pairs(
    const InvertedIndex& index,
    std::size_t min_shared,
    SimilarityMode sim_mode,
    const IndexingOptions& indexing_opts,
    std::vector<std::string>* warnings)
{
    const std::size_t threshold = std::max<std::size_t>(1, min_shared);
    const bool dedup_during_collect = (threshold <= 1);
    std::vector<std::uint64_t> tok_hits;
    std::vector<std::uint64_t> ast_hits;
    std::size_t total_pruned_hashes = 0;

    for (const auto& [lang_key, lidx] : index.by_language)
    {
        (void)lang_key;
        if (sim_mode == SimilarityMode::Token || sim_mode == SimilarityMode::Hybrid)
        {
            total_pruned_hashes += accumulate_postings(
                lidx.token_postings, lidx.document_count, indexing_opts, dedup_during_collect, tok_hits);
        }
        if (sim_mode == SimilarityMode::Ast || sim_mode == SimilarityMode::Hybrid)
        {
            total_pruned_hashes += accumulate_postings(
                lidx.ast_postings, lidx.document_count, indexing_opts, dedup_during_collect, ast_hits);
        }
    }

    if (total_pruned_hashes > 0 && warnings)
    {
        warnings->push_back(
            "indexed candidate search pruned " + std::to_string(total_pruned_hashes) +
            " ultra-high-frequency boilerplate hash posting(s) exceeding max DF ratio");
    }

    auto emit_qualifying = [threshold](std::vector<std::uint64_t>& keys,
                                       std::vector<std::uint64_t>& out_keys)
    {
        if (keys.empty()) return;
        std::sort(keys.begin(), keys.end());
        std::size_t i = 0;
        while (i < keys.size())
        {
            std::size_t j = i + 1;
            while (j < keys.size() && keys[j] == keys[i])
            {
                ++j;
            }
            if (j - i >= threshold)
            {
                out_keys.push_back(keys[i]);
            }
            i = j;
        }
    };

    std::vector<std::uint64_t> qualifying;
    emit_qualifying(tok_hits, qualifying);
    tok_hits.clear();
    tok_hits.shrink_to_fit();
    emit_qualifying(ast_hits, qualifying);
    ast_hits.clear();
    ast_hits.shrink_to_fit();

    if (qualifying.empty())
    {
        return {};
    }

    std::sort(qualifying.begin(), qualifying.end());
    qualifying.erase(std::unique(qualifying.begin(), qualifying.end()), qualifying.end());

    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    pairs.reserve(qualifying.size());
    for (const auto key : qualifying)
    {
        pairs.push_back(unpack_pair(key));
    }
    return pairs;
}

} // namespace echotrace::indexing
