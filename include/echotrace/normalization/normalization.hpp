#ifndef ECHOTRACE_NORMALIZATION_NORMALIZATION_HPP
#define ECHOTRACE_NORMALIZATION_NORMALIZATION_HPP

#include "echotrace/core/types.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace echotrace::normalization
{

/// Toggles for lexical/token-stream normalization passes.
/// `--no-normalize` disables identifier/literal/type abstraction and redundant-paren collapsing.
struct NormalizationOptions
{
    bool collapse_redundant_parens = true;
    bool normalize_identifiers = true;
    bool normalize_literals = true;
    bool normalize_types = true;
};

struct NormalizationStats
{
    std::size_t parens_collapsed = 0;
};

inline const NormalizationOptions& default_options()
{
    static constexpr NormalizationOptions defaults{};
    return defaults;
}

/// Compute survivor mask over [tokens]: 1 == keep, 0 == drop.
std::vector<char> keep_mask(const std::vector<std::string>& tokens,
                            const NormalizationOptions& options,
                            NormalizationStats& stats);

/// Compute survivor mask directly over compact Token stream + SymbolPool.
std::vector<char> keep_mask(const std::vector<Token>& tokens,
                            const SymbolPool& pool,
                            const NormalizationOptions& options,
                            NormalizationStats& stats);

/// Filter [tokens] using keep_mask.
std::vector<std::string> normalize_tokens(std::vector<std::string> tokens,
                                          const NormalizationOptions& options,
                                          NormalizationStats& stats);

} // namespace echotrace::normalization

#endif // ECHOTRACE_NORMALIZATION_NORMALIZATION_HPP
