#include "test_framework.hpp"
#include "echotrace/analysis/analysis.hpp"
#include "echotrace/analysis/baseline.hpp"
#include "echotrace/fragments/fragments.hpp"
#include "echotrace/graph/graph.hpp"
#include "echotrace/parsing/document.hpp"
#include "echotrace/similarity/indexing.hpp"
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

    // 2. Mass-copying (>80% copies in 100-file corpus) retains full recall in Indexed mode,
    //    while explicit IndexingOptions DF pruning still emits warnings when opted into.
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
    const std::string real_clone =
        "int compute_hash_step(const unsigned char* s, int len) { unsigned int h = 5381; for (int i=0;i<len;++i) h=((h<<5)+h)+s[i]; return (int)h; }\n";
    bulk[0] = parse_source(common_boiler + real_clone, Language::Cpp, "b0.cpp");
    bulk[1] = parse_source(common_boiler + real_clone, Language::Cpp, "b1.cpp");

    // Explicit DF pruning via IndexingOptions works deterministically when opted in.
    std::vector<std::string> idx_warnings;
    const auto explicit_inv = indexing::build_index(bulk, SimilarityMode::Hybrid);
    indexing::IndexingOptions prune_opts;
    prune_opts.min_docs_for_df_prune = 100;
    prune_opts.max_df_ratio = 0.75;
    (void)indexing::candidate_pairs(explicit_inv, 1, SimilarityMode::Hybrid, prune_opts, &idx_warnings);
    bool saw_df_prune = false;
    for (const auto& w : idx_warnings)
    {
        if (w.find("boilerplate hash posting") != std::string::npos) saw_df_prune = true;
    }
    ASSERT_TRUE(saw_df_prune);

    // Default Indexed analysis retains top real clone (b0, b1).
    analysis::AnalysisOptions bopts;
    bopts.mode = analysis::ComparisonMode::Indexed;
    bopts.threshold = 70.0;
    auto bres = analysis::analyze(std::move(bulk), bopts);
    ASSERT_FALSE(bres.matches.empty());
    ASSERT_EQ(bres.matches[0].lhs, static_cast<std::size_t>(0));
    ASSERT_EQ(bres.matches[0].rhs, static_cast<std::size_t>(1));

    // Mass copy test: 85 identical copies out of 100 files must NOT be hidden in Indexed mode!
    std::vector<ParsedSource> mass_copy;
    const std::string ring_src =
        "int ring_solve(const int* arr, int n) { int s = 0; for (int i = 0; i < n; ++i) { s += arr[i] * 2 + 1; } return s; }\n";
    for (int i = 0; i < 85; ++i)
    {
        mass_copy.push_back(parse_source(ring_src, Language::Cpp, "ring_" + std::to_string(i) + ".cpp"));
    }
    static constexpr const char* kOrthoTemplates[15] = {
        "struct BitBox { unsigned a : 3; unsigned b : 5; int pack() const { return (a << 5) | b; } };\n",
        "enum class Color { Red, Green, Blue }; int tint(Color c) { switch (c) { case Color::Red: return 11; case Color::Green: return 22; default: return 33; } }\n",
        "void mat_add(double* out, const double* x, const double* y, int r, int c) { for (int i = 0; i < r * c; ++i) { out[i] = x[i] - y[i] * 0.5; } }\n",
        "unsigned long long fact_rec(unsigned n) { if (n <= 1) return 1ULL; return n * fact_rec(n - 1); }\n",
        "void flip_chars(char* p, char* q) { while (p < q) { char t = *p; *p++ = *q; *q-- = t; } }\n",
        "int bin_find(const int* v, int lo, int hi, int key) { while (lo <= hi) { int m = lo + (hi - lo) / 2; if (v[m] == key) return m; if (v[m] < key) lo = m + 1; else hi = m - 1; } return -1; }\n",
        "struct Link { int val; Link* next; }; int walk_sum(const Link* h) { int acc = 0; while (h) { acc ^= h->val; h = h->next; } return acc; }\n",
        "union RawFloat { float f; unsigned u; }; unsigned raw_bits(float x) { RawFloat rf; rf.f = x; return rf.u & 0x7fffffffU; }\n",
        "namespace geo { struct Pt { double x; double y; }; double manhattan(Pt a, Pt b) { double dx = a.x > b.x ? a.x - b.x : b.x - a.x; double dy = a.y > b.y ? a.y - b.y : b.y - a.y; return dx + dy; } }\n",
        "template <typename T> T clamp3(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }\n",
        "int digit_root(int n) { int s = 0; do { s += n % 10; n /= 10; } while (n > 0); return s; }\n",
        "int pop_zeros(unsigned x) { int z = 0; for (int k = 0; k < 32; ++k) { if (((x >> k) & 1U) == 0U) ++z; } return z; }\n",
        "class Accum { int total_ = 1; public: void mul(int k) { total_ *= k; } int get() const { return total_; } };\n",
        "double safe_div(double a, double b) { try { if (b == 0.0) throw 1; return a / b; } catch (int) { return 0.0; } }\n",
        "bool sorted_ok(const float* d, int n) { for (int k = 1; k < n; ++k) { if (d[k - 1] > d[k]) return false; } return true; }\n"
    };
    for (int i = 0; i < 15; ++i)
    {
        mass_copy.push_back(parse_source(kOrthoTemplates[i], Language::Cpp, "ortho_" + std::to_string(i) + ".cpp"));
    }
    analysis::AnalysisOptions m_idx_opts;
    m_idx_opts.mode = analysis::ComparisonMode::Indexed;
    m_idx_opts.threshold = 70.0;
    m_idx_opts.max_kept_matches = 5000;
    auto m_idx = analysis::analyze(mass_copy, m_idx_opts);
    analysis::AnalysisOptions m_ex_opts = m_idx_opts;
    m_ex_opts.mode = analysis::ComparisonMode::Exhaustive;
    auto m_ex = analysis::analyze(std::move(mass_copy), m_ex_opts);
    ASSERT_EQ(m_idx.summary.matches_above_threshold, static_cast<std::size_t>(85 * 84 / 2));
    ASSERT_EQ(m_idx.summary.matches_above_threshold, m_ex.summary.matches_above_threshold);
}

