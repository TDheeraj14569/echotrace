#include "echotrace/analysis/function_matcher.hpp"
#include "echotrace/core/language.hpp"
#include "echotrace/similarity/similarity.hpp"

#include <algorithm>
#include <unordered_set>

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

bool raw_tokens_equal(const FunctionUnit& a, const FunctionUnit& b) noexcept
{
    if (a.raw_tokens.size() != b.raw_tokens.size() || a.raw_tokens.empty())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.raw_tokens.size(); ++i)
    {
        if (a.raw_tokens[i] != b.raw_tokens[i])
        {
            return false;
        }
    }
    return true;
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

    for (std::size_t fi = 0; fi < a.functions.size(); ++fi)
    {
        const auto& fa = a.functions[fi];
        if (fa.tokens.size() < opts.min_tokens) continue;
        if (fa.token_fingerprints.empty() && fa.ast_fingerprints.empty()) continue;

        for (std::size_t fj = 0; fj < b.functions.size(); ++fj)
        {
            const auto& fb = b.functions[fj];
            if (fb.tokens.size() < opts.min_tokens) continue;
            if (fb.token_fingerprints.empty() && fb.ast_fingerprints.empty()) continue;

            // Never compare constructors with non-constructor methods/functions.
            if (fa.is_constructor != fb.is_constructor) continue;

            const double tok_sim = sorted_vec_jaccard(fa.token_fingerprints, fb.token_fingerprints);
            const double ast_sim = sorted_vec_jaccard(fa.ast_fingerprints, fb.ast_fingerprints);
            const bool tok_ok = !fa.token_fingerprints.empty() && !fb.token_fingerprints.empty();
            const bool ast_ok = !fa.ast_fingerprints.empty() && !fb.ast_fingerprints.empty();
            const double hyb = sim::compute_hybrid_score(
                tok_sim, ast_sim, opts.weight_token, opts.weight_ast, tok_ok, ast_ok);

            const double primary = (opts.similarity_mode == SimilarityMode::Token)
                ? tok_sim
                : ((opts.similarity_mode == SimilarityMode::Ast) ? ast_sim : hyb);

            if (primary + 1e-9 < opts.min_similarity)
            {
                continue;
            }

            CloneType ct = CloneType::Type3;
            if (tok_sim >= 95.0 && raw_tokens_equal(fa, fb))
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

    return out;
}

} // namespace echotrace::analysis
