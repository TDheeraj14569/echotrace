#include "echotrace/fragments/fragments.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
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
    std::size_t a_end = 0; // exclusive index in token or ast vector
    std::size_t b_start = 0;
    std::size_t b_end = 0;
    std::size_t anchor_count = 1;
};

void span_for_tokens(const ParsedSource& s,
                     std::size_t first,
                     std::size_t end_exclusive,
                     std::size_t& out_offset,
                     std::size_t& out_length,
                     std::size_t& sl,
                     std::size_t& sc,
                     std::size_t& el,
                     std::size_t& ec)
{
    if (s.tokens.empty() || first >= end_exclusive || end_exclusive > s.tokens.size())
    {
        out_offset = 0;
        out_length = 0;
        sl = sc = el = ec = 1;
        return;
    }
    const auto& beg = s.tokens[first];
    const auto& fin = s.tokens[end_exclusive - 1];
    out_offset = beg.offset;
    const std::size_t end_byte = static_cast<std::size_t>(fin.offset) + static_cast<std::size_t>(fin.length);
    out_length = (end_byte >= out_offset) ? (end_byte - out_offset) : 0;
    sl = beg.start_line;
    sc = beg.start_col;
    el = fin.end_line;
    ec = fin.end_col;
}

void span_for_ast(const ParsedSource& s,
                  std::size_t first,
                  std::size_t end_exclusive,
                  std::size_t& out_offset,
                  std::size_t& out_length,
                  std::size_t& sl,
                  std::size_t& sc,
                  std::size_t& el,
                  std::size_t& ec)
{
    if (s.ast_symbols.empty() || first >= end_exclusive || end_exclusive > s.ast_symbols.size())
    {
        out_offset = 0;
        out_length = 0;
        sl = sc = el = ec = 1;
        return;
    }

    std::size_t min_off = s.source.size();
    std::size_t max_end = 0;
    for (std::size_t idx = first; idx < end_exclusive; ++idx)
    {
        const auto& sym = s.ast_symbols[idx];
        const std::size_t off = std::min<std::size_t>(sym.offset, s.source.size());
        const std::size_t end = std::min<std::size_t>(
            static_cast<std::size_t>(sym.offset) + static_cast<std::size_t>(sym.length),
            s.source.size());
        if (sym.length > 0 || off > 0)
        {
            min_off = std::min(min_off, off);
            max_end = std::max(max_end, end);
        }
    }
    if (max_end <= min_off)
    {
        min_off = std::min<std::size_t>(s.ast_symbols[first].offset, s.source.size());
        max_end = min_off;
    }

    out_offset = min_off;
    out_length = max_end - min_off;
    const auto [s_line, s_col] = s.line_index.line_col(min_off);
    const auto [e_line, e_col] = s.line_index.line_col(max_end);
    sl = s_line;
    sc = s_col;
    el = e_line;
    ec = e_col;
}

std::string safe_utf8_snippet(std::string_view src,
                              std::size_t off,
                              std::size_t len,
                              std::size_t max_bytes)
{
    if (off >= src.size() || len == 0)
    {
        return {};
    }
    const std::size_t clamped_len = std::min(len, src.size() - off);
    if (clamped_len <= max_bytes || max_bytes == 0)
    {
        return std::string(src.substr(off, clamped_len));
    }

    std::size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(src[off + cut]) & 0xC0) == 0x80)
    {
        --cut;
    }
    std::string s(src.substr(off, cut));
    s += "\n... (truncated)";
    return s;
}

bool diagonal_already_covered(const std::vector<RawRegion>& regions,
                              std::size_t pa,
                              std::size_t pb,
                              std::size_t k) noexcept
{
    for (const auto& r : regions)
    {
        if (pa >= r.a_start && pa + k <= r.a_end &&
            pb >= r.b_start && pb + k <= r.b_end)
        {
            const std::size_t rel_a = pa - r.a_start;
            const std::size_t rel_b = pb - r.b_start;
            if (rel_a == rel_b)
            {
                return true;
            }
        }
    }
    return false;
}