TEST(AdversarialBaselineSizeLimitsNestedExclusionAndIgnoredDirWarning)
{
    TempDirGuard tg("baseline_limits");
    std::filesystem::create_directories(tg.dir / "starter");
    std::filesystem::create_directories(tg.dir / "Build");

    const std::string starter_code =
        "int helper_shared(int x) { int y = x * 2 + 1; return y; }\n";
    const std::string exact_code = starter_code; // exact size tested dynamically
    std::ofstream(tg.dir / "starter" / "small.cpp", std::ios::binary) << starter_code;
    const auto exact_bytes = starter_code.size();

    // Ignored dir warning
    std::ofstream(tg.dir / "Build" / "generated.cpp") << "int gen() { return 0; }";

    // Submission files (one of which duplicates starter + custom logic)
    std::ofstream(tg.dir / "s1.cpp") << starter_code + "int unique_a(int n) { int s = 0; for (int i=0;i<n;++i) s+=i; return s; }\n";
    std::ofstream(tg.dir / "s2.cpp") << starter_code + "int unique_b(int m) { int r = 0; for (int k=0;k<m;++k) r+=k; return r; }\n";

    // 1. Direct baseline loading: below limit, exact limit, exceeding limit, and 0 (unlimited)
    ParseOptions po;
    auto b_below = analysis::load_baseline((tg.dir / "starter").string(), po, exact_bytes + 1);
    ASSERT_EQ(b_below.files.size(), static_cast<std::size_t>(1));

    auto b_exact = analysis::load_baseline((tg.dir / "starter").string(), po, exact_bytes);
    ASSERT_EQ(b_exact.files.size(), static_cast<std::size_t>(1));

    auto b_over = analysis::load_baseline((tg.dir / "starter").string(), po, exact_bytes - 1);
    ASSERT_EQ(b_over.files.size(), static_cast<std::size_t>(0));
    bool saw_base_skip = false;
    for (const auto& w : b_over.warnings)
    {
        if (w.find("exceeds limit") != std::string::npos) saw_base_skip = true;
    }
    ASSERT_TRUE(saw_base_skip);

    auto b_unlim = analysis::load_baseline((tg.dir / "starter").string(), po, 0);
    ASSERT_EQ(b_unlim.files.size(), static_cast<std::size_t>(1));

    // 2. Nested baseline folder inside submission directory MUST be excluded from submissions!
    analysis::AnalysisOptions opts;
    opts.baseline_path = (tg.dir / "starter").string();
    opts.mode = analysis::ComparisonMode::Exhaustive;
    opts.threshold = 0.0;
    auto dir_res = analysis::analyze_directory(tg.dir.string(), opts);
    ASSERT_EQ(dir_res.summary.files, static_cast<std::size_t>(2)); // s1 & s2 ONLY (starter/small.cpp excluded!)
    bool saw_nested_excl = false;
    bool saw_ignored_dir = false;
    for (const auto& w : dir_res.warnings)
    {
        if (w.find("nested inside submission root") != std::string::npos) saw_nested_excl = true;
        if (w.find("build/dependency/hidden directory") != std::string::npos) saw_ignored_dir = true;
    }
    ASSERT_TRUE(saw_nested_excl);
    ASSERT_TRUE(saw_ignored_dir);
}
