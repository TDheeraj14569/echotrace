#ifndef ECHOTRACE_PARSING_TS_PARSER_HPP
#define ECHOTRACE_PARSING_TS_PARSER_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/core/types.hpp"
#include "echotrace/utilities/text.hpp"

#include <tree_sitter/api.h>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace echotrace::parsing
{

/// Return static Tree-sitter language grammar descriptor for [grammar].
/// Returns nullptr for ParserGrammar::Unknown.
const TSLanguage* get_ts_language(ParserGrammar grammar) noexcept;

/// RAII wrapper around a parsed Tree-sitter syntax tree, preserving the
/// original UTF-8 source buffer, BOM offset, line index, and parse diagnostics.
class SyntaxTree
{
public:
    SyntaxTree() = default;

    /// Parse [source] using [grammar]. Never returns null on valid grammar;
    /// syntax errors inside [source] are captured in status() and diagnostics().
    static SyntaxTree parse(std::string_view source, ParserGrammar grammar);

    bool valid() const noexcept { return tree_ != nullptr; }
    TSNode root_node() const noexcept;

    std::string_view source() const noexcept { return source_; }
    std::size_t bom_offset() const noexcept { return bom_offset_; }
    ParserGrammar grammar() const noexcept { return grammar_; }
    ParseStatus status() const noexcept { return status_; }
    const std::vector<ParseDiagnostic>& diagnostics() const noexcept { return diagnostics_; }
    const text::LineIndex& line_index() const noexcept { return line_index_; }

    /// Slice original source text for [node] accounting for UTF-8 BOM offset.
    std::string_view node_text(TSNode node) const noexcept;

    /// Original UTF-8 byte offset and byte length of [node] in source().
    std::pair<std::size_t, std::size_t> node_byte_span(TSNode node) const noexcept;

    /// Source line/col range (1-based) of [node].
    void node_lines(TSNode node,
                    std::size_t& start_line,
                    std::size_t& start_col,
                    std::size_t& end_line,
                    std::size_t& end_col) const noexcept;

private:
    struct TreeDeleter
    {
        void operator()(TSTree* t) const noexcept
        {
            if (t) ts_tree_delete(t);
        }
    };

    std::string source_;
    std::size_t bom_offset_ = 0;
    ParserGrammar grammar_ = ParserGrammar::Unknown;
    ParseStatus status_ = ParseStatus::Empty;
    text::LineIndex line_index_;
    std::vector<ParseDiagnostic> diagnostics_;
    std::unique_ptr<TSTree, TreeDeleter> tree_;
};

} // namespace echotrace::parsing

#endif // ECHOTRACE_PARSING_TS_PARSER_HPP
