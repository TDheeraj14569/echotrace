#include "echotrace/fingerprint/winnow.hpp"
#include "echotrace/fingerprint/hash.hpp"

#include <algorithm>
#include <deque>
#include <stdexcept>
#include <utility>

namespace echotrace::fingerprint
{

std::vector<FingerprintPick> winnow_picks(const std::vector<std::uint64_t>& hashes,
                                          std::size_t window)
{
    if (window == 0)
    {
        throw std::invalid_argument("winnowing window must be positive");
    }

    std::vector<FingerprintPick> picks;
    if (hashes.empty())
    {
        return picks;
    }

    std::deque<std::pair<std::size_t, std::uint64_t>> mins;
    picks.reserve(hashes.size() / window + 1);

    std::size_t last_pick = hashes.size();

    for (std::size_t i = 0; i < hashes.size(); ++i)
    {
        while (!mins.empty() && mins.front().first + window <= i)
        {
            mins.pop_front();
        }

        // >= keeps the rightmost occurrence of ties inside the window.
        while (!mins.empty() && mins.back().second >= hashes[i])
        {
            mins.pop_back();
        }
        mins.emplace_back(i, hashes[i]);

        if (i + 1 >= window && mins.front().first != last_pick)
        {
            picks.push_back({mins.front().first, mins.front().second});
            last_pick = mins.front().first;
        }
    }

    if (hashes.size() < window && !mins.empty())
    {
        picks.push_back({mins.front().first, mins.front().second});
    }

    return picks;
}

std::unordered_set<std::uint64_t> winnow(const std::vector<std::uint64_t>& hashes,
                                         std::size_t window)
{
    const auto picks = winnow_picks(hashes, window);
    std::unordered_set<std::uint64_t> fp;
    fp.reserve(picks.size());
    for (const auto& p : picks)
    {
        fp.insert(p.hash);
    }
    return fp;
}

FingerprintResult build_fingerprints(const std::vector<std::string>& tokens,
                                     std::size_t k,
                                     std::size_t window,
                                     std::uint64_t stream_tag)
{
    if (k == 0)
    {
        throw std::invalid_argument("hash window size k must be positive");
    }
    if (window == 0)
    {
        throw std::invalid_argument("winnowing window must be positive");
    }

    FingerprintResult out;
    if (tokens.empty())
    {
        return out;
    }

    // Documented short-program strategy: if a non-empty file has fewer tokens
    // than k, fall back to an effective k equal to the token count paired with
    // a dedicated domain tag so short snippets remain comparably fingerprinted
    // without falsely colliding with length-k windows inside longer files.
    out.used_short_fallback = (tokens.size() < k);
    out.effective_k = out.used_short_fallback ? tokens.size() : k;

    const std::uint64_t effective_domain = out.used_short_fallback
        ? (stream_tag ^ 0xA5A5A5A500000000ULL ^ static_cast<std::uint64_t>(out.effective_k))
        : stream_tag;

    out.hashes = hash::rolling_token_hashes(tokens, out.effective_k, effective_domain);
    out.effective_window = std::min(window, std::max<std::size_t>(1, out.hashes.size()));
    out.picks = winnow_picks(out.hashes, out.effective_window);

    out.set.reserve(out.picks.size());
    out.index.reserve(out.picks.size());
    for (const auto& p : out.picks)
    {
        out.set.insert(p.hash);
        out.index[p.hash].push_back(p.pos);
    }
    return out;
}

} // namespace echotrace::fingerprint