template <typename Accessor>
ReconstructionResult reconstruct_channel(const ParsedSource& a,
                                         const ParsedSource& b,
                                         const fingerprint::FingerprintResult& fp_a,
                                         const fingerprint::FingerprintResult& fp_b,
                                         std::size_t stream_len_a,
                                         std::size_t stream_len_b,
                                         bool ast_mode,
                                         Accessor&& sym_at,
                                         const FragmentOptions& opts)
{
    ReconstructionResult res;
    if (stream_len_a == 0 || stream_len_b == 0 ||
        fp_a.set.empty() || fp_b.set.empty() ||
        fp_a.sorted_picks.empty() || fp_b.sorted_picks.empty())
    {
        return res;
    }

    const std::size_t k_match = std::min(
        std::max<std::size_t>(1, fp_a.effective_k),
        std::max<std::size_t>(1, fp_b.effective_k));

    struct AnchorHash
    {
        std::size_t first_pos_a = 0;
        std::uint64_t hash = 0;
    };
    std::vector<AnchorHash> shared;
    shared.reserve(std::min(fp_a.set.size(), fp_b.set.size()));

    for (const auto h : fp_a.set)
    {
        if (!fp_b.set.contains(h))
        {
            continue;
        }
        const auto [lo_a, hi_a] = fp_a.anchor_range(h);
        if (lo_a == hi_a) continue;
        shared.push_back({static_cast<std::size_t>(lo_a->pos), h});
    }

    if (shared.empty())
    {
        return res;
    }

    std::sort(shared.begin(), shared.end(),
              [](const AnchorHash& x, const AnchorHash& y)
              {
                  if (x.first_pos_a != y.first_pos_a) return x.first_pos_a < y.first_pos_a;
                  return x.hash < y.hash;
              });

    std::vector<RawRegion> raw_regions;
    raw_regions.reserve(std::min<std::size_t>(shared.size(), 128));

    const std::size_t raw_cap = (opts.max_regions > 0) ? (opts.max_regions * 8) : 512;
    for (const auto& item : shared)
    {
        if (raw_regions.size() >= raw_cap) break;
        const auto [lo_a, hi_a] = fp_a.anchor_range(item.hash);
        const auto [lo_b, hi_b] = fp_b.anchor_range(item.hash);
        if (lo_a == hi_a || lo_b == hi_b) continue;

        std::size_t checked_for_hash = 0;
        for (const auto* it_a = lo_a; it_a != hi_a; ++it_a)
        {
            if (checked_for_hash >= opts.max_anchors_per_hash || raw_regions.size() >= raw_cap) break;
            const std::size_t pa = it_a->pos;
            if (pa + k_match > stream_len_a) continue;

            for (const auto* it_b = lo_b; it_b != hi_b; ++it_b)
            {
                if (checked_for_hash >= opts.max_anchors_per_hash || raw_regions.size() >= raw_cap) break;
                const std::size_t pb = it_b->pos;
                if (pb + k_match > stream_len_b) continue;

                if (diagonal_already_covered(raw_regions, pa, pb, k_match))
                {
                    continue;
                }

                bool match = true;
                for (std::size_t t = 0; t < k_match; ++t)
                {
                    if (sym_at(a, pa + t) != sym_at(b, pb + t))
                    {
                        match = false;
                        break;
                    }
                }
                if (!match)
                {
                    continue;
                }

                std::size_t la = pa;
                std::size_t lb = pb;
                while (la > 0 && lb > 0 && sym_at(a, la - 1) == sym_at(b, lb - 1))
                {
                    --la;
                    --lb;
                }

                std::size_t ra = pa + k_match;
                std::size_t rb = pb + k_match;
                while (ra < stream_len_a && rb < stream_len_b && sym_at(a, ra) == sym_at(b, rb))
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

    std::vector<char> cov_a(stream_len_a, 0);
    std::vector<char> cov_b(stream_len_b, 0);
    std::vector<char> raw_match_a(stream_len_a, 0);

    for (const auto& r : raw_regions)
    {
        const std::size_t len = r.a_end - r.a_start;
        for (std::size_t t = 0; t < len; ++t)
        {
            cov_a[r.a_start + t] = 1;
            cov_b[r.b_start + t] = 1;
            if (!ast_mode &&
                r.a_start + t < a.tokens.size() &&
                r.b_start + t < b.tokens.size() &&
                a.raw_token_text(r.a_start + t) == b.raw_token_text(r.b_start + t))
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

    res.coverage_a = (100.0 * static_cast<double>(res.matched_tokens_a)) / static_cast<double>(stream_len_a);
    res.coverage_b = (100.0 * static_cast<double>(res.matched_tokens_b)) / static_cast<double>(stream_len_b);
    res.raw_lexical_match_ratio = (!ast_mode && res.matched_tokens_a > 0)
        ? static_cast<double>(exact_raw_tokens) / static_cast<double>(res.matched_tokens_a)
        : 0.0;

    std::sort(raw_regions.begin(), raw_regions.end(),
              [](const RawRegion& x, const RawRegion& y)
              {
                  if (x.a_start != y.a_start) return x.a_start < y.a_start;
                  if (x.b_start != y.b_start) return x.b_start < y.b_start;
                  return (x.a_end - x.a_start) > (y.a_end - y.a_start);
              });

    // Merge strictly colinear adjacent regions with diagonal drift check so minor
    // renames/edits coalesce cleanly without leaping across unrelated functions.
    std::vector<RawRegion> merged;
    merged.reserve(raw_regions.size());
    for (const auto& next : raw_regions)
    {
        if (merged.empty())
        {
            merged.push_back(next);
            continue;
        }
        auto& curr = merged.back();

        if (next.a_start >= curr.a_start && next.a_end <= curr.a_end &&
            next.b_start >= curr.b_start && next.b_end <= curr.b_end)
        {
            curr.anchor_count += next.anchor_count;
            continue;
        }

        const std::ptrdiff_t gap_a = static_cast<std::ptrdiff_t>(next.a_start) -
                                     static_cast<std::ptrdiff_t>(curr.a_end);
        const std::ptrdiff_t gap_b = static_cast<std::ptrdiff_t>(next.b_start) -
                                     static_cast<std::ptrdiff_t>(curr.b_end);
        const std::ptrdiff_t max_gap = static_cast<std::ptrdiff_t>(opts.max_token_gap);
        const std::ptrdiff_t max_drift = static_cast<std::ptrdiff_t>(opts.max_diagonal_drift);
        const std::ptrdiff_t min_overlap = -std::min<std::ptrdiff_t>(2, static_cast<std::ptrdiff_t>(k_match));

        const bool monotonic = (next.a_start >= curr.a_start && next.b_start >= curr.b_start &&
                                next.a_end >= curr.a_end && next.b_end >= curr.b_end);
        const bool gaps_bounded = (gap_a >= min_overlap && gap_a <= max_gap &&
                                   gap_b >= min_overlap && gap_b <= max_gap);
        const bool colinear = (std::abs(gap_a - gap_b) <= max_drift);

        if (monotonic && gaps_bounded && colinear)
        {
            curr.a_end = std::max(curr.a_end, next.a_end);
            curr.b_end = std::max(curr.b_end, next.b_end);
            curr.anchor_count += next.anchor_count;
        }
        else
        {
            merged.push_back(next);
        }
    }

    if (opts.max_regions > 0 && merged.size() > opts.max_regions)
    {
        merged.resize(opts.max_regions);
    }

    res.regions.reserve(merged.size());
    for (const auto& r : merged)
    {
        MatchedRegion mr;
        mr.anchor_hash = r.anchor_hash;
        mr.a_token_start = r.a_start;
        mr.a_token_end = r.a_end;
        mr.b_token_start = r.b_start;
        mr.b_token_end = r.b_end;
        mr.matched_tokens = std::min(r.a_end - r.a_start, r.b_end - r.b_start);
        mr.anchor_count = r.anchor_count;
        mr.evidence_channel = ast_mode ? "ast" : "token";
        res.longest_region_tokens = std::max(res.longest_region_tokens, mr.matched_tokens);

        if (ast_mode)
        {
            span_for_ast(a, r.a_start, r.a_end, mr.a_offset, mr.a_length,
                         mr.a_start_line, mr.a_start_col, mr.a_end_line, mr.a_end_col);
            span_for_ast(b, r.b_start, r.b_end, mr.b_offset, mr.b_length,
                         mr.b_start_line, mr.b_start_col, mr.b_end_line, mr.b_end_col);
            mr.exact_lexical_match = false;
        }
        else
        {
            span_for_tokens(a, r.a_start, r.a_end, mr.a_offset, mr.a_length,
                            mr.a_start_line, mr.a_start_col, mr.a_end_line, mr.a_end_col);
            span_for_tokens(b, r.b_start, r.b_end, mr.b_offset, mr.b_length,
                            mr.b_start_line, mr.b_start_col, mr.b_end_line, mr.b_end_col);

            bool raw_eq = (r.a_end - r.a_start) == (r.b_end - r.b_start);
            if (raw_eq)
            {
                for (std::size_t t = 0; t < (r.a_end - r.a_start); ++t)
                {
                    if (a.raw_token_text(r.a_start + t) != b.raw_token_text(r.b_start + t))
                    {
                        raw_eq = false;
                        break;
                    }
                }
            }
            mr.exact_lexical_match = raw_eq;
        }

        mr.a_text = safe_utf8_snippet(a.source, mr.a_offset, mr.a_length, opts.max_snippet_bytes);
        mr.b_text = safe_utf8_snippet(b.source, mr.b_offset, mr.b_length, opts.max_snippet_bytes);
        res.regions.push_back(std::move(mr));
    }

    return res;
}

} // namespace

ReconstructionResult reconstruct_matched_regions(const ParsedSource& a,
                                                 const ParsedSource& b,
                                                 const FragmentOptions& opts)
{
    auto token_acc = [](const ParsedSource& s, std::size_t idx) noexcept -> std::string_view
    {
        return s.token_text(idx);
    };
    auto ast_acc = [](const ParsedSource& s, std::size_t idx) noexcept -> std::string_view
    {
        return s.ast_symbol_text(idx);
    };

    if (opts.similarity_mode == SimilarityMode::Ast)
    {
        return reconstruct_channel(
            a, b, a.effective_ast_fp(), b.effective_ast_fp(),
            a.ast_symbols.size(), b.ast_symbols.size(), true, ast_acc, opts);
    }

    auto res = reconstruct_channel(
        a, b, a.effective_token_fp(), b.effective_token_fp(),
        a.tokens.size(), b.tokens.size(), false, token_acc, opts);

    if (res.regions.empty() &&
        opts.similarity_mode == SimilarityMode::Hybrid &&
        !a.effective_ast_fp().set.empty() &&
        !b.effective_ast_fp().set.empty())
    {
        auto ast_res = reconstruct_channel(
            a, b, a.effective_ast_fp(), b.effective_ast_fp(),
            a.ast_symbols.size(), b.ast_symbols.size(), true, ast_acc, opts);
        if (!ast_res.regions.empty())
        {
            return ast_res;
        }
    }

    return res;
}

} // namespace echotrace::fragments
