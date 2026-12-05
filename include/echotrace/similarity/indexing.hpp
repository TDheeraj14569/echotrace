#ifndef ECHOTRACE_SIMILARITY_INDEXING_HPP
#define ECHOTRACE_SIMILARITY_INDEXING_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/core/types.hpp"
#include "echotrace/parsing/document.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace echotrace::indexing
{

/// Language-partitioned inverted fingerprint index.
/// Maintains separate postings tables per Language (and separately for token
/// vs AST streams) so cross-language candidates are never generated.
struct InvertedIndex
{
    struct LanguageIndex
    {
        std::size_t document_count = 0;
        std::unordered_map<std::uint64_t, std::vector<std::size_t>> token_postings;
        std::unordered_map<std::uint64_t, std::vector<std::size_t>> ast_postings;
    };

    std::unordered_map<int, LanguageIndex> by_language;
    std::size_t total_files = 0;
};

struct IndexingOptions
{
    std::size_t min_docs_for_df_prune = 100;
    double max_df_ratio = 0.0; // Disabled by default so mass-copy clusters retain full recall; >0 prunes extreme boilerplate
};

/// Build a language-partitioned inverted index using effective (post-baseline) fingerprints.
InvertedIndex build_index(const std::vector<ParsedSource>& sources,
                          SimilarityMode sim_mode = SimilarityMode::Hybrid);

/// Generate deterministic unique candidate pairs (i, j) with i < j that belong
/// to the same compatible language and share at least [min_shared] fingerprints
/// in at least one active stream (or overall in Hybrid mode).
/// Results are sorted deterministically by (i, j).
std::vector<std::pair<std::size_t, std::size_t>> candidate_pairs(
    const InvertedIndex& index,
    std::size_t min_shared = 1,
    SimilarityMode sim_mode = SimilarityMode::Hybrid,
    const IndexingOptions& indexing_opts = {},
    std::vector<std::string>* warnings = nullptr);

} // namespace echotrace::indexing

#endif // ECHOTRACE_SIMILARITY_INDEXING_HPP
