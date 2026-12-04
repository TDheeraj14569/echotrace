#include "echotrace/fragments/fragments.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace echotrace::fragments
{

namespace
{

struct RawRegion
{
    std::uint64_t anchor_hash = 0;
    std::size_t a_start = 0;
    std::size_t a_end = 0;
    std::size_t b_start = 0;
    std::size_t b_end = 0;
    std::size_t anchor_count = 1;
};

struct ByteSpan
{
    std::size_t offset = 0;
    std::size_t length = 0;
    std::size_t start_line = 1;
    std::size_t start_col = 1;
    std::size_t end_line = 1;
    std::size_t end_col = 1;
    bool valid = false;
};

ByteSpan span_for_tokens(const ParsedSource& s, std::size_t first, std::size_t end_exclusive)
{
    if (s.token_spans.empty() || first >= end_exclusive || end_exclusive > s.token_spans.size())
    {
        return {};
    }
    const auto& beg = s.token_spans[first];
    const auto& fin = s.token_spans[end_exclusive - 1];
    if (beg.offset > s.source.size() || fin.offset + fin.length > s.source.size())
    {
        return {};
    }
    ByteSpan sp;
    sp.offset = beg.offset;
    sp.length = (fin.offset + fin.length) - beg.offset;
    sp.start_line = beg.start_line;
    sp.start_col = beg.start_col;
    sp.end_line = fin.end_line;
    sp.end_col = fin.end_col;
    sp.valid = true;
    return sp;
}

std::string safe_utf8_snippet(const std::string& src,
                              std::size_t offset,
                              std::size_t length,
                              std::size_t max_bytes)
{
    if (offset >= src.size())
    {
        return {};
    }
    std::size_t avail = std::min(length, src.size() - offset);
    if (avail <= max_bytes)
    {
        return src.substr(offset, avail);
    }
    // Truncate cleanly without splitting a multi-byte UTF-8 codepoint.
    std::size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(src[offset + cut]) & 0xC0) == 0x80)
    {
        --cut;
    }
    return src.substr(offset, cut);
}

bool diagonal_already_covered(const std::vector<RawRegion>& regions,
                              std::size_t pa,
                              std::size_t pb,
                              std::size_t k_match) noexcept
{
    for (const auto& r : regions)
    {
        if (pa >= r.a_start && pa + k_match <= r.a_end &&
            pb >= r.b_start && pb + k_match <= r.b_end &&
            (pa - r.a_start) == (pb - r.b_start))
        {
            return true;
        }
    }
    return false;
}

} // namespace

