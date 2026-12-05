#include "echotrace/parsing/language_adapter.hpp"
#include "adapter_helpers.hpp"

#include <unordered_set>

namespace echotrace::parsing
{

namespace
{

class CAdapter final : public LanguageAdapter
{
public:
    Language language() const noexcept override { return Language::C; }

    ParserGrammar select_grammar(std::string_view /*filename*/) const noexcept override
    {
        return ParserGrammar::C;
    }

    bool is_comment_node(std::string_view node_type) const noexcept override
    {
        return node_type == "comment";
    }

    bool is_identifier_node(std::string_view node_type,
                            std::string_view /*field_name*/) const noexcept override
    {
        return node_type == "identifier" ||
               node_type == "field_identifier" ||
               node_type == "statement_identifier";
    }

    bool is_type_node(std::string_view node_type) const noexcept override
    {
        return node_type == "primitive_type" || node_type == "type_identifier";
    }

    bool is_numeric_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "number_literal";
    }

    bool is_string_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "string_literal" || node_type == "char_literal";
    }

    bool is_interpolated_literal_node(TSNode /*node*/,
                                      std::string_view /*node_type*/) const noexcept override
    {
        return false;
    }

    bool is_keyword_token(std::string_view text) const noexcept override
    {
        static const std::unordered_set<std::string_view> kws = {
            "auto", "break", "case", "const", "continue", "default", "do", "else",
            "enum", "extern", "false", "for", "goto", "if", "inline", "register",
            "restrict", "return", "sizeof", "static", "struct", "switch", "true",
            "typedef", "union", "volatile", "while", "_Alignas", "_Alignof",
            "_Atomic", "_Bool", "_Complex", "_Generic", "_Noreturn", "_Static_assert",
            "_Thread_local", "NULL"
        };
        return kws.count(text) > 0;
    }

    std::string canonical_ast_tag(TSNode node,
                                  std::string_view node_type,
                                  std::string_view field_name,
                                  const SyntaxTree& tree) const override
    {
        if (node_type == "pointer_declarator") return "PTR_DECL";
        if (node_type == "function_declarator") return "FN_DECL";
        if (node_type == "parenthesized_declarator") return "PAREN_DECL";
        if (node_type == "pointer_expression" || node_type == "cast_expression" ||
            node_type == "sizeof_expression" || node_type == "preproc_include" ||
            node_type == "preproc_def" || node_type == "preproc_function_def")
        {
            if (node_type == "pointer_expression") return "PTR";
            if (node_type == "cast_expression") return "CAST";
            if (node_type == "sizeof_expression") return "SIZEOF";
            return "PREPROC";
        }
        return helpers::common_canonical_tag(node, node_type, field_name, tree);
    }

    std::string scope_name_for_node(TSNode node,
                                    std::string_view node_type,
                                    const SyntaxTree& tree) const override
    {
        if (node_type == "struct_specifier" || node_type == "union_specifier")
        {
            TSNode name = helpers::field_child(node, "name");
            if (!ts_node_is_null(name))
            {
                return std::string(tree.node_text(name));
            }
        }
        return {};
    }

    bool extract_function_metadata(TSNode node,
                                   std::string_view node_type,
                                   const SyntaxTree& tree,
                                   std::string_view scope_prefix,
                                   FunctionUnit& out_meta,
                                   TSNode& out_body) const override
    {
        if (node_type != "function_definition")
        {
            return false;
        }
        TSNode body = helpers::field_child(node, "body");
        if (ts_node_is_null(body))
        {
            return false;
        }
        TSNode decl = helpers::field_child(node, "declarator");
        const std::string fn_name = helpers::find_first_ident_in_declarator(decl, tree);
        TSNode params = helpers::find_parameter_list_in_declarator(decl);

        out_meta.name = fn_name.empty() ? "<anonymous>" : fn_name;
        out_meta.qualified_name = helpers::qualified_with_scope(scope_prefix, out_meta.name);
        out_meta.kind = "function";
        out_meta.param_count = helpers::count_parameter_nodes(params);
        out_meta.is_constructor = false;
        out_body = body;
        return true;
    }
};

} // namespace

const LanguageAdapter& get_c_adapter()
{
    static const CAdapter instance;
    return instance;
}

} // namespace echotrace::parsing
