#include "echotrace/parsing/language_adapter.hpp"
#include "echotrace/utilities/text.hpp"
#include "adapter_helpers.hpp"

#include <unordered_set>

namespace echotrace::parsing
{

namespace
{

class TypeScriptAdapter final : public LanguageAdapter
{
public:
    Language language() const noexcept override { return Language::TypeScript; }

    ParserGrammar select_grammar(std::string_view filename) const noexcept override
    {
        return text::ends_with_any(text::to_lower(filename), {".tsx"})
            ? ParserGrammar::Tsx
            : ParserGrammar::TypeScript;
    }

    bool is_comment_node(std::string_view node_type) const noexcept override
    {
        return node_type == "comment" || node_type == "html_comment";
    }

    bool is_identifier_node(std::string_view node_type,
                            std::string_view /*field_name*/) const noexcept override
    {
        return node_type == "identifier" ||
               node_type == "property_identifier" ||
               node_type == "private_property_identifier" ||
               node_type == "shorthand_property_identifier" ||
               node_type == "shorthand_property_identifier_pattern" ||
               node_type == "statement_identifier";
    }

    bool is_type_node(std::string_view node_type) const noexcept override
    {
        return node_type == "type_identifier" ||
               node_type == "predefined_type" ||
               node_type == "this_type";
    }

    bool is_numeric_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "number";
    }

    bool is_string_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "string" ||
               node_type == "template_string" ||
               node_type == "regex";
    }

    bool is_interpolated_literal_node(TSNode node,
                                      std::string_view node_type) const noexcept override
    {
        if (node_type != "template_string") return false;
        return helpers::has_named_descendant_type(node, "template_substitution");
    }

    bool is_keyword_token(std::string_view text) const noexcept override
    {
        static const std::unordered_set<std::string_view> kws = {
            "abstract", "as", "async", "await", "break", "case", "catch", "class",
            "const", "continue", "debugger", "declare", "default", "delete", "do",
            "else", "enum", "export", "extends", "false", "finally", "for", "from",
            "function", "if", "implements", "import", "in", "infer", "instanceof",
            "interface", "is", "keyof", "let", "namespace", "new", "null", "of",
            "override", "package", "private", "protected", "public", "readonly",
            "return", "satisfies", "static", "super", "switch", "this", "throw",
            "true", "try", "type", "typeof", "undefined", "var", "void", "while",
            "with", "yield"
        };
        return kws.count(text) > 0;
    }

    std::string canonical_ast_tag(TSNode node,
                                  std::string_view node_type,
                                  std::string_view field_name,
                                  const SyntaxTree& tree) const override
    {
        if (node_type == "template_substitution") return "FEXPR";
        if (node_type == "type_alias_declaration") return "TYPE_ALIAS";
        if (node_type == "type_annotation") return "TYPE_ANN";
        if (node_type == "import_statement" || node_type == "export_statement") return "MODULE";
        if (node_type == "jsx_element" || node_type == "jsx_self_closing_element") return "JSX";
        return helpers::common_canonical_tag(node, node_type, field_name, tree);
    }

    std::string scope_name_for_node(TSNode node,
                                    std::string_view node_type,
                                    const SyntaxTree& tree) const override
    {
        if (node_type == "class_declaration" ||
            node_type == "class" ||
            node_type == "internal_module")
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
        // Note: TS interface/abstract/overload declarations are function_signature,
        // method_signature, abstract_method_signature — explicitly excluded.
        const bool is_decl = (node_type == "function_declaration" ||
                              node_type == "generator_function_declaration");
        const bool is_method = (node_type == "method_definition");
        const bool is_arrow = (node_type == "arrow_function");
        if (!is_decl && !is_method && !is_arrow)
        {
            return false;
        }
        TSNode body = helpers::field_child(node, "body");
        if (ts_node_is_null(body))
        {
            return false;
        }

        std::string name;
        if (is_arrow)
        {
            TSNode parent = ts_node_parent(node);
            if (!ts_node_is_null(parent) &&
                std::string_view(ts_node_type(parent)) == "variable_declarator")
            {
                TSNode vname = helpers::field_child(parent, "name");
                if (!ts_node_is_null(vname)) name = std::string(tree.node_text(vname));
            }
            if (name.empty() && std::string_view(ts_node_type(body)) != "statement_block")
            {
                return false;
            }
        }
        else
        {
            TSNode nnode = helpers::field_child(node, "name");
            if (!ts_node_is_null(nnode))
            {
                name = std::string(tree.node_text(nnode));
            }
        }

        TSNode params = helpers::field_child(node, "parameters");
        if (ts_node_is_null(params))
        {
            TSNode single = helpers::field_child(node, "parameter");
            out_meta.param_count = ts_node_is_null(single) ? 0 : 1;
        }
        else
        {
            out_meta.param_count = helpers::count_parameter_nodes(params);
        }

        out_meta.name = name.empty() ? "<anonymous>" : name;
        out_meta.qualified_name = helpers::qualified_with_scope(scope_prefix, out_meta.name);
        out_meta.is_constructor = (is_method && out_meta.name == "constructor");
        if (out_meta.is_constructor)
        {
            out_meta.kind = "constructor";
        }
        else if (is_method)
        {
            out_meta.kind = "method";
        }
        else if (is_arrow)
        {
            out_meta.kind = "lambda";
        }
        else
        {
            out_meta.kind = "function";
        }
        out_body = body;
        return true;
    }
};

} // namespace

const LanguageAdapter& get_typescript_adapter()
{
    static const TypeScriptAdapter instance;
    return instance;
}

} // namespace echotrace::parsing
