#ifndef ECHOTRACE_PARSING_DOCUMENT_HPP
#define ECHOTRACE_PARSING_DOCUMENT_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/core/types.hpp"
#include "echotrace/fingerprint/winnow.hpp"
#include "echotrace/normalization/normalization.hpp"
#include "echotrace/utilities/text.hpp"

#include <cstddef>
#include <memory>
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

/// Complete parsed, normalized, and fingerprinted representation of one source file.
/// Uses SymbolPool interning and copy-on-write FingerprintResult handles so multi-MB
/// files stay at a low memory multiple of the raw source size.
struct ParsedSource
{
    std::size_t file_id = 0;
    std::string path;
    std::size_t size_bytes = 0;
    std::string source;
    text::LineIndex line_index;
    Language language = Language::Unknown;
    ParserGrammar grammar = ParserGrammar::Unknown;

    ParseStatus parse_status = ParseStatus::Empty;
    EvidenceStatus evidence_status = EvidenceStatus::InsufficientEvidence;
    std::vector<ParseDiagnostic> diagnostics;
    std::vector<std::string> warnings;

    SymbolPool symbol_pool;
    std::vector<Token> tokens;
    std::vector<AstSymbol> ast_symbols;

    normalization::NormalizationStats norm_stats{};

    // Original and baseline-filtered fingerprints stored via shared handles to avoid
    // duplicating multi-hundred-KB fingerprint indices when no baseline is active.
    std::shared_ptr<fingerprint::FingerprintResult> token_fp_ptr;
    std::shared_ptr<fingerprint::FingerprintResult> ast_fp_ptr;
    std::shared_ptr<fingerprint::FingerprintResult> effective_token_fp_ptr;
    std::shared_ptr<fingerprint::FingerprintResult> effective_ast_fp_ptr;

    std::size_t baseline_suppressed_token = 0;
    std::size_t baseline_suppressed_ast = 0;

    std::vector<FunctionUnit> functions;

    static const fingerprint::FingerprintResult& empty_fp() noexcept
    {
        static const fingerprint::FingerprintResult empty{};
        return empty;
    }

    const fingerprint::FingerprintResult& token_fp() const noexcept
    {
        return token_fp_ptr ? *token_fp_ptr : empty_fp();
    }
    const fingerprint::FingerprintResult& ast_fp() const noexcept
    {
        return ast_fp_ptr ? *ast_fp_ptr : empty_fp();
    }
    const fingerprint::FingerprintResult& effective_token_fp() const noexcept
    {
        return effective_token_fp_ptr ? *effective_token_fp_ptr : empty_fp();
    }
    const fingerprint::FingerprintResult& effective_ast_fp() const noexcept
    {
        return effective_ast_fp_ptr ? *effective_ast_fp_ptr : empty_fp();
    }

    std::string_view token_text(std::size_t idx) const noexcept
    {
        return (idx < tokens.size()) ? symbol_pool.get(tokens[idx].sym_id) : std::string_view{};
    }

    std::string_view raw_token_text(const Token& tok) const noexcept
    {
        if (tok.offset >= source.size()) return {};
        const std::size_t len = std::min<std::size_t>(tok.length, source.size() - tok.offset);
        return std::string_view(source).substr(tok.offset, len);
    }

    std::string_view raw_token_text(std::size_t idx) const noexcept
    {
        return (idx < tokens.size()) ? raw_token_text(tokens[idx]) : std::string_view{};
    }

    std::string_view ast_symbol_text(std::size_t idx) const noexcept
    {
        return (idx < ast_symbols.size())
            ? symbol_pool.get(ast_symbols[idx].sym_id)
            : std::string_view{};
    }

    std::vector<std::string> ast_token_strings() const
    {
        std::vector<std::string> out;
        out.reserve(ast_symbols.size());
        for (const auto& s : ast_symbols)
        {
            out.emplace_back(symbol_pool.get(s.sym_id));
        }
        return out;
    }

    bool has_syntax_errors() const noexcept
    {
        return parse_status == ParseStatus::Incomplete || !diagnostics.empty();
    }
};

/// Parse, normalize, fingerprint, and extract function units from [src].
ParsedSource parse_source(std::string_view src,
                          Language lang,
                          std::string_view filename,
                          const ParseOptions& opts = {});

} // namespace echotrace

#endif // ECHOTRACE_PARSING_DOCUMENT_HPP
