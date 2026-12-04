#include "echotrace/parsing/language_adapter.hpp"
#include "adapter_helpers.hpp"

#include <unordered_set>

namespace echotrace::parsing
{

namespace
{

class JavaAdapter final : public LanguageAdapter
{
public:
    Language language() const noexcept override { return Language::Java; }

    ParserGrammar select_grammar(std::string_view /*filename*/) const noexcept override
    {
        return ParserGrammar::Java;
    }

    bool is_comment_node(std::string_view node_type) const noexcept override
    {
        return node_type == "line_comment" || node_type == "block_comment";
    }

    bool is_identifier_node(std::string_view node_type,
                            std::string_view /*field_name*/) const noexcept override
    {
        return node_type == "identifier";
    }

    bool is_type_node(std::string_view node_type) const noexcept override
    {
        return node_type == "type_identifier" ||
               node_type == "void_type" ||
               node_type == "integral_type" ||
               node_type == "floating_point_type" ||
               node_type == "boolean_type";
    }

    bool is_numeric_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "decimal_integer_literal" ||
               node_type == "hex_integer_literal" ||
               node_type == "octal_integer_literal" ||
               node_type == "binary_integer_literal" ||
               node_type == "decimal_floating_point_literal" ||
               node_type == "hex_floating_point_literal";
    }

    bool is_string_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "string_literal" || node_type == "character_literal";
    }

    bool is_interpolated_literal_node(TSNode node,
                                      std::string_view node_type) const noexcept override
    {
        if (node_type != "string_literal") return false;
        return helpers::has_named_descendant_type(node, "string_interpolation");
    }

    bool is_keyword_token(std::string_view text) const noexcept override
    {
        static const std::unordered_set<std::string_view> kws = {
            "abstract", "assert", "break", "case", "catch", "class", "const",
            "continue", "default", "do", "else", "enum", "extends", "final",
            "finally", "for", "goto", "if", "implements", "import", "instanceof",
            "interface", "native", "new", "package", "permits", "private",
            "protected", "public", "record", "return", "sealed", "static",
            "strictfp", "super", "switch", "synchronized", "this", "throw",
            "throws", "transient", "try", "var", "volatile", "while", "yield",
            "true", "false", "null"
        };
        return kws.count(text) > 0;
    }

    std::string canonical_ast_tag(TSNode node,
                                  std::string_view node_type,
                                  std::string_view field_name,
                                  const SyntaxTree& tree) const override
    {
        if (node_type == "marker_annotation" || node_type == "annotation") return "ANNOT";
        if (node_type == "generic_type") return "GENERIC";
        if (node_type == "import_declaration") return "IMPORT";
        if (node_type == "object_creation_expression") return "NEW";
        if (node_type == "string_interpolation") return "FEXPR";
        return helpers::common_canonical_tag(node, node_type, field_name, tree);
    }

    std::string scope_name_for_node(TSNode node,
                                    std::string_view node_type,
                                    const SyntaxTree& tree) const override
    {
        if (node_type == "class_declaration" ||
            node_type == "interface_declaration" ||
            node_type == "record_declaration" ||
            node_type == "enum_declaration")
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
        const bool is_ctor = (node_type == "constructor_declaration" ||
                              node_type == "compact_constructor_declaration");
        const bool is_method = (node_type == "method_declaration");
        if (!is_ctor && !is_method)
        {
            return false;
        }
        TSNode body = helpers::field_child(node, "body");
        if (ts_node_is_null(body))
        {
            return false; // Skip abstract / interface method declarations without body.
        }
        TSNode name = helpers::field_child(node, "name");
        TSNode params = helpers::field_child(node, "parameters");

        out_meta.name = ts_node_is_null(name) ? "<anonymous>" : std::string(tree.node_text(name));
        out_meta.qualified_name = helpers::qualified_with_scope(scope_prefix, out_meta.name);
        out_meta.is_constructor = is_ctor;
        out_meta.kind = is_ctor ? "constructor" : "method";
        out_meta.param_count = helpers::count_parameter_nodes(params);
        out_body = body;
        return true;
    }
};

} // namespace

const LanguageAdapter& get_java_adapter()
{
    static const JavaAdapter instance;
    return instance;
}

} // namespace echotrace::parsing
