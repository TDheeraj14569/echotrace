#ifndef ECHOTRACE_ANALYSIS_BASELINE_HPP
#define ECHOTRACE_ANALYSIS_BASELINE_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/parsing/document.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace echotrace::analysis
{

struct BaselineFileInfo
{
    std::string path;
    Language language = Language::Unknown;
    ParseStatus parse_status = ParseStatus::Empty;
    std::size_t token_fingerprints = 0;
    std::size_t ast_fingerprints = 0;
};

struct BaselineCorpus
{
    std::unordered_map<int, std::unordered_set<std::uint64_t>> token_hashes;
    std::unordered_map<int, std::unordered_set<std::uint64_t>> ast_hashes;
    std::vector<BaselineFileInfo> files;
    std::vector<std::string> warnings;

    bool empty() const noexcept { return files.empty(); }
    bool has_language(Language lang) const noexcept
    {
        return token_hashes.find(static_cast<int>(lang)) != token_hashes.end() ||
               ast_hashes.find(static_cast<int>(lang)) != ast_hashes.end();
    }
};

/// Load and parse starter/boilerplate baseline code from [baseline_path]
/// (a single file or directory) using language-specific adapters and [max_file_bytes] guard (0 = unlimited).
BaselineCorpus load_baseline(const std::string& baseline_path,
                             const ParseOptions& parse_opts,
                             std::size_t max_file_bytes = 16ULL * 1024ULL * 1024ULL);

/// Build baseline corpus directly from in-memory parsed baseline sources.
BaselineCorpus build_baseline_from_sources(const std::vector<ParsedSource>& baseline_sources);

/// Suppress matching baseline token, AST, and function fingerprints from [doc],
/// keeping suppression strictly language-specific.
void apply_baseline(ParsedSource& doc, const BaselineCorpus& baseline);

} // namespace echotrace::analysis

#endif // ECHOTRACE_ANALYSIS_BASELINE_HPP
