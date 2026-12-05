#ifndef ECHOTRACE_CORE_TYPES_HPP
#define ECHOTRACE_CORE_TYPES_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace echotrace
{

/// Per-document interned symbol vocabulary to avoid storing millions of repeated
/// heap strings across normalized token and canonical AST streams.
class SymbolPool
{
public:
    SymbolPool()
    {
        // Reserve ID 0 as empty symbol so default-constructed indices remain valid.
        entries_.emplace_back();
        index_.emplace(std::string{}, std::uint32_t{0});
    }

    std::uint32_t intern(std::string_view text)
    {
        if (text.empty())
        {
            return 0;
        }
        const auto it = index_.find(std::string(text));
        if (it != index_.end())
        {
            return it->second;
        }
        const auto id = static_cast<std::uint32_t>(entries_.size());
        entries_.emplace_back(text);
        index_.emplace(entries_.back(), id);
        return id;
    }

    std::string_view get(std::uint32_t id) const noexcept
    {
        return (id < entries_.size()) ? std::string_view(entries_[id]) : std::string_view{};
    }

    std::size_t size() const noexcept { return entries_.size(); }

    /// Release the lookup hash index once parsing finishes to free per-document memory.
    void freeze() { std::unordered_map<std::string, std::uint32_t>{}.swap(index_); }

private:
    std::vector<std::string> entries_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

/// Compact normalized lexical token retaining exact UTF-8 byte offsets and
/// 1-based line/column positions inside the original source buffer.
struct Token
{
    std::uint32_t sym_id = 0; // Normalized lexeme ID in owning SymbolPool ("V", "N", "L", "T", keyword, op)
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
    std::uint32_t start_line = 1;
    std::uint32_t start_col = 1;
    std::uint32_t end_line = 1;
    std::uint32_t end_col = 1;
};

/// Compact canonical AST structural symbol produced during preorder AST traversal.
struct AstSymbol
{
    std::uint32_t sym_id = 0; // Symbol ID in owning SymbolPool (e.g. "(IF", "BIN:+", ")IF", "V", "N")
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
    std::uint32_t start_line = 1;
    std::uint32_t end_line = 1;
};

/// Explicit parser status so downstream scoring and reporting never mistake
/// unparsed or empty files for valid clones.
enum class ParseStatus
{
    Complete,   // Tree-sitter parsed cleanly with zero syntax errors
    Incomplete, // Parsed with error-recovery nodes present (diagnostics populated)
    Empty,      // File contained no tokens / AST nodes (e.g. blank or comments only)
    Unsupported // Unknown extension or unavailable grammar
};

inline const char* parse_status_name(ParseStatus s) noexcept
{
    switch (s)
    {
    case ParseStatus::Complete:    return "complete";
    case ParseStatus::Incomplete:  return "incomplete";
    case ParseStatus::Empty:       return "empty";
    case ParseStatus::Unsupported: return "unsupported";
    }
    return "unknown";
}

/// Structured syntax diagnostic captured from Tree-sitter ERROR/MISSING nodes.
struct ParseDiagnostic
{
    std::string message;
    std::size_t line = 1;
    std::size_t column = 1;
    std::size_t offset = 0;
    std::size_t length = 0;
};

/// Explicit analytical evidence status distinguishing valid clones from low-evidence cases.
enum class EvidenceStatus
{
    Sufficient,
    InsufficientEvidence,  // Empty, comment-only, parse-failed, or fewer than k tokens without usable signal
    BaselineOnly,          // All fingerprints were suppressed by the starter-code baseline
    IncompatibleLanguages  // Separate languages (e.g., C vs C++, Java vs JS)
};

inline const char* evidence_status_name(EvidenceStatus s) noexcept
{
    switch (s)
    {
    case EvidenceStatus::Sufficient:            return "sufficient";
    case EvidenceStatus::InsufficientEvidence:  return "insufficient_evidence";
    case EvidenceStatus::BaselineOnly:          return "baseline_only";
    case EvidenceStatus::IncompatibleLanguages: return "incompatible_languages";
    }
    return "unknown";
}

/// Similarity scoring strategy requested for an analysis run.
enum class SimilarityMode
{
    Token,
    Ast,
    Hybrid
};

inline const char* similarity_mode_name(SimilarityMode m) noexcept
{
    switch (m)
    {
    case SimilarityMode::Token:  return "token";
    case SimilarityMode::Ast:    return "ast";
    case SimilarityMode::Hybrid: return "hybrid";
    }
    return "hybrid";
}

/// Syntactic clone relationship category derived strictly from deterministic evidence.
/// Type 4 ("semantic clone") is intentionally absent — EchoTrace never makes semantic claims.
enum class CloneType
{
    None,
    Type1, // Exact lexical match ignoring formatting, whitespace, and comments
    Type2, // Identical/equivalent syntactic structure with renamed identifiers and/or literals
    Type3  // Near-miss / partial syntactic similarity (insertions, deletions, modifications, reordered blocks)
};

inline const char* clone_type_name(CloneType t) noexcept
{
    switch (t)
    {
    case CloneType::None:  return "None";
    case CloneType::Type1: return "Type 1";
    case CloneType::Type2: return "Type 2";
    case CloneType::Type3: return "Type 3";
    }
    return "None";
}

/// Extracted concrete function/method/constructor unit with compact fingerprint hashes
/// and a 128-bit raw-lexeme digest for exact Type 1 discrimination without storing token strings.
struct FunctionUnit
{
    std::string name;
    std::string qualified_name;
    std::string kind = "function"; // function | method | constructor | lambda
    bool is_constructor = false;
    std::size_t start_offset = 0;
    std::size_t length = 0;
    std::size_t start_line = 1;
    std::size_t end_line = 1;
    std::size_t param_count = 0;
    bool has_syntax_error = false;

    std::size_t token_count = 0;
    std::uint64_t raw_lexeme_hash1 = 0;
    std::uint64_t raw_lexeme_hash2 = 0;
    std::vector<std::uint64_t> token_fingerprints;
    std::vector<std::uint64_t> ast_fingerprints;
};

} // namespace echotrace

#endif // ECHOTRACE_CORE_TYPES_HPP
