#ifndef ECHOTRACE_FINGERPRINT_HASH_HPP
#define ECHOTRACE_FINGERPRINT_HASH_HPP

#include "echotrace/core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace echotrace::hash
{

/// Dual-component rolling hash pair for independent recurrence testing.
struct DualHashState
{
    std::uint64_t h61 = 0; // Modulo Mersenne prime 2^61 - 1
    std::uint64_t h64 = 0; // Modulo 2^64 with odd base
};

inline constexpr std::uint64_t kMod61  = (std::uint64_t{1} << 61) - 1;
inline constexpr std::uint64_t kBase61 = 1315423911ULL;
inline constexpr std::uint64_t kBase64 = 0x9e3779b185ebca87ULL; // odd

/// Map a token symbol to a non-zero value in [1, kMod61).
std::uint64_t symbol(std::string_view token) noexcept;

/// Deterministic 64-bit SplitMix finalizer for uniform Winnowing hash distribution.
std::uint64_t splitmix64(std::uint64_t x) noexcept;

/// Combine dual rolling components and optional domain tag into a 64-bit fingerprint hash.
std::uint64_t combine_dual_hash(std::uint64_t h61,
                                std::uint64_t h64,
                                std::uint64_t domain_tag = 0) noexcept;

/// Compute raw dual rolling hashes of every length-[k] window over [tokens].
/// Exposed so property tests can verify the O(n) rolling recurrence against
/// direct window evaluation. Throws std::invalid_argument if k == 0.
std::vector<DualHashState> rolling_dual_states(const std::vector<std::string>& tokens,
                                               std::size_t k);

/// Compute 64-bit rolling hashes of every length-[k] window over [tokens].
/// Throws std::invalid_argument if k == 0.
/// Returns empty vector when tokens.size() < k.
std::vector<std::uint64_t> rolling_token_hashes(const std::vector<std::string>& tokens,
                                                std::size_t k,
                                                std::uint64_t domain_tag = 0);

/// Compute 64-bit rolling hashes over interned Token spans without string copies.
std::vector<std::uint64_t> rolling_token_hashes(const std::vector<Token>& tokens,
                                                const SymbolPool& pool,
                                                std::size_t k,
                                                std::uint64_t domain_tag = 0);

/// Compute 64-bit rolling hashes over interned AstSymbol spans without string copies.
std::vector<std::uint64_t> rolling_ast_hashes(const std::vector<AstSymbol>& ast_symbols,
                                              const SymbolPool& pool,
                                              std::size_t k,
                                              std::uint64_t domain_tag = 0);

} // namespace echotrace::hash

#endif // ECHOTRACE_FINGERPRINT_HASH_HPP
