#include "echotrace/analysis/function_matcher.hpp"
#include "echotrace/core/language.hpp"
#include "echotrace/similarity/similarity.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace echotrace::analysis
{

namespace
{

double sorted_vec_jaccard(const std::vector<std::uint64_t>& a,
                          const std::vector<std::uint64_t>& b) noexcept
{
    if (a.empty() || b.empty()) return 0.0;
    std::size_t i = 0;
    std::size_t j = 0;
    std::size_t inter = 0;
    while (i < a.size() && j < b.size())
    {
        if (a[i] == b[j])
        {
            ++inter;
            ++i;
            ++j;
        }
        else if (a[i] < b[j])
        {
            ++i;
        }
        else
        {
            ++j;
        }
    }
    const std::size_t uni = a.size() + b.size() - inter;
    return uni == 0 ? 0.0 : (100.0 * static_cast<double>(inter) / static_cast<double>(uni));
}

bool raw_lexemes_equal(const FunctionUnit& a, const FunctionUnit& b) noexcept
{
    return a.token_count > 0 &&
           a.token_count == b.token_count &&
           a.raw_lexeme_hash1 == b.raw_lexeme_hash1 &&
           a.raw_lexeme_hash2 == b.raw_lexeme_hash2;
}

} // namespace

std::vector<FunctionMatch> match_functions_pair(const ParsedSource& a,
                                                const ParsedSource& b,
                                                std::size_t a_file_idx,
                                                std::size_t b_file_idx,
                                                const FunctionMatchOptions& opts)
{
    std::vector<FunctionMatch> out;
    if (!languages_compatible(a.language, b.language) ||
        a.functions.empty() || b.functions.empty())
    {
        return out;
    }

    const std::size_t na = a.functions.size();
    const std::size_t nb = b.functions.size();

    auto score_pair = [&](std::size_t fi, std::size_t fj)
    {
        const auto& fa = a.functions[fi];
        const auto& fb = b.functions[fj];
        if (fa.token_count < opts.min_tokens || fb.token_count < opts.min_tokens) return;
        if ((fa.token_fingerprints.empty() && fa.ast_fingerprints.empty()) ||
            (fb.token_fingerprints.empty() && fb.ast_fingerprints.empty()))
        {
            return;
        }
        // Never compare constructors with non-constructor methods/functions.
        if (fa.is_constructor != fb.is_constructor) return;

        const double tok_sim = sorted_vec_jaccard(fa.token_fingerprints, fb.token_fingerprints);
        const double ast_sim = sorted_vec_jaccard(fa.ast_fingerprints, fb.ast_fingerprints);
        const bool tok_ok = !fa.token_fingerprints.empty() && !fb.token_fingerprints.empty();
        const bool ast_ok = !fa.ast_fingerprints.empty() && !fb.ast_fingerprints.empty();
        const double hyb = sim::compute_hybrid_score(
            tok_sim, ast_sim, opts.weight_token, opts.weight_ast, tok_ok, ast_ok);

        const double primary = (opts.similarity_mode == SimilarityMode::Token)
            ? (tok_ok ? tok_sim : 0.0)
            : ((opts.similarity_mode == SimilarityMode::Ast) ? (ast_ok ? ast_sim : 0.0) : hyb);

        if (primary <= 0.0 || primary + 1e-9 < opts.min_similarity)
        {
            return;
        }

        CloneType ct = CloneType::Type3;
        if (tok_sim >= 95.0 && raw_lexemes_equal(fa, fb))
        {
            ct = CloneType::Type1;
        }
        else if (tok_sim >= 80.0 || ast_sim >= 85.0)
        {
            ct = CloneType::Type2;
        }

        FunctionMatch fm;
        fm.lhs_file = a_file_idx;
        fm.rhs_file = b_file_idx;
        fm.lhs_func_idx = fi;
        fm.rhs_func_idx = fj;
        fm.lhs_file_path = a.path;
        fm.rhs_file_path = b.path;
        fm.lhs_name = fa.qualified_name;
        fm.rhs_name = fb.qualified_name;
        fm.kind = fa.kind;
        fm.lhs_start_line = fa.start_line;
        fm.lhs_end_line = fa.end_line;
        fm.rhs_start_line = fb.start_line;
        fm.rhs_end_line = fb.end_line;
        fm.token_similarity = tok_sim;
        fm.ast_similarity = ast_sim;
        fm.hybrid_similarity = hyb;
        fm.clone_type = ct;
        out.push_back(std::move(fm));
    };

    if (na * nb <= 4096)
    {
        for (std::size_t fi = 0; fi < na; ++fi)
        {
            for (std::size_t fj = 0; fj < nb; ++fj)
            {
                score_pair(fi, fj);
            }
        }
    }
    else
    {
        // Large files (hundreds/thousands of functions): build inverted index on B functions
        // so unrelated functions take O(1) instead of quadratic O(F_a * F_b).
        const bool use_tok = (opts.similarity_mode != SimilarityMode::Ast);
        const bool use_ast = (opts.similarity_mode != SimilarityMode::Token);
        std::unordered_map<std::uint64_t, std::vector<std::size_t>> b_postings;
        b_postings.reserve(nb * 4);
        // Retain all postings for normal multi-function files (<= 1000 functions) and bound extreme
        // synthetic/generated files to prevent quadratic candidate fanout.
        const std::size_t posting_cap = (nb <= 1000) ? nb : 256;
        for (std::size_t fj = 0; fj < nb; ++fj)
        {
            const auto& fb = b.functions[fj];
            if (fb.token_count < opts.min_tokens) continue;
            if (use_tok)
            {
                for (const auto h : fb.token_fingerprints)
                {
                    auto& list = b_postings[h];
                    if (list.size() < posting_cap) list.push_back(fj);
                }
            }
            if (use_ast)
            {
                for (const auto h : fb.ast_fingerprints)
                {
                    auto& list = b_postings[h];
                    if (list.size() < posting_cap) list.push_back(fj);
                }
            }
        }

        std::vector<std::uint32_t> stamp(nb, 0);
        std::vector<std::size_t> cands;
        for (std::size_t fi = 0; fi < na; ++fi)
        {
            const auto& fa = a.functions[fi];
            if (fa.token_count < opts.min_tokens) continue;
            const std::uint32_t cur_stamp = static_cast<std::uint32_t>(fi + 1);
            cands.clear();

            auto collect_from = [&](const std::vector<std::uint64_t>& fps)
            {
                for (const auto h : fps)
                {
                    const auto it = b_postings.find(h);
                    if (it == b_postings.end()) continue;
                    for (const std::size_t fj : it->second)
                    {
                        if (stamp[fj] != cur_stamp)
                        {
                            stamp[fj] = cur_stamp;
                            cands.push_back(fj);
                        }
                    }
                }
            };
            if (use_tok) collect_from(fa.token_fingerprints);
            if (use_ast) collect_from(fa.ast_fingerprints);

            for (const std::size_t fj : cands)
            {
                score_pair(fi, fj);
                if (opts.max_matches_per_pair > 0 && out.size() >= opts.max_matches_per_pair * 16)
                {
                    break;
                }
            }
            if (opts.max_matches_per_pair > 0 && out.size() >= opts.max_matches_per_pair * 16)
            {
                break;
            }
        }
    }

    std::sort(out.begin(), out.end(),
              [](const FunctionMatch& x, const FunctionMatch& y)
              {
                  if (x.hybrid_similarity != y.hybrid_similarity)
                      return x.hybrid_similarity > y.hybrid_similarity;
                  if (x.lhs_start_line != y.lhs_start_line)
                      return x.lhs_start_line < y.lhs_start_line;
                  return x.rhs_start_line < y.rhs_start_line;
              });

    if (opts.max_matches_per_pair > 0 && out.size() > opts.max_matches_per_pair)
    {
        out.resize(opts.max_matches_per_pair);
    }

    return out;
}

} // namespace echotrace::analysis
