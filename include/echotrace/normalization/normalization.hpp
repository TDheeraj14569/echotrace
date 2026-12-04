#ifndef ECHOTRACE_NORMALIZATION_NORMALIZATION_HPP
#define ECHOTRACE_NORMALIZATION_NORMALIZATION_HPP

#include <cstddef>
#include <string>
#include <vector>

namespace echotrace::normalization
{

/// Toggles for token-stream normalization passes that run after AST/token extraction.
/// Only provably semantics-preserving normalizations are enabled.
struct NormalizationOptions
{
    /// Collapse immediately-nested parentheses: `((E))` -> `(E)`.
    bool collapse_redundant_parens = true;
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

/// Filter [tokens] using keep_mask.
std::vector<std::string> normalize_tokens(std::vector<std::string> tokens,
                                          const NormalizationOptions& options,
                                          NormalizationStats& stats);

} // namespace echotrace::normalization

#endif // ECHOTRACE_NORMALIZATION_NORMALIZATION_HPP
