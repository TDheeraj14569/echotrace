#include "echotrace/parsing/ts_parser.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>

extern "C" {
const TSLanguage* tree_sitter_c(void);
const TSLanguage* tree_sitter_cpp(void);
const TSLanguage* tree_sitter_python(void);
const TSLanguage* tree_sitter_java(void);
const TSLanguage* tree_sitter_javascript(void);
const TSLanguage* tree_sitter_typescript(void);
const TSLanguage* tree_sitter_tsx(void);
}

namespace echotrace::parsing
{

namespace
{

struct ParserDeleter
{
    void operator()(TSParser* p) const noexcept
    {
        if (p) ts_parser_delete(p);
    }
};

constexpr std::size_t kMaxDiagnostics = 64;

void collect_syntax_diagnostics(TSNode root,
                                const SyntaxTree& st,
                                std::vector<ParseDiagnostic>& out)
{
    TSTreeCursor cursor = ts_tree_cursor_new(root);
    bool reached_root = false;

    while (!reached_root)
    {
        TSNode node = ts_tree_cursor_current_node(&cursor);
        if (out.size() >= kMaxDiagnostics)
        {
            break;
        }

        const bool is_err = ts_node_is_error(node);
        const bool is_miss = ts_node_is_missing(node);
        if (is_err || is_miss)
        {
            const auto [off, len] = st.node_byte_span(node);
            std::size_t sl = 1, sc = 1, el = 1, ec = 1;
            st.node_lines(node, sl, sc, el, ec);
            ParseDiagnostic d;
            d.offset = off;
            d.length = len;
            d.line = sl;
            d.column = sc;
            if (is_miss)
            {
                d.message = std::string("missing syntax element '") + ts_node_type(node) + "'";
            }
            else
            {
                d.message = "syntax error in source construct";
            }
            out.push_back(std::move(d));
            // Do not descend inside an ERROR node to avoid diagnostic cascades.
            if (ts_tree_cursor_goto_next_sibling(&cursor)) continue;
        }
        else if (ts_node_has_error(node) && ts_tree_cursor_goto_first_child(&cursor))
        {
            continue;
        }
        else if (ts_tree_cursor_goto_next_sibling(&cursor))
        {
            continue;
        }

        while (true)
        {
            if (!ts_tree_cursor_goto_parent(&cursor))
            {
                reached_root = true;
                break;
            }
            if (ts_tree_cursor_goto_next_sibling(&cursor))
            {
                break;
            }
        }
    }

    ts_tree_cursor_delete(&cursor);
}

} // namespace

const TSLanguage* get_ts_language(ParserGrammar grammar) noexcept
{
    switch (grammar)
    {
    case ParserGrammar::C:          return tree_sitter_c();
    case ParserGrammar::Cpp:        return tree_sitter_cpp();
    case ParserGrammar::Python:     return tree_sitter_python();
    case ParserGrammar::Java:       return tree_sitter_java();
    case ParserGrammar::JavaScript: return tree_sitter_javascript();
    case ParserGrammar::TypeScript: return tree_sitter_typescript();
    case ParserGrammar::Tsx:        return tree_sitter_tsx();
    case ParserGrammar::Unknown:
    default:
        return nullptr;
    }
}

void SyntaxTree::parse_impl(std::string_view src_view, ParserGrammar grammar, SyntaxTree& result)
{
    result.view_ = src_view;
    result.grammar_ = grammar;
    result.bom_offset_ = text::utf8_bom_length(src_view);

    const TSLanguage* ts_lang = get_ts_language(grammar);
    if (!ts_lang)
    {
        result.status_ = ParseStatus::Unsupported;
        return;
    }

    const std::size_t parse_len = src_view.size() - result.bom_offset_;
    if (parse_len > static_cast<std::size_t>(std::numeric_limits<uint32_t>::max()))
    {
        throw std::runtime_error("source file exceeds 4 GiB parser limit");
    }

    std::unique_ptr<TSParser, ParserDeleter> parser(ts_parser_new());
    if (!parser)
    {
        throw std::runtime_error("failed to allocate Tree-sitter parser");
    }
    if (!ts_parser_set_language(parser.get(), ts_lang))
    {
        throw std::runtime_error("Tree-sitter grammar ABI mismatch");
    }

    const char* parse_ptr = src_view.data() + result.bom_offset_;
    result.tree_.reset(ts_parser_parse_string(
        parser.get(), nullptr, parse_ptr, static_cast<uint32_t>(parse_len)));

    if (!result.tree_)
    {
        result.status_ = ParseStatus::Incomplete;
        result.diagnostics_.push_back({"parser returned null syntax tree", 1, 1, 0, 0});
        return;
    }

    TSNode root = ts_tree_root_node(result.tree_.get());
    if (ts_node_has_error(root))
    {
        result.status_ = ParseStatus::Incomplete;
        collect_syntax_diagnostics(root, result, result.diagnostics_);
        if (result.diagnostics_.empty())
        {
            result.diagnostics_.push_back({"syntax error reported by parser", 1, 1, 0, 0});
        }
    }
    else if (ts_node_child_count(root) == 0)
    {
        result.status_ = ParseStatus::Empty;
    }
    else
    {
        result.status_ = ParseStatus::Complete;
    }
}

SyntaxTree SyntaxTree::parse(std::string_view source, ParserGrammar grammar)
{
    SyntaxTree result;
    result.owned_source_ = std::string(source);
    result.owned_line_index_ = text::LineIndex(result.owned_source_);
    parse_impl(result.owned_source_, grammar, result);
    return result;
}

SyntaxTree SyntaxTree::parse_borrowed(std::string_view source,
                                      ParserGrammar grammar,
                                      const text::LineIndex& shared_line_index)
{
    SyntaxTree result;
    result.borrowed_line_index_ = &shared_line_index;
    parse_impl(source, grammar, result);
    return result;
}

TSNode SyntaxTree::root_node() const noexcept
{
    return ts_tree_root_node(tree_.get());
}

std::pair<std::size_t, std::size_t> SyntaxTree::node_byte_span(TSNode node) const noexcept
{
    const std::size_t raw_start = static_cast<std::size_t>(ts_node_start_byte(node));
    const std::size_t raw_end   = static_cast<std::size_t>(ts_node_end_byte(node));
    const std::size_t start = std::min(raw_start + bom_offset_, view_.size());
    const std::size_t end   = std::min(raw_end + bom_offset_, view_.size());
    const std::size_t len   = (end >= start) ? (end - start) : 0;
    return {start, len};
}

std::string_view SyntaxTree::node_text(TSNode node) const noexcept
{
    const auto [off, len] = node_byte_span(node);
    return view_.substr(off, len);
}

void SyntaxTree::node_lines(TSNode node,
                            std::size_t& start_line,
                            std::size_t& start_col,
                            std::size_t& end_line,
                            std::size_t& end_col) const noexcept
{
    const auto [off, len] = node_byte_span(node);
    const auto& idx = line_index();
    const auto [sl, sc] = idx.line_col(off);
    const std::size_t end_pos = (len > 0) ? (off + len) : off;
    const auto [el, ec] = idx.line_col(end_pos);
    start_line = sl;
    start_col = sc;
    end_line = el;
    end_col = ec;
}

} // namespace echotrace::parsing
