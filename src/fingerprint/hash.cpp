#include "echotrace/fingerprint/hash.hpp"

#include <bit>
#include <stdexcept>
#include <utility>

namespace echotrace::hash
{

namespace
{

// Exact modular multiplication (a * b) mod (2^61 - 1).
std::uint64_t mul_mod61(std::uint64_t a, std::uint64_t b) noexcept
{
#if defined(__SIZEOF_INT128__)
    const __uint128_t prod = static_cast<__uint128_t>(a) * static_cast<__uint128_t>(b);
    std::uint64_t res = static_cast<std::uint64_t>(prod >> 61) +
                        (static_cast<std::uint64_t>(prod) & kMod61);
    if (res >= kMod61) res -= kMod61;
    if (res >= kMod61) res -= kMod61;
    return res;
#else
    const std::uint64_t a_hi = a >> 31;
    const std::uint64_t a_lo = a & ((std::uint64_t{1} << 31) - 1);
    const std::uint64_t b_hi = b >> 31;
    const std::uint64_t b_lo = b & ((std::uint64_t{1} << 31) - 1);

    const std::uint64_t mid = a_hi * b_lo + a_lo * b_hi;
    const std::uint64_t mid_hi = mid >> 30;
    const std::uint64_t mid_lo = mid & ((std::uint64_t{1} << 30) - 1);

    std::uint64_t res = a_lo * b_lo + (mid_lo << 31) + mid_hi + ((a_hi * b_hi) << 1);
    res = (res >> 61) + (res & kMod61);
    res = (res >> 61) + (res & kMod61);
    if (res >= kMod61) res -= kMod61;
    return res;
#endif
}

std::uint64_t pow_mod61(std::uint64_t base, std::size_t exp) noexcept
{
    std::uint64_t out = 1;
    std::uint64_t cur = base % kMod61;
    while (exp > 0)
    {
        if ((exp & 1u) != 0)
        {
            out = mul_mod61(out, cur);
        }
        cur = mul_mod61(cur, cur);
        exp >>= 1;
    }
    return out;
}

std::uint64_t pow_mod64(std::uint64_t base, std::size_t exp) noexcept
{
    std::uint64_t out = 1;
    std::uint64_t cur = base;
    while (exp > 0)
    {
        if ((exp & 1u) != 0)
        {
            out *= cur;
        }
        cur *= cur;
        exp >>= 1;
    }
    return out;
}

std::uint64_t secondary_symbol(std::uint64_t primary_sym) noexcept
{
    return splitmix64(primary_sym ^ 0x517cc1b727220a95ULL) | 1ULL;
}

template <typename Item>
std::vector<std::uint64_t> rolling_pool_hashes_impl(const std::vector<Item>& items,
                                                    const SymbolPool& pool,
                                                    std::size_t k,
                                                    std::uint64_t domain_tag)
{
    if (k == 0)
    {
        throw std::invalid_argument("hash window size k must be positive");
    }
    if (items.size() < k)
    {
        return {};
    }

    // Cache symbol hashes once per unique vocabulary entry in SymbolPool.
    const std::size_t vocab = pool.size();
    std::vector<std::pair<std::uint64_t, std::uint64_t>> cached_syms(vocab);
    for (std::size_t id = 0; id < vocab; ++id)
    {
        const std::uint64_t s1 = symbol(pool.get(static_cast<std::uint32_t>(id)));
        cached_syms[id] = {s1, secondary_symbol(s1)};
    }

    std::vector<std::uint64_t> hashes;
    hashes.reserve(items.size() - k + 1);

    std::uint64_t h1 = 0;
    std::uint64_t h2 = 0;
    for (std::size_t i = 0; i < k; ++i)
    {
        const auto [s1, s2] = cached_syms[items[i].sym_id];
        h1 = mul_mod61(h1, kBase61) + s1;
        if (h1 >= kMod61) h1 -= kMod61;
        h2 = h2 * kBase64 + s2;
    }
    hashes.push_back(combine_dual_hash(h1, h2, domain_tag));

    const std::uint64_t lead_pow61 = pow_mod61(kBase61, k - 1);
    const std::uint64_t lead_pow64 = pow_mod64(kBase64, k - 1);

    for (std::size_t i = k; i < items.size(); ++i)
    {
        const auto [out1, out2] = cached_syms[items[i - k].sym_id];
        const auto [in1, in2] = cached_syms[items[i].sym_id];

        const std::uint64_t lead1 = mul_mod61(out1, lead_pow61);
        h1 = (h1 >= lead1) ? (h1 - lead1) : (h1 + kMod61 - lead1);
        h1 = mul_mod61(h1, kBase61) + in1;
        if (h1 >= kMod61) h1 -= kMod61;

        const std::uint64_t lead2 = out2 * lead_pow64;
        h2 = (h2 - lead2) * kBase64 + in2;

        hashes.push_back(combine_dual_hash(h1, h2, domain_tag));
    }

    return hashes;
}

} // namespace

std::uint64_t splitmix64(std::uint64_t x) noexcept
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

std::uint64_t symbol(std::string_view token) noexcept
{
    std::uint64_t h = 14695981039346656037ULL;
    for (char ch : token)
    {
        h ^= static_cast<std::uint64_t>(static_cast<unsigned char>(ch));
        h *= 1099511628211ULL;
    }
    h = splitmix64(h ^ (static_cast<std::uint64_t>(token.size()) * 0x9e3779b97f4a7c15ULL));
    return (h % (kMod61 - 1)) + 1;
}

std::uint64_t combine_dual_hash(std::uint64_t h61,
                                std::uint64_t h64,
                                std::uint64_t domain_tag) noexcept
{
    return splitmix64(h61 ^ std::rotl(h64, 31) ^ splitmix64(domain_tag));
}

std::vector<DualHashState> rolling_dual_states(const std::vector<std::string>& tokens,
                                               std::size_t k)
{
    if (k == 0)
    {
        throw std::invalid_argument("hash window size k must be positive");
    }
    if (tokens.size() < k)
    {
        return {};
    }

    std::vector<std::uint64_t> syms1;
    std::vector<std::uint64_t> syms2;
    syms1.reserve(tokens.size());
    syms2.reserve(tokens.size());
    for (const auto& token : tokens)
    {
        const std::uint64_t s1 = symbol(token);
        syms1.push_back(s1);
        syms2.push_back(secondary_symbol(s1));
    }

    std::vector<DualHashState> states;
    states.reserve(tokens.size() - k + 1);

    std::uint64_t h1 = 0;
    std::uint64_t h2 = 0;
    for (std::size_t i = 0; i < k; ++i)
    {
        h1 = mul_mod61(h1, kBase61) + syms1[i];
        if (h1 >= kMod61) h1 -= kMod61;
        h2 = h2 * kBase64 + syms2[i];
    }
    states.push_back({h1, h2});

    const std::uint64_t lead_pow61 = pow_mod61(kBase61, k - 1);
    const std::uint64_t lead_pow64 = pow_mod64(kBase64, k - 1);

    for (std::size_t i = k; i < syms1.size(); ++i)
    {
        const std::uint64_t lead1 = mul_mod61(syms1[i - k], lead_pow61);
        h1 = (h1 >= lead1) ? (h1 - lead1) : (h1 + kMod61 - lead1);
        h1 = mul_mod61(h1, kBase61) + syms1[i];
        if (h1 >= kMod61) h1 -= kMod61;

        const std::uint64_t lead2 = syms2[i - k] * lead_pow64;
        h2 = (h2 - lead2) * kBase64 + syms2[i];

        states.push_back({h1, h2});
    }

    return states;
}

std::vector<std::uint64_t> rolling_token_hashes(const std::vector<std::string>& tokens,
                                                std::size_t k,
                                                std::uint64_t domain_tag)
{
    const auto states = rolling_dual_states(tokens, k);
    std::vector<std::uint64_t> hashes;
    hashes.reserve(states.size());
    for (const auto& s : states)
    {
        hashes.push_back(combine_dual_hash(s.h61, s.h64, domain_tag));
    }
    return hashes;
}

std::vector<std::uint64_t> rolling_token_hashes(const std::vector<Token>& tokens,
                                                const SymbolPool& pool,
                                                std::size_t k,
                                                std::uint64_t domain_tag)
{
    return rolling_pool_hashes_impl(tokens, pool, k, domain_tag);
}

std::vector<std::uint64_t> rolling_ast_hashes(const std::vector<AstSymbol>& ast_symbols,
                                              const SymbolPool& pool,
                                              std::size_t k,
                                              std::uint64_t domain_tag)
{
    return rolling_pool_hashes_impl(ast_symbols, pool, k, domain_tag);
}

} // namespace echotrace::hash
