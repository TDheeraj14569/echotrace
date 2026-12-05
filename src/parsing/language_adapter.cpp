#include "echotrace/parsing/language_adapter.hpp"
#include "echotrace/fingerprint/hash.hpp"
#include "echotrace/fingerprint/winnow.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace echotrace::parsing
{

namespace
{

bool is_whitespace_only(std::string_view s) noexcept
{
    for (char c : s)
    {
        if (!std::isspace(static_cast<unsigned char>(c)))
        {
            return false;
        }
    }
    return true;
}

bool is_ast_delimiter_punctuation(std::string_view raw) noexcept
{
    return raw == "{" || raw == "}" || raw == "(" || raw == ")" ||
           raw == ";" || raw == ",";
}

// Collapse only redundant expression grouping parentheses `((E))` -> `E`.
// Declarator parentheses `(*fp)(int)` carry binding semantics and must NOT be unwrapped.
bool is_single_paren_wrapper(TSNode node, std::string_view node_type) noexcept
{
    if (node_type != "parenthesized_expression")
    {
        return false;
    }
    return ts_node_named_child_count(node) == 1;
}

void walk_tokens_rec(TSNode node,
                     std::string_view field_name,
                     const SyntaxTree& tree,
                     const LanguageAdapter& adapter,
                     const normalization::NormalizationOptions& norm_opts,
                     SymbolPool& pool,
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

    if (adapter.is_string_literal_node(type) && !adapter.is_interpolated_literal_node(node, type))
    {
        if (len > 0)
        {
            const std::uint32_t sym = norm_opts.normalize_literals
                ? pool.intern("L")
                : pool.intern(tree.node_text(node));
            out.push_back(Token{sym,
                                static_cast<std::uint32_t>(off),
                                static_cast<std::uint32_t>(len),
                                static_cast<std::uint32_t>(sl),
                                static_cast<std::uint32_t>(sc),
                                static_cast<std::uint32_t>(el),
                                static_cast<std::uint32_t>(ec)});
        }
        return;
    }

    if (adapter.is_numeric_literal_node(type))
    {
        if (len > 0)
        {
            const std::uint32_t sym = norm_opts.normalize_literals
                ? pool.intern("N")
                : pool.intern(tree.node_text(node));
            out.push_back(Token{sym,
                                static_cast<std::uint32_t>(off),
                                static_cast<std::uint32_t>(len),
                                static_cast<std::uint32_t>(sl),
                                static_cast<std::uint32_t>(sc),
                                static_cast<std::uint32_t>(el),
                                static_cast<std::uint32_t>(ec)});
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

        std::uint32_t sym = 0;
        if (adapter.is_type_node(type))
        {
            sym = norm_opts.normalize_types ? pool.intern("T") : pool.intern(raw);
        }
        else if (adapter.is_identifier_node(type, field_name))
        {
            if (norm_opts.normalize_identifiers && !adapter.is_keyword_token(raw))
            {
                sym = pool.intern("V");
            }
            else
            {
                sym = pool.intern(raw);
            }
        }
        else if (type == "string_content" || type == "string_fragment" ||
                 type == "escape_sequence" || type == "string_start" || type == "string_end")
        {
            if (type == "string_start" || type == "string_end")
            {
                return;
            }
            sym = norm_opts.normalize_literals ? pool.intern("L") : pool.intern(raw);
        }
        else
        {
            sym = pool.intern(raw);
        }

        out.push_back(Token{sym,
                            static_cast<std::uint32_t>(off),
                            static_cast<std::uint32_t>(len),
                            static_cast<std::uint32_t>(sl),
                            static_cast<std::uint32_t>(sc),
                            static_cast<std::uint32_t>(el),
                            static_cast<std::uint32_t>(ec)});
        return;
    }

    for (uint32_t i = 0; i < child_count; ++i)
    {
        TSNode child = ts_node_child(node, i);
        const char* cname = ts_node_field_name_for_child(node, i);
        walk_tokens_rec(
            child, cname ? std::string_view(cname) : std::string_view{},
            tree, adapter, norm_opts, pool, out);
    }
}

void walk_ast_rec(TSNode node,
                  std::string_view field_name,
                  const SyntaxTree& tree,
                  const LanguageAdapter& adapter,
                  SymbolPool& pool,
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
        out.push_back(AstSymbol{pool.intern("AST_MISSING"),
                                static_cast<std::uint32_t>(off),
                                0U,
                                static_cast<std::uint32_t>(sl),
                                static_cast<std::uint32_t>(el)});
        return;
    }
    if (ts_node_is_error(node))
    {
        out.push_back(AstSymbol{pool.intern("AST_ERROR"),
                                static_cast<std::uint32_t>(off),
                                static_cast<std::uint32_t>(len),
                                static_cast<std::uint32_t>(sl),
                                static_cast<std::uint32_t>(el)});
        return;
    }

    if (is_single_paren_wrapper(node, type))
    {
        TSNode inner = ts_node_named_child(node, 0);
        walk_ast_rec(inner, field_name, tree, adapter, pool, out);
        return;
    }

    if (adapter.is_string_literal_node(type) && !adapter.is_interpolated_literal_node(node, type))
    {
        if (len > 0)
        {
            out.push_back(AstSymbol{pool.intern("L"),
                                    static_cast<std::uint32_t>(off),
                                    static_cast<std::uint32_t>(len),
                                    static_cast<std::uint32_t>(sl),
                                    static_cast<std::uint32_t>(el)});
        }
        return;
    }

    if (adapter.is_numeric_literal_node(type))
    {
        if (len > 0)
        {
            out.push_back(AstSymbol{pool.intern("N"),
                                    static_cast<std::uint32_t>(off),
                                    static_cast<std::uint32_t>(len),
                                    static_cast<std::uint32_t>(sl),
                                    static_cast<std::uint32_t>(el)});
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

        std::uint32_t sym = 0;
        if (adapter.is_type_node(type))
        {
            sym = pool.intern("T");
        }
        else if (adapter.is_identifier_node(type, field_name))
        {
            sym = adapter.is_keyword_token(raw) ? pool.intern(raw) : pool.intern("V");
        }
        else if (type == "string_content" || type == "string_fragment" || type == "escape_sequence")
        {
            sym = pool.intern("L");
        }
        else if (type == "string_start" || type == "string_end")
        {
            return;
        }
        else
        {
            sym = pool.intern(raw);
        }

        out.push_back(AstSymbol{sym,
                                static_cast<std::uint32_t>(off),
                                static_cast<std::uint32_t>(len),
                                static_cast<std::uint32_t>(sl),
                                static_cast<std::uint32_t>(el)});
        return;
    }

    const std::string tag = adapter.canonical_ast_tag(node, type, field_name, tree);
    if (!tag.empty())
    {
        out.push_back(AstSymbol{pool.intern("(" + tag),
                                static_cast<std::uint32_t>(off),
                                static_cast<std::uint32_t>(len),
                                static_cast<std::uint32_t>(sl),
                                static_cast<std::uint32_t>(el)});
    }

    for (uint32_t i = 0; i < child_count; ++i)
    {
        TSNode child = ts_node_child(node, i);
        const char* cname = ts_node_field_name_for_child(node, i);
        walk_ast_rec(child, cname ? std::string_view(cname) : std::string_view{},
                     tree, adapter, pool, out);
    }

    if (!tag.empty())
    {
        out.push_back(AstSymbol{pool.intern(")" + tag),
                                static_cast<std::uint32_t>(off + len),
                                0U,
                                static_cast<std::uint32_t>(el),
                                static_cast<std::uint32_t>(el)});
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

struct FunctionScratch
{
    SymbolPool pool;
    std::vector<Token> raw_tokens;
    std::vector<Token> kept_tokens;
    std::vector<AstSymbol> ast_symbols;
};

void compute_raw_lexeme_digest(std::string_view src,
                               const std::vector<Token>& kept,
                               std::uint64_t& out_h1,
                               std::uint64_t& out_h2) noexcept
{
    std::uint64_t h1 = 14695981039346656037ULL;
    std::uint64_t h2 = 0x9e3779b97f4a7c15ULL;
    for (const auto& tok : kept)
    {
        const std::size_t off = std::min<std::size_t>(tok.offset, src.size());
        const std::size_t len = std::min<std::size_t>(tok.length, src.size() - off);
        const std::string_view lex = src.substr(off, len);
        for (char c : lex)
        {
            const std::uint64_t uc = static_cast<std::uint64_t>(static_cast<unsigned char>(c));
            h1 ^= uc;
            h1 *= 1099511628211ULL;
            h2 = hash::splitmix64(h2 ^ (uc + 0x517cc1b727220a95ULL));
        }
        // Token separator prevents ["ab", "c"] matching ["a", "bc"].
        h1 ^= 0xFFULL;
        h1 *= 1099511628211ULL;
        h2 = hash::splitmix64(h2 ^ static_cast<std::uint64_t>(lex.size() + 17));
    }
    out_h1 = hash::splitmix64(h1 ^ kept.size());
    out_h2 = hash::splitmix64(h2 ^ (kept.size() * 0xbf58476d1ce4e5b9ULL));
}

void walk_functions_rec(TSNode node,
                        const SyntaxTree& tree,
                        const LanguageAdapter& adapter,
                        std::size_t k,
                        std::size_t window,
                        const normalization::NormalizationOptions& norm_opts,
                        std::vector<std::string>& scope_stack,
                        FunctionScratch& scratch,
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
    const bool is_fn = adapter.extract_function_metadata(
        node, type, tree, join_scope(scope_stack), meta, body);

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

        scratch.raw_tokens.clear();
        walk_tokens_rec(node, {}, tree, adapter, norm_opts, scratch.pool, scratch.raw_tokens);

        normalization::NormalizationStats dummy_stats{};
        const auto mask = normalization::keep_mask(scratch.raw_tokens, scratch.pool, norm_opts, dummy_stats);
        scratch.kept_tokens.clear();
        for (std::size_t i = 0; i < scratch.raw_tokens.size(); ++i)
        {
            if (mask[i] != 0)
            {
                scratch.kept_tokens.push_back(scratch.raw_tokens[i]);
            }
        }
        meta.token_count = scratch.kept_tokens.size();
        compute_raw_lexeme_digest(
            tree.source(), scratch.kept_tokens, meta.raw_lexeme_hash1, meta.raw_lexeme_hash2);

        if (!scratch.kept_tokens.empty())
        {
            auto tfp = fingerprint::build_fingerprints_compact(
                scratch.kept_tokens, scratch.pool, k, window, 0);
            meta.token_fingerprints = std::move(tfp.set.data);
        }

        scratch.ast_symbols.clear();
        walk_ast_rec(node, {}, tree, adapter, scratch.pool, scratch.ast_symbols);
        if (!scratch.ast_symbols.empty())
        {
            auto afp = fingerprint::build_fingerprints_compact(
                scratch.ast_symbols, scratch.pool, k, window, fingerprint::kAstDomainTag);
            meta.ast_fingerprints = std::move(afp.set.data);
        }

        const std::string fn_scope = meta.name.empty() ? "<anonymous>" : meta.name;
        out.push_back(std::move(meta));
        scope_stack.push_back(fn_scope);
    }

    const uint32_t child_count = ts_node_child_count(node);
    for (uint32_t i = 0; i < child_count; ++i)
    {
        walk_functions_rec(ts_node_child(node, i), tree, adapter, k, window,
                           norm_opts, scope_stack, scratch, out);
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

std::vector<Token> LanguageAdapter::extract_tokens(
    const SyntaxTree& tree,
    TSNode root,
    SymbolPool& pool,
    const normalization::NormalizationOptions& norm_opts) const
{
    std::vector<Token> tokens;
    if (!tree.valid() || ts_node_is_null(root))
    {
        return tokens;
    }
    walk_tokens_rec(root, {}, tree, *this, norm_opts, pool, tokens);
    return tokens;
}

std::vector<AstSymbol> LanguageAdapter::extract_canonical_ast(
    const SyntaxTree& tree,
    TSNode root,
    SymbolPool& pool) const
{
    std::vector<AstSymbol> ast;
    if (!tree.valid() || ts_node_is_null(root))
    {
        return ast;
    }
    walk_ast_rec(root, {}, tree, *this, pool, ast);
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
    FunctionScratch scratch;
    walk_functions_rec(tree.root_node(), tree, *this, k, window, norm_opts, scope_stack, scratch, out);
    return out;
}

} // namespace echotrace::parsing
