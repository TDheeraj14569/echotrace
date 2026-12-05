#include "test_framework.hpp"
#include "echotrace/parsing/document.hpp"
#include "echotrace/similarity/similarity.hpp"

#include <string>
#include <vector>

using namespace echotrace;

TEST(ParsingCppAndCEdgeCasesAndConstructors)
{
    const std::string cpp_src = R"cpp(
        // Forward declaration must NOT become a FunctionUnit
        int helper(int x);

        class Box {
        public:
            Box(int v) : val_(v) {}
            Box(const Box&) = default; // defaulted constructor has no body -> skip
            int get() const {
                return ((val_ + 1)) * 2;
            }
        private:
            int val_;
        };

        int helper(int x) {
            return x * 3;
        }
    )cpp";

    auto doc = parse_source(cpp_src, Language::Cpp, "box.cpp");
    ASSERT_EQ(static_cast<int>(doc.parse_status), static_cast<int>(ParseStatus::Complete));
    ASSERT_FALSE(doc.has_syntax_errors());
    ASSERT_FALSE(doc.tokens.empty());
    ASSERT_FALSE(doc.ast_symbols.empty());
    ASSERT_FALSE(doc.effective_ast_fp().set.empty());

    // Should extract Box ctor, Box::get method, and helper function (3 concrete definitions, not forward decl or = default)
    ASSERT_EQ(doc.functions.size(), static_cast<std::size_t>(3));
    ASSERT_TRUE(doc.functions[0].is_constructor);
    ASSERT_EQ(doc.functions[1].name, "get");
    ASSERT_EQ(doc.functions[1].kind, "method");
    ASSERT_EQ(doc.functions[2].name, "helper");
    ASSERT_EQ(doc.functions[2].kind, "function");

    // Same file parsed as C -> distinct grammar
    const std::string c_src = R"c(
        int sum_arr(int* a, int n);
        int sum_arr(int* a, int n) {
            int s = 0;
            for (int i = 0; i < n; i++) { s += a[i]; }
            return s;
        }
    )c";
    auto cdoc = parse_source(c_src, Language::C, "sum.c");
    ASSERT_EQ(static_cast<int>(cdoc.parse_status), static_cast<int>(ParseStatus::Complete));
    ASSERT_EQ(cdoc.functions.size(), static_cast<std::size_t>(1));
    ASSERT_EQ(cdoc.functions[0].name, "sum_arr");
    ASSERT_EQ(cdoc.functions[0].param_count, static_cast<std::size_t>(2));
}

TEST(ParsingPythonFStringsDecoratorsIndentationAndNestedDefs)
{
    const std::string py_src = R"py(
# comment ignored
def outer(items):
    """docstring"""
    def inner(x):
        return f"val={x + 1}"
    total = 0
    for item in items:
        if item > 0:
            total += inner_len(item)
    return total

class Worker:
    def __init__(self, rate):
        self.rate = rate
    def run(self, n):
        return n * self.rate
)py";

    auto doc = parse_source(py_src, Language::Python, "worker.py");
    ASSERT_EQ(static_cast<int>(doc.parse_status), static_cast<int>(ParseStatus::Complete));
    ASSERT_FALSE(doc.has_syntax_errors());
    // Functions: outer, inner, __init__, run
    ASSERT_EQ(doc.functions.size(), static_cast<std::size_t>(4));
    ASSERT_EQ(doc.functions[0].name, "outer");
    ASSERT_EQ(doc.functions[1].qualified_name, "outer::inner");
    ASSERT_TRUE(doc.functions[2].is_constructor);
    ASSERT_EQ(doc.functions[3].qualified_name, "Worker::run");
}

TEST(ParsingJavaMethodsConstructorsAndInterfaceExclusion)
{
    const std::string java_src = R"java(
interface Runner {
    void step(int count); // abstract signature without body -> skip
}

class Task implements Runner {
    private int acc = 0;
    public Task(int init) { this.acc = init; }
    @Override
    public void step(int count) {
        for (int i = 0; i < count; i++) {
            this.acc += i;
        }
    }
}
)java";

    auto doc = parse_source(java_src, Language::Java, "Task.java");
    ASSERT_EQ(static_cast<int>(doc.parse_status), static_cast<int>(ParseStatus::Complete));
    ASSERT_FALSE(doc.has_syntax_errors());
    // Should only extract constructor Task and concrete method step (NOT Runner.step interface signature)
    ASSERT_EQ(doc.functions.size(), static_cast<std::size_t>(2));
    ASSERT_TRUE(doc.functions[0].is_constructor);
    ASSERT_EQ(doc.functions[1].qualified_name, "Task::step");
}

TEST(ParsingJavaScriptAndTypeScriptAndTsx)
{
    const std::string js_src = R"js(
// Arrow function and template literal
const greet = (name) => {
    const msg = `hello ${name.toUpperCase()}`;
    return msg ?? "guest";
};
class Greeter {
    constructor(prefix) { this.prefix = prefix; }
    say(x) { return `${this.prefix}:${x}`; }
}
)js";
    auto js_doc = parse_source(js_src, Language::JavaScript, "app.js");
    ASSERT_EQ(static_cast<int>(js_doc.parse_status), static_cast<int>(ParseStatus::Complete));
    ASSERT_EQ(js_doc.functions.size(), static_cast<std::size_t>(3));
    ASSERT_EQ(js_doc.functions[0].name, "greet");
    ASSERT_TRUE(js_doc.functions[1].is_constructor);
    ASSERT_EQ(js_doc.functions[2].name, "say");

    const std::string tsx_src = R"tsx(
