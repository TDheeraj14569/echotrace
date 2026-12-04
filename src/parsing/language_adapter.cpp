#include "echotrace/parsing/language_adapter.hpp"
#include "echotrace/fingerprint/winnow.hpp"
#include "echotrace/utilities/text.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace echotrace::parsing
{

namespace
{

bool is_whitespace_only(std::string_view sv) noexcept
{
    for (char c : sv)
    {
        if (!std::isspace(static_cast<unsigned char>(c)))
        {
            return false;
        }
    }
    return true;
}

bool is_ast_delimiter_punctuation(std::string_view sv) noexcept
{
    return sv == ";" || sv == "," || sv == "(" || sv == ")" ||
           sv == "{" || sv == "}" || sv == "[" || sv == "]" || sv == ":";
}

bool is_single_paren_wrapper(TSNode node, std::string_view node_type) noexcept
{
    if (node_type != "parenthesized_expression" &&
        node_type != "parenthesized_declarator")
    {
        return false;
    }
    return ts_node_named_child_count(node) == 1;
}

void walk_tokens_rec(TSNode node,
                     std::string_view field_name,
                     const SyntaxTree& tree,
                     const LanguageAdapter& adapter,
                     std::vector<Token>& out)
{
    if (ts_node_is_null(node) || ts_node_is_missing(node))
    {
        return;
    }

    const std::string_view type = ts_node_type(node);
    if (adapter.is_comment_node(type))
    {
        return;
    }

    const auto [off, len] = tree.node_byte_span(node);
    std::size_t sl = 1, sc = 1, el = 1, ec = 1;
    tree.node_lines(node, sl, sc, el, ec);

    // Non-interpolated string / char / regex literal collapses to a single "L" token.
    if (adapter.is_string_literal_node(type) && !adapter.is_interpolated_literal_node(node, type))
    {
        if (len > 0)
        {
            std::string raw(tree.node_text(node));
            out.push_back(Token{"L", std::move(raw), off, len, sl, sc, el, ec});
        }
        return;
    }

    if (adapter.is_numeric_literal_node(type))
    {
        if (len > 0)
        {
            std::string raw(tree.node_text(node));
            out.push_back(Token{"N", std::move(raw), off, len, sl, sc, el, ec});
        }
        return;
    }

    const uint32_t child_count = ts_node_child_count(node);
    if (child_count == 0)
    {
        if (len == 0)
        {
            return;
        }
        const std::string_view raw = tree.node_text(node);
        if (is_whitespace_only(raw))
        {
            return;
        }

        std::string norm;
        if (adapter.is_type_node(type))
        {
            norm = "T";
        }
        else if (adapter.is_identifier_node(type, field_name))
        {
            norm = adapter.is_keyword_token(raw) ? std::string(raw) : std::string("V");
        }
        else if (type == "string_content" || type == "string_fragment" ||
                 type == "escape_sequence" || type == "string_start" || type == "string_end")
        {
            // Literal fragments inside interpolated template/f-strings normalize to "L"
            // while still allowing nested ${...} / {...} expressions to emit real tokens.
            if (type == "string_start" || type == "string_end")
            {
                return;
            }
            norm = "L";
        }
        else
        {
            norm = std::string(raw);
        }

        out.push_back(Token{std::move(norm), std::string(raw), off, len, sl, sc, el, ec});
        return;
    }

    for (uint32_t i = 0; i < child_count; ++i)
    {
        TSNode child = ts_node_child(node, i);
        const char* cname = ts_node_field_name_for_child(node, i);
        walk_tokens_rec(child, cname ? std::string_view(cname) : std::string_view{}, tree, adapter, out);
    }
}

void walk_ast_rec(TSNode node,
                  std::string_view field_name,
                  const SyntaxTree& tree,
                  const LanguageAdapter& adapter,
                  std::vector<AstSymbol>& out)
{
    if (ts_node_is_null(node))
    {
        return;
    }

    const std::string_view type = ts_node_type(node);
    if (adapter.is_comment_node(type))
    {
        return;
    }

    const auto [off, len] = tree.node_byte_span(node);
    std::size_t sl = 1, sc = 1, el = 1, ec = 1;
    tree.node_lines(node, sl, sc, el, ec);

    if (ts_node_is_missing(node))
    {
        out.push_back(AstSymbol{"AST_MISSING", off, 0, sl, el});
        return;
    }
    if (ts_node_is_error(node))
    {
        out.push_back(AstSymbol{"AST_ERROR", off, len, sl, el});
        return;
    }

    // Safely unwrap redundant single-operand parentheses: ((x)) -> x while keeping binary tree structure.
    if (is_single_paren_wrapper(node, type))
    {
        TSNode inner = ts_node_named_child(node, 0);
        walk_ast_rec(inner, field_name, tree, adapter, out);
        return;
    }

    if (adapter.is_string_literal_node(type) && !adapter.is_interpolated_literal_node(node, type))
    {
        if (len > 0)
        {
            out.push_back(AstSymbol{"L", off, len, sl, el});
        }
        return;
    }

    if (adapter.is_numeric_literal_node(type))
    {
        if (len > 0)
        {
            out.push_back(AstSymbol{"N", off, len, sl, el});
        }
        return;
    }

    const uint32_t child_count = ts_node_child_count(node);
    if (child_count == 0)
    {
        if (len == 0)
        {
            return;
        }
        const std::string_view raw = tree.node_text(node);
        if (is_whitespace_only(raw) || is_ast_delimiter_punctuation(raw))
        {
            return;
        }

        if (adapter.is_type_node(type))
        {
            out.push_back(AstSymbol{"T", off, len, sl, el});
        }
        else if (adapter.is_identifier_node(type, field_name))
        {
            std::string sym = adapter.is_keyword_token(raw) ? std::string(raw) : std::string("V");
            out.push_back(AstSymbol{std::move(sym), off, len, sl, el});
        }
        else if (type == "string_content" || type == "string_fragment" || type == "escape_sequence")
        {
            out.push_back(AstSymbol{"L", off, len, sl, el});
        }
        else if (type == "string_start" || type == "string_end")
        {
            return;
        }
        else
        {
            out.push_back(AstSymbol{std::string(raw), off, len, sl, el});
        }
        return;
    }

    const std::string tag = adapter.canonical_ast_tag(node, type, field_name, tree);
    if (!tag.empty())
    {
        out.push_back(AstSymbol{"(" + tag, off, len, sl, el});
    }

    for (uint32_t i = 0; i < child_count; ++i)
    {
        TSNode child = ts_node_child(node, i);
        const char* cname = ts_node_field_name_for_child(node, i);
        walk_ast_rec(child, cname ? std::string_view(cname) : std::string_view{}, tree, adapter, out);
    }

    if (!tag.empty())
    {
        out.push_back(AstSymbol{")" + tag, off + len, 0, el, el});
    }
}

std::string join_scope(const std::vector<std::string>& scopes)
{
    std::string out;
    for (std::size_t i = 0; i < scopes.size(); ++i)
    {
        if (i > 0) out += "::";
        out += scopes[i];
    }
    return out;
}

void walk_functions_rec(TSNode node,
                        const SyntaxTree& tree,
                        const LanguageAdapter& adapter,
                        std::size_t k,
                        std::size_t window,
                        const normalization::NormalizationOptions& norm_opts,
                        std::vector<std::string>& scope_stack,
                        std::vector<FunctionUnit>& out)
{
    if (ts_node_is_null(node))
    {
        return;
    }

    const std::string_view type = ts_node_type(node);
    const std::string pushed_scope = adapter.scope_name_for_node(node, type, tree);
    if (!pushed_scope.empty())
    {
        scope_stack.push_back(pushed_scope);
    }

    FunctionUnit meta;
    TSNode body{};
    bool is_fn = adapter.extract_function_metadata(
        node, type, tree, join_scope(scope_stack), meta, body);

    std::string fn_scope;
    if (is_fn)
    {
        const auto [off, len] = tree.node_byte_span(node);
        std::size_t sl = 1, sc = 1, el = 1, ec = 1;
        tree.node_lines(node, sl, sc, el, ec);
        meta.start_offset = off;
        meta.length = len;
        meta.start_line = sl;
        meta.end_line = el;
        meta.has_syntax_error = ts_node_has_error(node);

        // Tokenize and canonicalize AST across the full function definition node
        // (preserving parameter count, modifiers, and body structure).
        auto toks = adapter.extract_tokens(tree, node);
        std::vector<std::string> norm_texts;
        norm_texts.reserve(toks.size());
        for (const auto& t : toks)
        {
            norm_texts.push_back(t.text);
        }
        normalization::NormalizationStats dummy_stats{};
        const auto mask = normalization::keep_mask(norm_texts, norm_opts, dummy_stats);
        for (std::size_t i = 0; i < toks.size(); ++i)
        {
            if (mask[i] != 0)
            {
                meta.tokens.push_back(toks[i].text);
                meta.raw_tokens.push_back(toks[i].raw_text);
            }
        }

        auto ast = adapter.extract_canonical_ast(tree, node);
        meta.ast_symbols.reserve(ast.size());
        for (const auto& a : ast)
        {
            meta.ast_symbols.push_back(a.symbol);
        }

        if (!meta.tokens.empty())
        {
            auto tfp = fingerprint::build_fingerprints(meta.tokens, k, window, 0);
            meta.token_fingerprints.assign(tfp.set.begin(), tfp.set.end());
            std::sort(meta.token_fingerprints.begin(), meta.token_fingerprints.end());
        }
        if (!meta.ast_symbols.empty())
        {
            auto afp = fingerprint::build_fingerprints(meta.ast_symbols, k, window, 0x415354ULL);
            meta.ast_fingerprints.assign(afp.set.begin(), afp.set.end());
            std::sort(meta.ast_fingerprints.begin(), meta.ast_fingerprints.end());
        }

        out.push_back(meta);
        fn_scope = meta.name.empty() ? "<anonymous>" : meta.name;
        scope_stack.push_back(fn_scope);
    }

    const uint32_t child_count = ts_node_child_count(node);
    for (uint32_t i = 0; i < child_count; ++i)
    {
        walk_functions_rec(ts_node_child(node, i), tree, adapter, k, window, norm_opts, scope_stack, out);
    }

    if (is_fn)
    {
        scope_stack.pop_back();
    }
    if (!pushed_scope.empty())
    {
        scope_stack.pop_back();
    }
}

} // namespace

std::vector<Token> LanguageAdapter::extract_tokens(const SyntaxTree& tree, TSNode root) const
{
    std::vector<Token> tokens;
    if (!tree.valid() || ts_node_is_null(root))
    {
        return tokens;
    }
    walk_tokens_rec(root, {}, tree, *this, tokens);
    return tokens;
}

std::vector<AstSymbol> LanguageAdapter::extract_canonical_ast(const SyntaxTree& tree, TSNode root) const
{
    std::vector<AstSymbol> ast;
    if (!tree.valid() || ts_node_is_null(root))
    {
        return ast;
    }
    walk_ast_rec(root, {}, tree, *this, ast);
    return ast;
}

std::vector<FunctionUnit> LanguageAdapter::extract_functions(
    const SyntaxTree& tree,
    std::size_t k,
    std::size_t window,
    const normalization::NormalizationOptions& norm_opts) const
{
    std::vector<FunctionUnit> out;
    if (!tree.valid())
    {
        return out;
    }
    std::vector<std::string> scope_stack;
    walk_functions_rec(tree.root_node(), tree, *this, k, window, norm_opts, scope_stack, out);
    return out;
}

} // namespace echotrace::parsing
