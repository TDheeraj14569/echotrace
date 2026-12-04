#ifndef ECHOTRACE_CORE_TYPES_HPP
#define ECHOTRACE_CORE_TYPES_HPP

#include "echotrace/core/language.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace echotrace
{

/// Token plus original UTF-8 byte offset span and 1-based line/column positions.
struct Token
{
    std::string text;          // Normalized token symbol (e.g. "V", "T", "N", "L", keyword, op)
    std::string raw_text;      // Original raw lexeme for Type 1 vs Type 2 clone classification
    std::size_t offset = 0;    // UTF-8 byte offset in source
    std::size_t length = 0;    // UTF-8 byte length in source
    std::size_t start_line = 1;
    std::size_t start_col = 1; // 1-based UTF-8 byte/char offset on line
    std::size_t end_line = 1;
    std::size_t end_col = 1;
};

/// Canonical AST token/symbol paired with its originating source byte span.
struct AstSymbol
{
    std::string symbol;
    std::size_t offset = 0;
    std::size_t length = 0;
    std::size_t start_line = 1;
    std::size_t end_line = 1;
};

/// Completeness status of Tree-sitter syntax parsing.
enum class ParseStatus
{
    Complete,
    Incomplete, // Syntax errors or missing recovery nodes encountered
    Empty,      // File contained no tokens / AST nodes (e.g. blank or comments only)
    Unsupported
};

inline const char* parse_status_name(ParseStatus s)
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

/// Diagnostic emitted by Tree-sitter parse tree inspection.
struct ParseDiagnostic
{
    std::string message;
    std::size_t line = 1;
    std::size_t column = 1;
    std::size_t offset = 0;
    std::size_t length = 0;
};

/// Evidence sufficiency state for a document or comparison pair.
enum class EvidenceStatus
{
    Sufficient,
    InsufficientEvidence,
    BaselineOnly,
    IncompatibleLanguages
};

inline const char* evidence_status_name(EvidenceStatus s)
{
    switch (s)
    {
    case EvidenceStatus::Sufficient:            return "sufficient";
    case EvidenceStatus::InsufficientEvidence:  return "insufficient_evidence";
    case EvidenceStatus::BaselineOnly:          return "baseline_only";
    case EvidenceStatus::IncompatibleLanguages: return "incompatible_languages";
    }
    return "insufficient_evidence";
}

/// Similarity scoring mode.
enum class SimilarityMode
{
    Token,
    Ast,
    Hybrid
};

inline const char* similarity_mode_name(SimilarityMode m)
{
    switch (m)
    {
    case SimilarityMode::Token:  return "token";
    case SimilarityMode::Ast:    return "ast";
    case SimilarityMode::Hybrid: return "hybrid";
    }
    return "hybrid";
}

/// Clone engineering classification (strictly scoped to syntactic evidence; never Type 4).
enum class CloneType
{
    None,
    Type1, // Identical lexical sequence aside from whitespace and comments
    Type2, // Structural clone with renamed identifiers and/or modified literals
    Type3  // Near-miss clone with modifications, insertions, deletions, or partial reuse
};

inline const char* clone_type_name(CloneType t)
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

/// Extracted function, method, or constructor unit from AST boundaries.
struct FunctionUnit
{
    std::string name;
    std::string qualified_name;
    std::string kind = "function"; // "function", "method", "constructor", "lambda"
    std::size_t param_count = 0;
    bool is_constructor = false;

    std::size_t start_offset = 0;
    std::size_t length = 0;
    std::size_t start_line = 1;
    std::size_t end_line = 1;

    std::vector<std::string> tokens;
    std::vector<std::string> raw_tokens;
    std::vector<std::string> ast_symbols;
    std::vector<std::uint64_t> token_fingerprints;
    std::vector<std::uint64_t> ast_fingerprints;
    bool has_syntax_error = false;
};

} // namespace echotrace

#endif // ECHOTRACE_CORE_TYPES_HPP
