#ifndef ECHOTRACE_PARSING_LANGUAGE_ADAPTER_HPP
#define ECHOTRACE_PARSING_LANGUAGE_ADAPTER_HPP

#include "echotrace/core/language.hpp"
#include "echotrace/core/types.hpp"
#include "echotrace/normalization/normalization.hpp"
#include "echotrace/parsing/ts_parser.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace echotrace::parsing
{

/// Language-specific adapter backed by a Tree-sitter grammar.
class LanguageAdapter
{
public:
    virtual ~LanguageAdapter() = default;

    virtual Language language() const noexcept = 0;

    /// Resolve specific ParserGrammar for [filename] (e.g. TypeScript vs TSX).
    virtual ParserGrammar select_grammar(std::string_view filename) const noexcept = 0;

    /// Classification predicates on Tree-sitter node types and field names.
    virtual bool is_comment_node(std::string_view node_type) const noexcept = 0;
    virtual bool is_identifier_node(std::string_view node_type,
                                    std::string_view field_name) const noexcept = 0;
    virtual bool is_type_node(std::string_view node_type) const noexcept = 0;
    virtual bool is_numeric_literal_node(std::string_view node_type) const noexcept = 0;
    virtual bool is_string_literal_node(std::string_view node_type) const noexcept = 0;
    virtual bool is_interpolated_literal_node(TSNode node,
                                              std::string_view node_type) const noexcept = 0;
    virtual bool is_keyword_token(std::string_view text) const noexcept = 0;

    /// Map a named interior AST node to a canonical structural tag (e.g. "FUNC",
    /// "IF", "FOR", "BIN", "CALL") or "" to transparently walk its children.
    virtual std::string canonical_ast_tag(TSNode node,
                                          std::string_view node_type,
                                          std::string_view field_name,
                                          const SyntaxTree& tree) const = 0;

    /// Determine whether [node] represents a concrete function/method/constructor
    /// definition (excluding bodyless forward declarations / signatures).
    virtual bool extract_function_metadata(TSNode node,
                                           std::string_view node_type,
                                           const SyntaxTree& tree,
                                           std::string_view scope_prefix,
                                           FunctionUnit& out_meta,
                                           TSNode& out_body) const = 0;

    /// Scope name pushed onto [scope_prefix] when descending into a class/struct/namespace.
    virtual std::string scope_name_for_node(TSNode node,
                                            std::string_view node_type,
                                            const SyntaxTree& tree) const = 0;

    /// Extract normalized lexical tokens into [pool] over [root], honoring [norm_opts].
    std::vector<Token> extract_tokens(
        const SyntaxTree& tree,
        TSNode root,
        SymbolPool& pool,
        const normalization::NormalizationOptions& norm_opts = {}) const;

    /// Extract canonical AST structural symbol sequence into [pool] over [root].
    std::vector<AstSymbol> extract_canonical_ast(
        const SyntaxTree& tree,
        TSNode root,
        SymbolPool& pool) const;

    /// Extract normalized functions/methods/constructors with both token and AST fingerprints.
    std::vector<FunctionUnit> extract_functions(
        const SyntaxTree& tree,
        std::size_t k,
        std::size_t window,
        const normalization::NormalizationOptions& norm_opts) const;
};

/// Registry lookup returning immutable singleton adapter for [lang].
/// Throws std::invalid_argument for Language::Unknown.
const LanguageAdapter& get_language_adapter(Language lang);

} // namespace echotrace::parsing

#endif // ECHOTRACE_PARSING_LANGUAGE_ADAPTER_HPP
