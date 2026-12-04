#ifndef ECHOTRACE_LANGUAGES_ADAPTER_HELPERS_HPP
#define ECHOTRACE_LANGUAGES_ADAPTER_HELPERS_HPP

#include "echotrace/parsing/ts_parser.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace echotrace::parsing::helpers
{

inline TSNode field_child(TSNode node, std::string_view field) noexcept
{
    return ts_node_child_by_field_name(
        node, field.data(), static_cast<uint32_t>(field.size()));
}

inline bool has_named_descendant_type(TSNode node,
                                      std::string_view target1,
                                      std::string_view target2 = {}) noexcept
{
    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i)
    {
        TSNode ch = ts_node_named_child(node, i);
        const std::string_view t = ts_node_type(ch);
        if (t == target1 || (!target2.empty() && t == target2))
        {
            return true;
        }
        if (ts_node_named_child_count(ch) > 0 && has_named_descendant_type(ch, target1, target2))
        {
            return true;
        }
    }
    return false;
}

inline std::string operator_text(TSNode node, const SyntaxTree& tree)
{
    TSNode op = field_child(node, "operator");
    if (!ts_node_is_null(op))
    {
        return std::string(tree.node_text(op));
    }
    return {};
}

inline std::size_t count_parameter_nodes(TSNode params_node) noexcept
{
    if (ts_node_is_null(params_node))
    {
        return 0;
    }
    std::size_t count = 0;
    const uint32_t n = ts_node_named_child_count(params_node);
    for (uint32_t i = 0; i < n; ++i)
    {
        const std::string_view t = ts_node_type(ts_node_named_child(params_node, i));
        if (t != "comment" && t != "line_comment" && t != "block_comment")
        {
            ++count;
        }
    }
    return count;
}

inline std::string find_first_ident_in_declarator(TSNode decl, const SyntaxTree& tree)
{
    if (ts_node_is_null(decl))
    {
        return {};
    }
    const std::string_view t = ts_node_type(decl);
    if (t == "identifier" || t == "field_identifier" ||
        t == "destructor_name" || t == "operator_name" ||
        t == "qualified_identifier")
    {
        if (t == "qualified_identifier")
        {
            TSNode name = field_child(decl, "name");
            if (!ts_node_is_null(name))
            {
                return std::string(tree.node_text(decl));
            }
        }
        return std::string(tree.node_text(decl));
    }
    TSNode inner = field_child(decl, "declarator");
    if (!ts_node_is_null(inner))
    {
        std::string res = find_first_ident_in_declarator(inner, tree);
        if (!res.empty()) return res;
    }
    const uint32_t n = ts_node_named_child_count(decl);
    for (uint32_t i = 0; i < n; ++i)
    {
        TSNode ch = ts_node_named_child(decl, i);
        const std::string_view ct = ts_node_type(ch);
        if (ct == "parameter_list" || ct == "template_argument_list") continue;
        std::string res = find_first_ident_in_declarator(ch, tree);
        if (!res.empty()) return res;
    }
    return {};
}

inline TSNode find_parameter_list_in_declarator(TSNode decl) noexcept
{
    if (ts_node_is_null(decl))
    {
        return {};
    }
    const std::string_view t = ts_node_type(decl);
    if (t == "function_declarator")
    {
        TSNode params = field_child(decl, "parameters");
        if (!ts_node_is_null(params)) return params;
    }
    TSNode inner = field_child(decl, "declarator");
    if (!ts_node_is_null(inner))
    {
        TSNode res = find_parameter_list_in_declarator(inner);
        if (!ts_node_is_null(res)) return res;
    }
    const uint32_t n = ts_node_named_child_count(decl);
    for (uint32_t i = 0; i < n; ++i)
    {
        TSNode res = find_parameter_list_in_declarator(ts_node_named_child(decl, i));
        if (!ts_node_is_null(res)) return res;
    }
    return {};
}

inline std::string qualified_with_scope(std::string_view scope, std::string_view name)
{
    if (scope.empty()) return std::string(name);
    if (name.find("::") != std::string_view::npos) return std::string(name);
    return std::string(scope) + "::" + std::string(name);
}

