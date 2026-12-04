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

    auto tree = parsing::SyntaxTree::parse(src, out.grammar);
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
    auto raw_tok_spans = adapter.extract_tokens(tree, root);

    std::vector<std::string> texts;
    texts.reserve(raw_tok_spans.size());
    for (const auto& t : raw_tok_spans)
    {
        texts.push_back(t.text);
    }

    normalization::NormalizationStats norm_stats{};
    const auto keep = normalization::keep_mask(texts, opts.normalization, norm_stats);
    out.norm_stats = norm_stats;

    out.token_spans.reserve(raw_tok_spans.size());
    out.tokens.reserve(raw_tok_spans.size());
    out.raw_tokens.reserve(raw_tok_spans.size());
    for (std::size_t i = 0; i < raw_tok_spans.size(); ++i)
    {
        if (keep[i] != 0)
        {
            out.tokens.push_back(raw_tok_spans[i].text);
            out.raw_tokens.push_back(raw_tok_spans[i].raw_text);
            out.token_spans.push_back(std::move(raw_tok_spans[i]));
        }
    }

    out.ast_symbols = adapter.extract_canonical_ast(tree, root);
    out.ast_tokens.reserve(out.ast_symbols.size());
    for (const auto& sym : out.ast_symbols)
    {
        out.ast_tokens.push_back(sym.symbol);
    }

    // If a file only contained comments/whitespace, normalize status to Empty when no
    // tokens and no AST symbols were produced.
    if (out.tokens.empty() && out.ast_tokens.empty() && out.parse_status == ParseStatus::Complete)
    {
        out.parse_status = ParseStatus::Empty;
    }

    if (!out.tokens.empty())
    {
        out.token_fp = fingerprint::build_fingerprints(out.tokens, opts.k, opts.window, 0);
        out.effective_token_fp = out.token_fp;
    }

    if (!out.ast_tokens.empty())
    {
        out.ast_fp = fingerprint::build_fingerprints(
            out.ast_tokens, opts.ast_k, opts.ast_window, 0x4153545F54524545ULL);
        out.effective_ast_fp = out.ast_fp;
    }

    out.functions = adapter.extract_functions(tree, opts.k, opts.window, opts.normalization);

    if (out.effective_token_fp.set.empty() && out.effective_ast_fp.set.empty())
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
