#include "echotrace/parsing/document.hpp"
#include "echotrace/parsing/language_adapter.hpp"
#include "echotrace/parsing/ts_parser.hpp"
#include "echotrace/utilities/text.hpp"

#include <utility>

namespace echotrace
{

ParsedSource parse_source(std::string_view src,
                          Language lang,
                          std::string_view filename,
                          const ParseOptions& opts)
{
    ParsedSource out;
    out.path = text::normalize_slashes(filename);
    out.size_bytes = src.size();
    out.source = std::string(src);
    out.language = lang;
    out.line_index = text::LineIndex(out.source);

    if (lang == Language::Unknown)
    {
        out.parse_status = ParseStatus::Unsupported;
        out.evidence_status = EvidenceStatus::InsufficientEvidence;
        out.warnings.push_back("unsupported language for '" + out.path + "'");
        return out;
    }

    if (!text::is_valid_utf8_text(src))
    {
        out.warnings.push_back("invalid UTF-8 or embedded NUL bytes detected in '" + out.path + "'");
    }

    const auto& adapter = parsing::get_language_adapter(lang);
    out.grammar = adapter.select_grammar(filename);

    // Zero-copy parse reusing out.source and out.line_index.
    auto tree = parsing::SyntaxTree::parse_borrowed(out.source, out.grammar, out.line_index);
    out.parse_status = tree.status();
    out.diagnostics = tree.diagnostics();

    if (out.parse_status == ParseStatus::Incomplete)
    {
        out.warnings.push_back("incomplete syntax parse for '" + out.path + "' (" +
                               std::to_string(out.diagnostics.size()) + " diagnostic(s))");
    }

    if (!tree.valid())
    {
        out.evidence_status = EvidenceStatus::InsufficientEvidence;
        return out;
    }

    TSNode root = tree.root_node();
    out.tokens = adapter.extract_tokens(tree, root, out.symbol_pool, opts.normalization);

    normalization::NormalizationStats norm_stats{};
    const auto keep = normalization::keep_mask(
        out.tokens, out.symbol_pool, opts.normalization, norm_stats);
    out.norm_stats = norm_stats;

    std::size_t write_idx = 0;
    for (std::size_t i = 0; i < out.tokens.size(); ++i)
    {
        if (keep[i] != 0)
        {
            if (write_idx != i)
            {
                out.tokens[write_idx] = out.tokens[i];
            }
            ++write_idx;
        }
    }
    out.tokens.resize(write_idx);

    out.ast_symbols = adapter.extract_canonical_ast(tree, root, out.symbol_pool);

    if (out.tokens.empty() && out.ast_symbols.empty() && out.parse_status == ParseStatus::Complete)
    {
        out.parse_status = ParseStatus::Empty;
    }

    if (!out.tokens.empty())
    {
        out.token_fp_ptr = std::make_shared<fingerprint::FingerprintResult>(
            fingerprint::build_fingerprints_compact(
                out.tokens, out.symbol_pool, opts.k, opts.window, 0));
        out.effective_token_fp_ptr = out.token_fp_ptr;
    }

    if (!out.ast_symbols.empty())
    {
        out.ast_fp_ptr = std::make_shared<fingerprint::FingerprintResult>(
            fingerprint::build_fingerprints_compact(
                out.ast_symbols, out.symbol_pool, opts.ast_k, opts.ast_window, fingerprint::kAstDomainTag));
        out.effective_ast_fp_ptr = out.ast_fp_ptr;
    }

    out.functions = adapter.extract_functions(tree, opts.k, opts.window, opts.normalization);

    out.symbol_pool.freeze();
    out.tokens.shrink_to_fit();
    out.ast_symbols.shrink_to_fit();
    out.functions.shrink_to_fit();

    if (out.effective_token_fp().set.empty() && out.effective_ast_fp().set.empty())
    {
        out.evidence_status = EvidenceStatus::InsufficientEvidence;
    }
    else
    {
        out.evidence_status = EvidenceStatus::Sufficient;
    }

    return out;
}

} // namespace echotrace