interface Props { title: string; }
function Banner({ title }: Props) {
    return <div className="banner"><span>{title}</span></div>;
}
)tsx";
    auto tsx_doc = parse_source(tsx_src, Language::TypeScript, "Banner.tsx");
    ASSERT_EQ(tsx_doc.grammar, ParserGrammar::Tsx);
    ASSERT_EQ(static_cast<int>(tsx_doc.parse_status), static_cast<int>(ParseStatus::Complete));
    ASSERT_EQ(tsx_doc.functions.size(), static_cast<std::size_t>(1));
    ASSERT_EQ(tsx_doc.functions[0].name, "Banner");
}

TEST(AstCanonicalizationSafetyAndPrecedencePreservation)
{
    // Extra redundant parens normalize safely
    auto a = parse_source("int f(int x) { return ((x + 1)) * 2; }", Language::Cpp, "a.cpp");
    auto b = parse_source("int f(int y) { return (y + 1) * 2; }", Language::Cpp, "b.cpp");
    ASSERT_NEAR(sim::jaccard(a.ast_fp().set, b.ast_fp().set), 100.0, 1e-6);

    // Precedence difference MUST NOT become identical
    auto p1 = parse_source("int f(int a, int b, int c) { return (a + b) * c; }", Language::Cpp, "p1.cpp");
    auto p2 = parse_source("int f(int a, int b, int c) { return a + (b * c); }", Language::Cpp, "p2.cpp");
    ASSERT_LT(sim::jaccard(p1.ast_fp().set, p2.ast_fp().set), 99.9);

    // Non-commutative operand reversal or different literal order MUST NOT collapse identically
    auto s1 = parse_source("int f(int a) { return a - 1; }", Language::Cpp, "s1.cpp");
    auto s2 = parse_source("int f(int a) { return 1 - a; }", Language::Cpp, "s2.cpp");
    ASSERT_NE(s1.ast_token_strings(), s2.ast_token_strings());
    ASSERT_LT(sim::jaccard(s1.ast_fp().set, s2.ast_fp().set), 99.9);
}

TEST(ParsingMalformedAndEmptyAndBomUnicode)
{
    // Syntax error must produce Incomplete status and diagnostics
    auto bad = parse_source("int broken( { return ; ", Language::Cpp, "bad.cpp");
    ASSERT_EQ(static_cast<int>(bad.parse_status), static_cast<int>(ParseStatus::Incomplete));
    ASSERT_TRUE(bad.has_syntax_errors());
    ASSERT_FALSE(bad.diagnostics.empty());

    // Comment-only file -> Empty parse status, InsufficientEvidence
    auto comments_only = parse_source("// nothing here\n/* empty */", Language::Cpp, "empty.cpp");
    ASSERT_EQ(static_cast<int>(comments_only.parse_status), static_cast<int>(ParseStatus::Empty));
    ASSERT_EQ(static_cast<int>(comments_only.evidence_status),
              static_cast<int>(EvidenceStatus::InsufficientEvidence));

    // UTF-8 BOM + emoji inside string: offsets match exact byte positions in original source
    const std::string src = "\xEF\xBB\xBF" "int main() {\n    const char* s = \"\xF0\x9F\x9A\x80hi\";\n    return 0;\n}\n";
    auto udoc = parse_source(src, Language::Cpp, "bom.cpp");
    ASSERT_EQ(static_cast<int>(udoc.parse_status), static_cast<int>(ParseStatus::Complete));
    for (const auto& tok : udoc.tokens)
    {
        ASSERT_LE(tok.offset + tok.length, udoc.source.size());
        ASSERT_EQ(udoc.source.substr(tok.offset, tok.length), udoc.raw_token_text(tok));
    }
}

TEST(ParenthesizedDeclaratorPreservedNoNormalizeAndAstBaselineDomain)
{
    // parenthesized_declarator (`int (*fp)(int)`) has distinct semantics from `int *fp(int)`.
    auto d_fp = parse_source("int (*fp)(int x);", Language::Cpp, "fp.cpp");
    auto d_fn = parse_source("int *fp(int x);", Language::Cpp, "fn.cpp");
    ASSERT_NE(d_fp.ast_token_strings(), d_fn.ast_token_strings());

    // --no-normalize disables identifier, literal, type normalization, and paren collapsing.
    ParseOptions raw_opts;
    raw_opts.normalization.collapse_redundant_parens = false;
    raw_opts.normalization.normalize_identifiers = false;
    raw_opts.normalization.normalize_literals = false;
    raw_opts.normalization.normalize_types = false;
    auto r1 = parse_source("int sum_a(int x) { return ((x + 10)); }", Language::Cpp, "r1.cpp", raw_opts);
    auto r2 = parse_source("long sum_b(long y) { return (y + 99); }", Language::Cpp, "r2.cpp", raw_opts);
    ASSERT_LT(sim::jaccard(r1.token_fp().set, r2.token_fp().set), 90.0);

    // Document AST and FunctionUnit AST share kAstDomainTag so starter functions prune cleanly.
    const std::string starter = "int starter_check(int v) { if (v < 0) return -1; return v * 2 + 1; }\n";
    auto base_doc = parse_source(starter, Language::Cpp, "starter.cpp");
    auto sub_doc = parse_source(
        starter + "int custom_work(int n) { int s = 0; for (int i = 0; i < n; ++i) s += i; return s; }\n",
        Language::Cpp, "sub.cpp");
    ASSERT_EQ(sub_doc.functions.size(), static_cast<std::size_t>(2));
    ASSERT_FALSE(sub_doc.functions[0].ast_fingerprints.empty());
    // Manually verify document AST hash overlap matches FunctionUnit AST hashes:
    std::size_t overlap = 0;
    for (const auto h : sub_doc.functions[0].ast_fingerprints)
    {
        if (base_doc.ast_fp().set.contains(h)) ++overlap;
    }
    ASSERT_GT(overlap, static_cast<std::size_t>(0));
}