inline std::string common_canonical_tag(TSNode node,
                                        std::string_view type,
                                        std::string_view field_name,
                                        const SyntaxTree& tree)
{
    (void)field_name;
    if (type == "function_definition" || type == "function_declaration" ||
        type == "method_declaration" || type == "method_definition")
    {
        return "FUNC";
    }
    if (type == "constructor_declaration" || type == "compact_constructor_declaration")
    {
        return "CTOR";
    }
    if (type == "lambda_expression" || type == "arrow_function" ||
        type == "function_expression" || type == "lambda")
    {
        return "LAMBDA";
    }
    if (type == "class_specifier" || type == "class_declaration" ||
        type == "class_definition" || type == "class")
    {
        return "CLASS";
    }
    if (type == "struct_specifier" || type == "union_specifier")
    {
        return "STRUCT";
    }
    if (type == "interface_declaration")
    {
        return "IFACE";
    }
    if (type == "enum_specifier" || type == "enum_declaration")
    {
        return "ENUM";
    }
    if (type == "compound_statement" || type == "block" ||
        type == "statement_block" || type == "constructor_body")
    {
        return "BLOCK";
    }
    if (type == "if_statement") return "IF";
    if (type == "else_clause" || type == "elif_clause") return "ELSE";
    if (type == "for_statement" || type == "for_range_loop" ||
        type == "enhanced_for_statement" || type == "for_in_statement")
    {
        return "FOR";
    }
    if (type == "while_statement") return "WHILE";
    if (type == "do_statement") return "DO";
    if (type == "switch_statement" || type == "switch_expression" ||
        type == "match_statement")
    {
        return "SWITCH";
    }
    if (type == "case_statement" || type == "switch_case" ||
        type == "switch_default" || type == "switch_rule" ||
        type == "case_clause")
    {
        return "CASE";
    }
    if (type == "try_statement" || type == "try_with_resources_statement") return "TRY";
    if (type == "catch_clause" || type == "except_clause") return "CATCH";
    if (type == "with_statement") return "WITH";
    if (type == "return_statement" || type == "co_return_statement") return "RETURN";
    if (type == "throw_statement" || type == "raise_statement") return "THROW";
    if (type == "call_expression" || type == "call" || type == "method_invocation") return "CALL";
    if (type == "subscript_expression" || type == "subscript" || type == "array_access") return "SUBSCRIPT";
    if (type == "field_expression" || type == "member_expression" ||
        type == "field_access" || type == "attribute")
    {
        return "MEMBER";
    }
    if (type == "conditional_expression" || type == "ternary_expression") return "TERNARY";
    if (type == "binary_expression" || type == "binary_operator" ||
        type == "boolean_operator" || type == "comparison_operator")
    {
        const std::string op = operator_text(node, tree);
        return op.empty() ? std::string("BIN") : ("BIN:" + op);
    }
    if (type == "unary_expression" || type == "unary_operator" ||
        type == "update_expression")
    {
        const std::string op = operator_text(node, tree);
        return op.empty() ? std::string("UNARY") : ("UNARY:" + op);
    }
    if (type == "assignment_expression" || type == "assignment" ||
        type == "augmented_assignment" || type == "augmented_assignment_expression")
    {
        const std::string op = operator_text(node, tree);
        return op.empty() ? std::string("ASSIGN") : ("ASSIGN:" + op);
    }
    if (type == "declaration" || type == "lexical_declaration" ||
        type == "variable_declaration" || type == "local_variable_declaration" ||
        type == "field_declaration")
    {
        return "DECL";
    }
    if (type == "parameter_declaration" || type == "formal_parameter" ||
        type == "typed_parameter" || type == "typed_default_parameter" ||
        type == "required_parameter" || type == "optional_parameter")
    {
        return "PARAM";
    }
    return {};
}

} // namespace echotrace::parsing::helpers

#endif // ECHOTRACE_LANGUAGES_ADAPTER_HELPERS_HPP