ReconstructionResult reconstruct_matched_regions(const ParsedSource& a,
                                                 const ParsedSource& b,
                                                 const FragmentOptions& opts)
{
    ReconstructionResult res;
    if (a.tokens.empty() || b.tokens.empty() ||
        a.effective_token_fp.set.empty() || b.effective_token_fp.set.empty())
    {
        return res;
    }

    const std::size_t k_match = std::min(
        std::max<std::size_t>(1, a.effective_token_fp.effective_k),
        std::max<std::size_t>(1, b.effective_token_fp.effective_k));

    // Deterministic list of shared fingerprint hashes ordered by first position in A, then hash.
    struct AnchorHash
    {
        std::size_t first_pos_a = 0;
        std::uint64_t hash = 0;
    };
    std::vector<AnchorHash> shared;
    shared.reserve(std::min(a.effective_token_fp.set.size(), b.effective_token_fp.set.size()));

    for (const auto& [h, pos_list_a] : a.effective_token_fp.index)
    {
        if (b.effective_token_fp.index.find(h) == b.effective_token_fp.index.end())
        {
            continue;
        }
        if (pos_list_a.empty()) continue;
        const std::size_t min_pa = *std::min_element(pos_list_a.begin(), pos_list_a.end());
        shared.push_back({min_pa, h});
    }

    std::sort(shared.begin(), shared.end(),
              [](const AnchorHash& x, const AnchorHash& y)
              {
                  if (x.first_pos_a != y.first_pos_a) return x.first_pos_a < y.first_pos_a;
                  return x.hash < y.hash;
              });

    std::vector<RawRegion> raw_regions;

    for (const auto& item : shared)
    {
        auto pos_a = a.effective_token_fp.index.at(item.hash);
        auto pos_b = b.effective_token_fp.index.at(item.hash);
        std::sort(pos_a.begin(), pos_a.end());
        std::sort(pos_b.begin(), pos_b.end());

        std::size_t checked_for_hash = 0;
        for (const std::size_t pa : pos_a)
        {
            if (checked_for_hash >= opts.max_anchors_per_hash) break;
            if (pa + k_match > a.tokens.size()) continue;

            for (const std::size_t pb : pos_b)
            {
                if (checked_for_hash >= opts.max_anchors_per_hash) break;
                if (pb + k_match > b.tokens.size()) continue;

                if (diagonal_already_covered(raw_regions, pa, pb, k_match))
                {
                    continue;
                }

                // Step 2: Verify exact normalized token sequence (reject hash collisions).
                bool match = true;
                for (std::size_t t = 0; t < k_match; ++t)
                {
                    if (a.tokens[pa + t] != b.tokens[pb + t])
                    {
                        match = false;
                        break;
                    }
                }
                if (!match)
                {
                    continue;
                }

                // Step 3: Extend left and right across matching normalized tokens.
                std::size_t la = pa;
                std::size_t lb = pb;
                while (la > 0 && lb > 0 && a.tokens[la - 1] == b.tokens[lb - 1])
                {
                    --la;
                    --lb;
                }

                std::size_t ra = pa + k_match;
                std::size_t rb = pb + k_match;
                while (ra < a.tokens.size() && rb < b.tokens.size() && a.tokens[ra] == b.tokens[rb])
                {
                    ++ra;
                    ++rb;
                }

                raw_regions.push_back(RawRegion{item.hash, la, ra, lb, rb, 1});
                ++checked_for_hash;
            }
        }
    }

    if (raw_regions.empty())
    {
        return res;
    }

    // Track exact verified token coverage without double-counting overlaps or gap edits.
    std::vector<char> cov_a(a.tokens.size(), 0);
    std::vector<char> cov_b(b.tokens.size(), 0);
    std::vector<char> raw_match_a(a.tokens.size(), 0);

    for (const auto& r : raw_regions)
    {
        const std::size_t len = r.a_end - r.a_start;
        for (std::size_t t = 0; t < len; ++t)
        {
            cov_a[r.a_start + t] = 1;
            cov_b[r.b_start + t] = 1;
            if (r.a_start + t < a.raw_tokens.size() &&
                r.b_start + t < b.raw_tokens.size() &&
                a.raw_tokens[r.a_start + t] == b.raw_tokens[r.b_start + t])
            {
                raw_match_a[r.a_start + t] = 1;
            }
        }
    }

    std::size_t exact_raw_tokens = 0;
    for (std::size_t i = 0; i < cov_a.size(); ++i)
    {
        if (cov_a[i] != 0)
        {
            ++res.matched_tokens_a;
            if (raw_match_a[i] != 0) ++exact_raw_tokens;
        }
    }
    for (char c : cov_b)
    {
        if (c != 0) ++res.matched_tokens_b;
    }

    res.coverage_a = (100.0 * static_cast<double>(res.matched_tokens_a)) / static_cast<double>(a.tokens.size());
    res.coverage_b = (100.0 * static_cast<double>(res.matched_tokens_b)) / static_cast<double>(b.tokens.size());
    res.raw_lexical_match_ratio = (res.matched_tokens_a > 0)
        ? static_cast<double>(exact_raw_tokens) / static_cast<double>(res.matched_tokens_a)
        : 0.0;

    // Sort deterministically by source order in A, then B, longest first on ties.
    std::sort(raw_regions.begin(), raw_regions.end(),
              [](const RawRegion& x, const RawRegion& y)
              {
                  if (x.a_start != y.a_start) return x.a_start < y.a_start;
                  if (x.b_start != y.b_start) return x.b_start < y.b_start;
                  if (x.a_end != y.a_end)     return x.a_end > y.a_end;
                  return x.b_end > y.b_end;
              });

    // Eliminate strictly redundant/subsumed regions and merge nearby co-linear regions.
    std::vector<RawRegion> merged;
    merged.push_back(raw_regions[0]);
    for (std::size_t i = 1; i < raw_regions.size(); ++i)
    {
        const auto& next = raw_regions[i];
        auto& curr = merged.back();

        if (next.a_start >= curr.a_start && next.a_end <= curr.a_end &&
            next.b_start >= curr.b_start && next.b_end <= curr.b_end)
        {
            curr.anchor_count += next.anchor_count;
            continue;
        }

        const bool a_close = next.a_start <= curr.a_end + opts.max_token_gap;
        const bool b_ordered = (next.b_start + opts.max_token_gap >= curr.b_start) &&
                               (next.b_start <= curr.b_end + opts.max_token_gap) &&
                               (next.b_end >= curr.b_end || next.b_start >= curr.b_start);
        if (a_close && b_ordered)
        {
            curr.a_end = std::max(curr.a_end, next.a_end);
            curr.b_start = std::min(curr.b_start, next.b_start);
            curr.b_end = std::max(curr.b_end, next.b_end);
            curr.anchor_count += next.anchor_count;
        }
        else
        {
            merged.push_back(next);
        }
    }

    const std::size_t emit_count = std::min(opts.max_regions, merged.size());
    res.regions.reserve(emit_count);

    for (std::size_t i = 0; i < emit_count; ++i)
    {
        const auto& r = merged[i];
        const auto spa = span_for_tokens(a, r.a_start, r.a_end);
        const auto spb = span_for_tokens(b, r.b_start, r.b_end);
        if (!spa.valid || !spb.valid) continue;

        std::size_t region_matched_a = 0;
        std::size_t region_exact_raw = 0;
        for (std::size_t ti = r.a_start; ti < r.a_end; ++ti)
        {
            if (cov_a[ti] != 0)
            {
                ++region_matched_a;
                if (raw_match_a[ti] != 0) ++region_exact_raw;
            }
        }
        res.longest_region_tokens = std::max(res.longest_region_tokens, region_matched_a);

        MatchedRegion mr;
        mr.anchor_hash = r.anchor_hash;
        mr.a_token_start = r.a_start;
        mr.a_token_end = r.a_end;
        mr.b_token_start = r.b_start;
        mr.b_token_end = r.b_end;

        mr.a_offset = spa.offset;
        mr.a_length = spa.length;
        mr.a_start_line = spa.start_line;
        mr.a_start_col = spa.start_col;
        mr.a_end_line = spa.end_line;
        mr.a_end_col = spa.end_col;

        mr.b_offset = spb.offset;
        mr.b_length = spb.length;
        mr.b_start_line = spb.start_line;
        mr.b_start_col = spb.start_col;
        mr.b_end_line = spb.end_line;
        mr.b_end_col = spb.end_col;

        mr.matched_tokens = region_matched_a;
        mr.exact_lexical_match = (region_matched_a > 0) &&
                                 (region_matched_a == (r.a_end - r.a_start)) &&
                                 (region_exact_raw == region_matched_a);
        mr.anchor_count = r.anchor_count;
        mr.a_text = safe_utf8_snippet(a.source, spa.offset, spa.length, opts.max_snippet_bytes);
        mr.b_text = safe_utf8_snippet(b.source, spb.offset, spb.length, opts.max_snippet_bytes);
        res.regions.push_back(std::move(mr));
    }

    return res;
}

} // namespace echotrace::fragments
