#include "echotrace/parsing/language_adapter.hpp"
#include "adapter_helpers.hpp"

#include <unordered_set>

namespace echotrace::parsing
{

namespace
{

class PythonAdapter final : public LanguageAdapter
{
public:
    Language language() const noexcept override { return Language::Python; }

    ParserGrammar select_grammar(std::string_view /*filename*/) const noexcept override
    {
        return ParserGrammar::Python;
    }

    bool is_comment_node(std::string_view node_type) const noexcept override
    {
        return node_type == "comment";
    }

    bool is_identifier_node(std::string_view node_type,
                            std::string_view /*field_name*/) const noexcept override
    {
        return node_type == "identifier";
    }

    bool is_type_node(std::string_view node_type) const noexcept override
    {
        (void)node_type;
        return false;
    }

    bool is_numeric_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "integer" || node_type == "float";
    }

    bool is_string_literal_node(std::string_view node_type) const noexcept override
    {
        return node_type == "string";
    }

    bool is_interpolated_literal_node(TSNode node,
                                      std::string_view node_type) const noexcept override
    {
        if (node_type != "string") return false;
        return helpers::has_named_descendant_type(node, "interpolation");
    }

    bool is_keyword_token(std::string_view text) const noexcept override
    {
        static const std::unordered_set<std::string_view> kws = {
            "False", "None", "True", "and", "as", "assert", "async", "await",
            "break", "class", "continue", "def", "del", "elif", "else", "except",
            "finally", "for", "from", "global", "if", "import", "in", "is",
            "lambda", "match", "case", "nonlocal", "not", "or", "pass", "raise",
            "return", "try", "while", "with", "yield"
        };
        return kws.count(text) > 0;
    }

    std::string canonical_ast_tag(TSNode node,
                                  std::string_view node_type,
                                  std::string_view field_name,
                                  const SyntaxTree& tree) const override
    {
        if (node_type == "decorated_definition") return "DECORATED";
        if (node_type == "decorator") return "DECORATOR";
        if (node_type == "list_comprehension" || node_type == "dictionary_comprehension" ||
            node_type == "set_comprehension" || node_type == "generator_expression")
        {
            return "COMP";
        }
        if (node_type == "import_statement" || node_type == "import_from_statement")
        {
            return "IMPORT";
        }
        if (node_type == "interpolation") return "FEXPR";
        return helpers::common_canonical_tag(node, node_type, field_name, tree);
    }

    std::string scope_name_for_node(TSNode node,
                                    std::string_view node_type,
                                    const SyntaxTree& tree) const override
    {
        if (node_type == "class_definition")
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
        TSNode name = helpers::field_child(node, "name");
        TSNode params = helpers::field_child(node, "parameters");

        out_meta.name = ts_node_is_null(name) ? "<anonymous>" : std::string(tree.node_text(name));
        out_meta.qualified_name = helpers::qualified_with_scope(scope_prefix, out_meta.name);
        out_meta.is_constructor = (out_meta.name == "__init__" || out_meta.name == "__new__");
        if (out_meta.is_constructor)
        {
            out_meta.kind = "constructor";
        }
        else if (!scope_prefix.empty())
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

const LanguageAdapter& get_python_adapter()
{
    static const PythonAdapter instance;
    return instance;
}

} // namespace echotrace::parsing
