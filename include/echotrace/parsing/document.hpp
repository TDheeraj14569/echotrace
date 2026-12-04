#ifndef ECHOTRACE_PARSING_DOCUMENT_HPP
#define ECHOTRACE_PARSING_DOCUMENT_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/core/types.hpp"
#include "echotrace/fingerprint/winnow.hpp"
#include "echotrace/normalization/normalization.hpp"
#include "echotrace/utilities/text.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace echotrace
{

struct ParseOptions
{
    std::size_t k = 5;
    std::size_t window = 4;
    std::size_t ast_k = 5;
    std::size_t ast_window = 4;
    normalization::NormalizationOptions normalization{};
    LanguageDetectionOptions detection{};
};

/// Complete immutable representation of one parsed, analyzed source file.
struct ParsedSource
{
    std::size_t file_id = 0;
    std::string path;
    std::size_t size_bytes = 0;

    Language language = Language::Unknown;
    ParserGrammar grammar = ParserGrammar::Unknown;

    std::string source;
    text::LineIndex line_index;

    ParseStatus parse_status = ParseStatus::Empty;
    std::vector<ParseDiagnostic> diagnostics;
    std::vector<std::string> warnings;

    // Lexical normalized stream
    std::vector<Token> token_spans;
    std::vector<std::string> tokens;
    std::vector<std::string> raw_tokens;
    fingerprint::FingerprintResult token_fp;

    // Canonical AST structural stream
    std::vector<AstSymbol> ast_symbols;
    std::vector<std::string> ast_tokens;
    fingerprint::FingerprintResult ast_fp;

    // Extracted function definitions
    std::vector<FunctionUnit> functions;

    // Effective post-baseline fingerprints & suppression counts
    fingerprint::FingerprintResult effective_token_fp;
    fingerprint::FingerprintResult effective_ast_fp;
    std::size_t baseline_suppressed_token = 0;
    std::size_t baseline_suppressed_ast = 0;

    EvidenceStatus evidence_status = EvidenceStatus::InsufficientEvidence;
    normalization::NormalizationStats norm_stats{};

    bool has_syntax_errors() const noexcept
    {
        return parse_status == ParseStatus::Incomplete || !diagnostics.empty();
    }
};

/// Parse [src] using real Tree-sitter adapter for [lang], building both
/// normalized lexical fingerprints and canonical AST structural fingerprints.
ParsedSource parse_source(std::string_view src,
                          Language lang,
                          std::string_view filename = "",
                          const ParseOptions& opts = {});

} // namespace echotrace

#endif // ECHOTRACE_PARSING_DOCUMENT_HPP
