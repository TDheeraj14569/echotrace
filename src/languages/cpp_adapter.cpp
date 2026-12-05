#include "echotrace/parsing/language_adapter.hpp"
#include "adapter_helpers.hpp"

#include <unordered_set>

namespace echotrace::parsing
{

namespace
{

bool has_default_or_delete_clause(TSNode fn_node) noexcept
{
    const uint32_t n = ts_node_named_child_count(fn_node);
    for (uint32_t i = 0; i < n; ++i)
    {
        const std::string_view t = ts_node_type(ts_node_named_child(fn_node, i));
        if (t == "default_method_clause" || t == "delete_method_clause")
        {
            return true;
        }
    }
    return false;
}

class CppAdapter final : public LanguageAdapter
{
public:
    Language language() const noexcept override { return Language::Cpp; }

    ParserGrammar select_grammar(std::string_view /*filename*/) const noexcept override
    {
        return ParserGrammar::Cpp;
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
               node_type == "statement_identifier" ||
               node_type == "namespace_identifier";
    }

    bool is_type_node(std::string_view node_type) const noexcept override
    {
        return node_type == "primitive_type" ||
               node_type == "type_identifier" ||
               node_type == "auto";
    }

    bool is_numeric_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "number_literal";
    }

    bool is_string_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "string_literal" ||
               node_type == "raw_string_literal" ||
               node_type == "char_literal";
    }

    bool is_interpolated_literal_node(TSNode /*node*/,
                                      std::string_view /*node_type*/) const noexcept override
    {
        return false;
    }

    bool is_keyword_token(std::string_view text) const noexcept override
    {
        static const std::unordered_set<std::string_view> kws = {
            "alignas", "alignof", "and", "asm", "auto", "break", "case", "catch",
            "class", "concept", "const", "consteval", "constexpr", "constinit",
            "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype",
            "default", "delete", "do", "dynamic_cast", "else", "enum", "explicit",
            "export", "extern", "false", "for", "friend", "goto", "if", "inline",
            "mutable", "namespace", "new", "noexcept", "not", "nullptr", "operator",
            "or", "override", "final", "private", "protected", "public", "register",
            "reinterpret_cast", "requires", "return", "sizeof", "static",
            "static_assert", "static_cast", "struct", "switch", "template", "this",
            "thread_local", "throw", "true", "try", "typedef", "typeid", "typename",
            "union", "using", "virtual", "volatile", "while", "xor"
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
        if (node_type == "template_declaration") return "TEMPLATE";
        if (node_type == "namespace_definition") return "NAMESPACE";
        if (node_type == "new_expression") return "NEW";
        if (node_type == "delete_expression") return "DELETE";
        if (node_type == "cast_expression" || node_type == "static_cast" ||
            node_type == "dynamic_cast" || node_type == "reinterpret_cast")
        {
            return "CAST";
        }
        if (node_type == "preproc_include" || node_type == "preproc_def" ||
            node_type == "preproc_function_def")
        {
            return "PREPROC";
        }
        return helpers::common_canonical_tag(node, node_type, field_name, tree);
    }

    std::string scope_name_for_node(TSNode node,
                                    std::string_view node_type,
                                    const SyntaxTree& tree) const override
    {
        if (node_type == "class_specifier" ||
            node_type == "struct_specifier" ||
            node_type == "namespace_definition")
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
        if (has_default_or_delete_clause(node))
        {
            return false;
        }
        TSNode body = helpers::field_child(node, "body");
        if (ts_node_is_null(body))
        {
            return false;
        }

        TSNode type_node = helpers::field_child(node, "type");
        TSNode decl = helpers::field_child(node, "declarator");
        const std::string fn_name = helpers::find_first_ident_in_declarator(decl, tree);
        TSNode params = helpers::find_parameter_list_in_declarator(decl);

        // Constructors/destructors lack a return type field in Tree-sitter C++.
        const bool is_ctor_or_dtor = ts_node_is_null(type_node);
        const bool is_dtor = !fn_name.empty() && fn_name.find('~') != std::string::npos;

        out_meta.name = fn_name.empty() ? "<anonymous>" : fn_name;
        out_meta.qualified_name = helpers::qualified_with_scope(scope_prefix, out_meta.name);
        out_meta.is_constructor = is_ctor_or_dtor && !is_dtor;
        if (out_meta.is_constructor)
        {
            out_meta.kind = "constructor";
        }
        else if (!scope_prefix.empty() || fn_name.find("::") != std::string::npos)
        {
            out_meta.kind = "method";
        }
        else
        {
            out_meta.kind = "function";
        }
        out_meta.param_count = helpers::count_parameter_nodes(params);
        out_body = body;
        return true;
    }
};

} // namespace

const LanguageAdapter& get_cpp_adapter()
{
    static const CppAdapter instance;
    return instance;
}

} // namespace echotrace::parsing
