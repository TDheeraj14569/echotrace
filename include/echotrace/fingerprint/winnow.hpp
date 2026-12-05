#ifndef ECHOTRACE_FINGERPRINT_WINNOW_HPP
#define ECHOTRACE_FINGERPRINT_WINNOW_HPP

#include "echotrace/core/types.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace echotrace::fingerprint
{

/// Shared domain separation tag for canonical AST fingerprints across whole-file
/// and function-level extraction (ensuring baseline AST pruning aligns everywhere).
inline constexpr std::uint64_t kAstDomainTag = 0x4153545F54524545ULL;

/// A selected Winnowing fingerprint pick: token start index [pos] and 64-bit [hash].
struct FingerprintPick
{
    std::size_t pos = 0;
    std::uint64_t hash = 0;
};

/// Compact sorted unique hash set replacing heavy heap-node std::unordered_set.
struct SortedHashSet
{
    std::vector<std::uint64_t> data;

    bool empty() const noexcept { return data.empty(); }
    std::size_t size() const noexcept { return data.size(); }
    auto begin() const noexcept { return data.begin(); }
    auto end() const noexcept { return data.end(); }

    auto find(std::uint64_t h) const noexcept
    {
        auto it = std::lower_bound(data.begin(), data.end(), h);
        return (it != data.end() && *it == h) ? it : data.end();
    }

    bool contains(std::uint64_t h) const noexcept { return find(h) != end(); }
    bool operator==(const SortedHashSet& other) const noexcept { return data == other.data; }
};

/// Compact (hash, token_pos) pick entry stored contiguously and sorted by (hash, pos).
struct AnchorPos
{
    std::uint64_t hash = 0;
    std::uint32_t pos = 0;
};

/// Result of adaptive fingerprinting (handling short non-empty programs gracefully).
struct FingerprintResult
{
    SortedHashSet set;
    std::vector<AnchorPos> sorted_picks;
    std::vector<std::uint64_t> hashes;
    std::vector<FingerprintPick> picks;
    std::size_t effective_k = 0;
    std::size_t effective_window = 0;
    bool used_short_fallback = false;

    /// Half-open pointer range [begin, end) of sorted positions picked for [hash].
    std::pair<const AnchorPos*, const AnchorPos*> anchor_range(std::uint64_t hash) const noexcept;
};

/// Select Winnowing fingerprints from [hashes] using sliding window [window] (O(N)).
/// Selects the rightmost minimum in each window. If hashes.size() < window (and non-empty),
/// emits the rightmost global minimum. Throws std::invalid_argument if window == 0.
std::vector<FingerprintPick> winnow_picks(const std::vector<std::uint64_t>& hashes,
                                          std::size_t window);

/// Return unique fingerprint hashes selected by winnow_picks().
std::unordered_set<std::uint64_t> winnow(const std::vector<std::uint64_t>& hashes,
                                         std::size_t window);

/// Build full fingerprints over string tokens (used by unit tests and debugging).
FingerprintResult build_fingerprints(const std::vector<std::string>& tokens,
                                     std::size_t k,
                                     std::size_t window,
                                     std::uint64_t stream_tag = 0);

/// Compact fingerprinting over interned tokens (retains sorted set & sorted_picks only).
FingerprintResult build_fingerprints_compact(const std::vector<Token>& tokens,
                                             const SymbolPool& pool,
                                             std::size_t k,
                                             std::size_t window,
                                             std::uint64_t stream_tag = 0);

/// Compact fingerprinting over interned canonical AST symbols.
FingerprintResult build_fingerprints_compact(const std::vector<AstSymbol>& ast_symbols,
                                             const SymbolPool& pool,
                                             std::size_t k,
                                             std::size_t window,
                                             std::uint64_t stream_tag = kAstDomainTag);

} // namespace echotrace::fingerprint

#endif // ECHOTRACE_FINGERPRINT_WINNOW_HPP
