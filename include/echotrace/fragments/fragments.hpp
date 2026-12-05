#ifndef ECHOTRACE_FRAGMENTS_FRAGMENTS_HPP
#define ECHOTRACE_FRAGMENTS_FRAGMENTS_HPP

#include "echotrace/parsing/document.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace echotrace::fragments
{

/// A reconstructed contiguous (or bounded-gap merged) matching source region
/// linking verified token ranges and UTF-8 source locations across two files.
struct MatchedRegion
{
    std::uint64_t anchor_hash = 0;

    std::size_t a_token_start = 0;
    std::size_t a_token_end = 0; // exclusive
    std::size_t b_token_start = 0;
    std::size_t b_token_end = 0; // exclusive

    std::size_t a_offset = 0;
    std::size_t a_length = 0;
    std::size_t a_start_line = 1;
    std::size_t a_start_col = 1;
    std::size_t a_end_line = 1;
    std::size_t a_end_col = 1;

    std::size_t b_offset = 0;
    std::size_t b_length = 0;
    std::size_t b_start_line = 1;
    std::size_t b_start_col = 1;
    std::size_t b_end_line = 1;
    std::size_t b_end_col = 1;

    std::size_t matched_tokens = 0;
    bool exact_lexical_match = false;
    std::size_t anchor_count = 1;
    std::string evidence_channel = "token"; // "token" | "ast"

    std::string a_text;
    std::string b_text;
};

struct FragmentOptions
{
    std::size_t max_anchors_per_hash = 16;
    std::size_t max_token_gap = 12;
    std::size_t max_diagonal_drift = 8;
    std::size_t max_regions = 64;
    std::size_t max_snippet_bytes = 4096;
    SimilarityMode similarity_mode = SimilarityMode::Hybrid;
};

struct ReconstructionResult
{
    std::vector<MatchedRegion> regions;
    std::size_t matched_tokens_a = 0;
    std::size_t matched_tokens_b = 0;
    double coverage_a = 0.0; // percent [0, 100]
    double coverage_b = 0.0; // percent [0, 100]
    std::size_t longest_region_tokens = 0;
    double raw_lexical_match_ratio = 0.0; // fraction [0, 1] of verified tokens with identical raw text
};

/// Reconstruct explainable matching source regions between [a] and [b].
/// Verifies normalized token sequences at shared fingerprint anchors, extends
/// left and right greedily, deduplicates subsumed spans, merges adjacent regions
/// within [max_token_gap], computes non-double-counted directional token coverage,
/// and sorts deterministically by source order.
ReconstructionResult reconstruct_matched_regions(const ParsedSource& a,
                                                 const ParsedSource& b,
                                                 const FragmentOptions& opts = {});

} // namespace echotrace::fragments

#endif // ECHOTRACE_FRAGMENTS_FRAGMENTS_HPP
