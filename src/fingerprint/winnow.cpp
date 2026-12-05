#include "echotrace/fingerprint/winnow.hpp"
#include "echotrace/fingerprint/hash.hpp"

#include <algorithm>
#include <deque>
#include <stdexcept>
#include <utility>

namespace echotrace::fingerprint
{

namespace
{

void populate_compact_index(FingerprintResult& out,
                            const std::vector<std::uint64_t>& hashes,
                            std::size_t window,
                            bool retain_vectors)
{
    out.effective_window = std::min(window, std::max<std::size_t>(1, hashes.size()));
    auto picks = winnow_picks(hashes, out.effective_window);

    out.sorted_picks.reserve(picks.size());
    out.set.data.reserve(picks.size());
    for (const auto& p : picks)
    {
        out.sorted_picks.push_back(AnchorPos{p.hash, static_cast<std::uint32_t>(p.pos)});
        out.set.data.push_back(p.hash);
    }

    std::sort(out.sorted_picks.begin(), out.sorted_picks.end(),
              [](const AnchorPos& a, const AnchorPos& b)
              {
                  if (a.hash != b.hash) return a.hash < b.hash;
                  return a.pos < b.pos;
              });

    std::sort(out.set.data.begin(), out.set.data.end());
    out.set.data.erase(std::unique(out.set.data.begin(), out.set.data.end()), out.set.data.end());

    if (retain_vectors)
    {
        out.hashes = hashes;
        out.picks = std::move(picks);
    }
}

} // namespace

std::pair<const AnchorPos*, const AnchorPos*> FingerprintResult::anchor_range(
    std::uint64_t hash) const noexcept
{
    if (sorted_picks.empty())
    {
        return {nullptr, nullptr};
    }
    const auto* begin_ptr = sorted_picks.data();
    const auto* end_ptr = begin_ptr + sorted_picks.size();
    const auto* lo = std::lower_bound(begin_ptr, end_ptr, hash,
                                      [](const AnchorPos& a, std::uint64_t h) { return a.hash < h; });
    if (lo == end_ptr || lo->hash != hash)
    {
        return {nullptr, nullptr};
    }
    const auto* hi = lo + 1;
    while (hi < end_ptr && hi->hash == hash)
    {
        ++hi;
    }
    return {lo, hi};
}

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

    out.used_short_fallback = (tokens.size() < k);
    out.effective_k = out.used_short_fallback ? tokens.size() : k;

    const std::uint64_t effective_domain = out.used_short_fallback
        ? (stream_tag ^ 0xA5A5A5A500000000ULL ^ static_cast<std::uint64_t>(out.effective_k))
        : stream_tag;

    const auto hashes = hash::rolling_token_hashes(tokens, out.effective_k, effective_domain);
    populate_compact_index(out, hashes, window, true);
    return out;
}

FingerprintResult build_fingerprints_compact(const std::vector<Token>& tokens,
                                             const SymbolPool& pool,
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

    out.used_short_fallback = (tokens.size() < k);
    out.effective_k = out.used_short_fallback ? tokens.size() : k;

    const std::uint64_t effective_domain = out.used_short_fallback
        ? (stream_tag ^ 0xA5A5A5A500000000ULL ^ static_cast<std::uint64_t>(out.effective_k))
        : stream_tag;

    const auto hashes = hash::rolling_token_hashes(tokens, pool, out.effective_k, effective_domain);
    populate_compact_index(out, hashes, window, false);
    return out;
}

FingerprintResult build_fingerprints_compact(const std::vector<AstSymbol>& ast_symbols,
                                             const SymbolPool& pool,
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
    if (ast_symbols.empty())
    {
        return out;
    }

    out.used_short_fallback = (ast_symbols.size() < k);
    out.effective_k = out.used_short_fallback ? ast_symbols.size() : k;

    const std::uint64_t effective_domain = out.used_short_fallback
        ? (stream_tag ^ 0xA5A5A5A500000000ULL ^ static_cast<std::uint64_t>(out.effective_k))
        : stream_tag;

    const auto hashes = hash::rolling_ast_hashes(ast_symbols, pool, out.effective_k, effective_domain);
    populate_compact_index(out, hashes, window, false);
    return out;
}

} // namespace echotrace::fingerprint
