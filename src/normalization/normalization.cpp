#include "echotrace/normalization/normalization.hpp"

#include <utility>

namespace echotrace::normalization
{

namespace
{

template <typename Accessor>
void mark_redundant_parens_impl(std::size_t count,
                                Accessor&& token_at,
                                std::vector<char>& keep,
                                NormalizationStats& stats)
{
    std::vector<std::pair<std::size_t, bool>> opens;
    opens.reserve(count / 4 + 1);

    for (std::size_t i = 0; i < count; ++i)
    {
        const std::string_view cur = token_at(i);
        if (cur == "(")
        {
            const bool redundant = (i > 0 && token_at(i - 1) == "(");
            opens.emplace_back(i, redundant);
            if (redundant)
            {
                keep[i] = 0;
            }
        }
        else if (cur == ")")
        {
            if (!opens.empty())
            {
                const auto top = opens.back();
                if (top.second)
                {
                    keep[i] = 0;
                    keep[top.first] = 0;
                    ++stats.parens_collapsed;
                }
                opens.pop_back();
            }
        }
    }
}

} // namespace

std::vector<char> keep_mask(const std::vector<std::string>& tokens,
                            const NormalizationOptions& options,
                            NormalizationStats& stats)
{
    std::vector<char> keep(tokens.size(), 1);
    if (options.collapse_redundant_parens)
    {
        mark_redundant_parens_impl(
            tokens.size(),
            [&](std::size_t i) -> std::string_view { return tokens[i]; },
            keep,
            stats);
    }
    return keep;
}

std::vector<char> keep_mask(const std::vector<Token>& tokens,
                            const SymbolPool& pool,
                            const NormalizationOptions& options,
                            NormalizationStats& stats)
{
    std::vector<char> keep(tokens.size(), 1);
    if (options.collapse_redundant_parens)
    {
        mark_redundant_parens_impl(
            tokens.size(),
            [&](std::size_t i) -> std::string_view { return pool.get(tokens[i].sym_id); },
            keep,
            stats);
    }
    return keep;
}

std::vector<std::string> normalize_tokens(std::vector<std::string> tokens,
                                          const NormalizationOptions& options,
                                          NormalizationStats& stats)
{
    const auto keep = keep_mask(tokens, options, stats);

    std::size_t kept = 0;
    for (char c : keep)
    {
        kept += static_cast<std::size_t>(c);
    }

    std::vector<std::string> out;
    out.reserve(kept);
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        if (keep[i] != 0)
        {
            out.push_back(std::move(tokens[i]));
        }
    }
    return out;
}

} // namespace echotrace::normalization
