#ifndef ECHOTRACE_FINGERPRINT_WINNOW_HPP
#define ECHOTRACE_FINGERPRINT_WINNOW_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace echotrace::fingerprint
{

/// A selected Winnowing fingerprint pick: token start index [pos] and 64-bit [hash].
struct FingerprintPick
{
    std::size_t pos = 0;
    std::uint64_t hash = 0;
};

/// Result of adaptive fingerprinting (handling short non-empty programs gracefully).
struct FingerprintResult
{
    std::vector<std::uint64_t> hashes;
    std::vector<FingerprintPick> picks;
    std::unordered_set<std::uint64_t> set;
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> index;
    std::size_t effective_k = 0;
    std::size_t effective_window = 0;
    bool used_short_fallback = false;
};

/// Select Winnowing fingerprints from [hashes] using sliding window [window] (O(N)).
/// Selects the rightmost minimum in each window. If hashes.size() < window (and non-empty),
/// emits the rightmost global minimum. Throws std::invalid_argument if window == 0.
std::vector<FingerprintPick> winnow_picks(const std::vector<std::uint64_t>& hashes,
                                          std::size_t window);

/// Return unique fingerprint hashes selected by winnow_picks().
std::unordered_set<std::uint64_t> winnow(const std::vector<std::uint64_t>& hashes,
                                         std::size_t window);

/// Build fingerprints over [tokens] using [k] and [window], applying a documented
/// short-program strategy when 0 < tokens.size() < k:
///   - effective_k = min(k, tokens.size())
///   - domain_tag = 0 for normal k-grams, or domain_base ^ effective_k for short fallback
/// so meaningful short non-empty files remain analysable without colliding with normal k-grams.
FingerprintResult build_fingerprints(const std::vector<std::string>& tokens,
                                     std::size_t k,
                                     std::size_t window,
                                     std::uint64_t stream_tag = 0);

} // namespace echotrace::fingerprint

#endif // ECHOTRACE_FINGERPRINT_WINNOW_HPP
