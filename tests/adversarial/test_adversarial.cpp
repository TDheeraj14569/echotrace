#include "test_framework.hpp"
#include "echotrace/analysis/analysis.hpp"
#include "echotrace/analysis/baseline.hpp"
#include "echotrace/fragments/fragments.hpp"
#include "echotrace/graph/graph.hpp"
#include "echotrace/parsing/document.hpp"
#include "echotrace/utilities/fs_traversal.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace echotrace;

namespace
{

struct TempDirGuard
{
    std::filesystem::path dir;
    explicit TempDirGuard(const std::string& name)
    {
        dir = std::filesystem::temp_directory_path() /
              ("echotrace_adv_" + name + "_" +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(dir);
    }
    ~TempDirGuard()
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

TEST(AdversarialEmptyAndTinyFiles)
{
    std::vector<ParsedSource> srcs;
    srcs.push_back(parse_source("", Language::Cpp, "empty1.cpp"));
    srcs.push_back(parse_source("", Language::Cpp, "empty2.cpp"));
    srcs.push_back(parse_source(";", Language::Cpp, "one_tok1.cpp"));
    srcs.push_back(parse_source(";", Language::Cpp, "one_tok2.cpp"));
    srcs.push_back(parse_source("int x = 1;", Language::Cpp, "short_k4.cpp")); // 4 tokens? int(T) x(V) = 1(N) ; -> 5 tokens
    srcs.push_back(parse_source("return 42;", Language::Cpp, "short3.cpp"));  // 3 tokens (< default k=5)

    analysis::AnalysisOptions opts;
    opts.mode = analysis::ComparisonMode::Exhaustive;
    opts.threshold = 0.0;
    opts.threads = 2;

    auto res = analysis::analyze(std::move(srcs), opts);
    // Two empty files (indices 0 and 1) MUST have 0.0 similarity and insufficient_evidence!
    for (const auto& m : res.matches)
    {
        if (m.lhs == 0 && m.rhs == 1)
        {
            ASSERT_NEAR(m.similarity, 0.0, 1e-9);
            ASSERT_EQ(static_cast<int>(m.evidence_status),
                      static_cast<int>(EvidenceStatus::InsufficientEvidence));
        }
    }
    // Graph must NOT contain edges touching empty files 0 or 1!
    ASSERT_TRUE(res.graph.nodes[0].isolated);
    ASSERT_TRUE(res.graph.nodes[1].isolated);
}

TEST(AdversarialHugeIdentifiersRepeatedFingerprintsAndPathologicalAnchors)
{
    const std::string huge_id(4096, 'a');
    std::string rep_src;
    for (int i = 0; i < 120; ++i)
    {
        rep_src += "int " + huge_id + " = 1;\n";
    }
    auto d1 = parse_source(rep_src, Language::Cpp, "rep1.cpp");
    auto d2 = parse_source(rep_src, Language::Cpp, "rep2.cpp");

    ASSERT_EQ(static_cast<int>(d1.parse_status), static_cast<int>(ParseStatus::Complete));
    // Must cap anchors safely instead of O(120^2) explosion!
    auto rec = fragments::reconstruct_matched_regions(d1, d2);
    ASSERT_LE(rec.regions.size(), static_cast<std::size_t>(64));
    ASSERT_NEAR(rec.coverage_a, 100.0, 0.1);
}

TEST(AdversarialUnterminatedStringsInvalidEncodingAndUnusualWhitespace)
{
    const std::string bad_str = "int main() {\n    const char* s = \"unterminated;\n    return 0;\n}\n";
    auto d_bad = parse_source(bad_str, Language::Cpp, "unterminated.cpp");
    ASSERT_EQ(static_cast<int>(d_bad.parse_status), static_cast<int>(ParseStatus::Incomplete));
    ASSERT_TRUE(d_bad.has_syntax_errors());

    constexpr char kBadBytes[] = "int a = 1;\0\xFF\xFE int b = 2;";
    const std::string nul_utf8(kBadBytes, sizeof(kBadBytes) - 1);
    auto d_bin = parse_source(nul_utf8, Language::Cpp, "corrupt.cpp");
    ASSERT_FALSE(d_bin.warnings.empty()); // Invalid UTF-8 / NUL flagged explicitly!

    // CRLF + Tabs + Unicode comments + Astral Emoji + BOM
    const std::string mixed = "\xEF\xBB\xBF"
                              "// \xF0\x9F\x9A\x80 Unicode comment\r\n"
                              "int\tcompute(int\tx)\t{\r\n"
                              "\treturn\tx\t*\t2;\r\n"
                              "}\r\n";
    auto d_mix = parse_source(mixed, Language::Cpp, "mixed.cpp");
    ASSERT_EQ(static_cast<int>(d_mix.parse_status), static_cast<int>(ParseStatus::Complete));
    for (const auto& t : d_mix.tokens)
    {
        ASSERT_LE(t.offset + t.length, d_mix.source.size());
    }
}

TEST(AdversarialDirectoryPruningDuplicateCanonicalAndMissingRoot)
{
    TempDirGuard tg("fs");
    std::filesystem::create_directories(tg.dir / ".hidden");
    std::filesystem::create_directories(tg.dir / "build");
    std::filesystem::create_directories(tg.dir / "node_modules");
    std::filesystem::create_directories(tg.dir / "src");

    {
        std::ofstream(tg.dir / ".hidden" / "secret.cpp") << "int s() { return 1; }";
        std::ofstream(tg.dir / "build" / "gen.cpp") << "int g() { return 1; }";
        std::ofstream(tg.dir / "node_modules" / "pkg.js") << "function p() {}";
        std::ofstream(tg.dir / "src" / "valid.cpp") << "int v() { return 1; }";
        std::ofstream(tg.dir / "src" / "notes.txt") << "ignored";
    }

    auto files = fs::discover_sources(tg.dir.string());
    ASSERT_EQ(files.size(), static_cast<std::size_t>(1));
    ASSERT_EQ(files[0].display, "src/valid.cpp");

    ASSERT_THROW(fs::discover_sources((tg.dir / "does_not_exist").string()), std::runtime_error);
}

TEST(AdversarialDeterministicFuzzMultiLanguageStability)
{
    std::mt19937_64 rng(9001);
    const Language langs[] = {
        Language::C, Language::Cpp, Language::Python,
        Language::Java, Language::JavaScript, Language::TypeScript
    };
    const char* frags[] = {
        "int x = 1; ", "return x + 2; ", "if (x) { ", "} ", "( ", ") ", "\"abc\"",
        "def f(a):\n  return a\n", "class C { void m() {} }\n", "/* c */", "// l\n",
        "@dec\n", "=> { ", "??? ", "\xF0\x9F\x92\xBB", "\r\n", "\t"
    };
    constexpr std::size_t nfrags = sizeof(frags) / sizeof(frags[0]);

    std::vector<ParsedSource> docs;
    for (int i = 0; i < 18; ++i)
    {
        std::string s;
        const std::size_t chunks = (rng() % 25) + 1;
        for (std::size_t c = 0; c < chunks; ++c)
        {
            s += frags[rng() % nfrags];
        }
        const Language l = langs[i % 6];
        docs.push_back(parse_source(s, l, "fuzz_" + std::to_string(i) + ".src"));
    }

    analysis::AnalysisOptions opt_ex;
    opt_ex.mode = analysis::ComparisonMode::Exhaustive;
    opt_ex.threshold = 0.01;
    opt_ex.threads = 1;

    analysis::AnalysisOptions opt_idx = opt_ex;
    opt_idx.mode = analysis::ComparisonMode::Indexed;
    opt_idx.threads = 4;

    auto r1 = analysis::analyze(docs, opt_ex);
    auto r2 = analysis::analyze(docs, opt_idx);
    ASSERT_EQ(r1.matches.size(), r2.matches.size());
    for (std::size_t i = 0; i < r1.matches.size(); ++i)
    {
        ASSERT_EQ(r1.matches[i].lhs, r2.matches[i].lhs);
        ASSERT_EQ(r1.matches[i].rhs, r2.matches[i].rhs);
        ASSERT_NEAR(r1.matches[i].similarity, r2.matches[i].similarity, 1e-9);
    }
}

TEST(AdversarialOversizedFileLimitCaseInsensitiveIgnoreAndLargeCorpusDfPrune)
{
    // 1. Case-insensitive ignored directories & max_file_bytes guard
    TempDirGuard tg("limits");
    std::filesystem::create_directories(tg.dir / "BUILD");
    std::filesystem::create_directories(tg.dir / "Node_Modules");
    std::filesystem::create_directories(tg.dir / "src");
    {
        std::ofstream(tg.dir / "BUILD" / "ignored.cpp") << "int b() { return 1; }";
        std::ofstream(tg.dir / "Node_Modules" / "ignored.js") << "function x() {}";
        std::ofstream(tg.dir / "src" / "small1.cpp") << "int ok(int n) { return n + 1; }";
        std::ofstream(tg.dir / "src" / "small2.cpp") << "int ok(int m) { return m + 1; }";
        std::ofstream(tg.dir / "src" / "huge.cpp") << std::string(1024, ' ');
    }

    auto files = fs::discover_sources(tg.dir.string());
    ASSERT_EQ(files.size(), static_cast<std::size_t>(3)); // small1, small2, huge

    analysis::AnalysisOptions opts;
    opts.max_file_bytes = 256;
    opts.threshold = 0.0;
    opts.threads = 2;
    auto dir_res = analysis::analyze_directory(tg.dir.string(), opts);
    ASSERT_EQ(dir_res.summary.files, static_cast<std::size_t>(3));
    bool found_oversize_warn = false;
    for (const auto& w : dir_res.warnings)
    {
        if (w.find("exceeds limit") != std::string::npos) found_oversize_warn = true;
    }
    ASSERT_TRUE(found_oversize_warn);

    // 2. High-DF pruning warning & fast candidate scaling on >100 same-language files sharing boilerplate
    std::vector<ParsedSource> bulk;
    const std::string common_boiler =
        "int shared_boilerplate_header(int x, int y) { int z = x * 3 + y * 7; if (z > 10) return z - 5; return z + 2; }\n";
    for (int i = 0; i < 110; ++i)
    {
        std::string uniq = "int fn_" + std::to_string(i) + "(int a) { switch (a & 3) { case 0: return a + " +
                           std::to_string(i + 10) + "; case 1: return a * " + std::to_string(i + 3) +
                           "; default: return " + std::to_string(i) + "; } }\n";
        bulk.push_back(parse_source(common_boiler + uniq, Language::Cpp, "b" + std::to_string(i) + ".cpp"));
    }
    // Make file 0 and file 1 share an additional non-boilerplate function clone
    const std::string real_clone =
        "int compute_hash_step(const unsigned char* s, int len) { unsigned int h = 5381; for (int i=0;i<len;++i) h=((h<<5)+h)+s[i]; return (int)h; }\n";
    bulk[0] = parse_source(common_boiler + real_clone, Language::Cpp, "b0.cpp");
    bulk[1] = parse_source(common_boiler + real_clone, Language::Cpp, "b1.cpp");

    analysis::AnalysisOptions bopts;
    bopts.mode = analysis::ComparisonMode::Indexed;
    bopts.threshold = 70.0;
    auto bres = analysis::analyze(std::move(bulk), bopts);
    ASSERT_FALSE(bres.matches.empty());
    ASSERT_EQ(bres.matches[0].lhs, static_cast<std::size_t>(0));
    ASSERT_EQ(bres.matches[0].rhs, static_cast<std::size_t>(1));
    bool saw_df_prune = false;
    for (const auto& w : bres.warnings)
    {
        if (w.find("boilerplate hash posting") != std::string::npos) saw_df_prune = true;
    }
    ASSERT_TRUE(saw_df_prune);
}
