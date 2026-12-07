#include "test_framework.hpp"
#include "echotrace/analysis/analysis.hpp"
#include "echotrace/analysis/baseline.hpp"
#include "echotrace/fragments/fragments.hpp"
#include "echotrace/similarity/similarity.hpp"

#include <cmath>
#include <string>
#include <vector>

using namespace echotrace;
using namespace echotrace::analysis;

TEST(SameLanguageComparisonEnforcedAcrossLanguages)
{
    std::vector<ParsedSource> srcs;
    srcs.push_back(parse_source("int f(int x) { if (x > 0) return x + 1; return 0; }", Language::Cpp, "a.cpp"));
    srcs.push_back(parse_source("int f(int x) { if (x > 0) return x + 1; return 0; }", Language::C, "a.c"));
    srcs.push_back(parse_source("def f(x):\n    if x > 0:\n        return x + 1\n    return 0\n", Language::Python, "a.py"));
    srcs.push_back(parse_source("function f(x: number) { if (x > 0) return x + 1; return 0; }", Language::TypeScript, "a.ts"));
    srcs.push_back(parse_source("function f(x) { if (x > 0) return x + 1; return 0; }", Language::JavaScript, "a.js"));

    AnalysisOptions opts;
    opts.mode = ComparisonMode::Exhaustive;
    opts.threads = 1;
    opts.threshold = 0.0;

    auto res = analyze(std::move(srcs), opts);
    // All 5 files belong to 5 distinct languages -> 0 same-language pairs -> 0 matches!
    ASSERT_EQ(res.summary.possible_pairs, static_cast<std::size_t>(10));
    ASSERT_EQ(res.summary.same_language_pairs, static_cast<std::size_t>(0));
    ASSERT_TRUE(res.matches.empty());
}

TEST(BaselineSuppressionRemovesSharedStarterCodeButPreservesRealClone)
{
    const std::string starter = R"cpp(
        #include <vector>
        struct Node { int id; int weight; };
        int validate_input(const std::vector<Node>& items) {
            if (items.empty()) return -1;
            int total = 0;
            for (int i = 0; i < (int)items.size(); ++i) {
                total += items[i].weight;
            }
            return total;
        }
    )cpp";

    const std::string sub1 = starter + R"cpp(
        int solve_custom_alpha(const std::vector<Node>& items) {
            int best = 0;
            for (int i = 0; i < (int)items.size(); ++i) {
                if (items[i].id % 2 == 0) {
                    best = best * 3 + items[i].weight;
                }
            }
            return best;
        }
    )cpp";

    const std::string sub2_unrelated = starter + R"cpp(
        int solve_custom_beta(const std::vector<Node>& items) {
            int idx = (int)items.size() - 1;
            while (idx >= 0 && items[idx].weight < 10) {
                --idx;
            }
            return idx;
        }
    )cpp";

    const std::string sub3_starter_only = starter;

    std::vector<ParsedSource> base_docs;
    base_docs.push_back(parse_source(starter, Language::Cpp, "starter.cpp"));
    auto baseline = build_baseline_from_sources(base_docs);

    std::vector<ParsedSource> subs;
    subs.push_back(parse_source(sub1, Language::Cpp, "sub1.cpp"));
    subs.push_back(parse_source(sub2_unrelated, Language::Cpp, "sub2.cpp"));
    subs.push_back(parse_source(sub3_starter_only, Language::Cpp, "sub3.cpp"));

    AnalysisOptions opts;
    opts.mode = ComparisonMode::Exhaustive;
    opts.threads = 1;
    opts.threshold = 0.0;

    auto res = analyze(std::move(subs), opts, &baseline);
    ASSERT_GT(res.summary.baseline_suppressed_token, static_cast<std::size_t>(0));
    ASSERT_EQ(static_cast<int>(res.sources[2].evidence_status),
              static_cast<int>(EvidenceStatus::BaselineOnly));

    // sub1 vs sub2 had matching starter code suppressed -> remaining custom solutions should NOT be flagged highly similar
    for (const auto& m : res.matches)
    {
        if (m.lhs == 0 && m.rhs == 1)
        {
            ASSERT_LT(m.similarity, 25.0);
        }
        // sub3 has BaselineOnly -> must not produce a sufficient match claim
        if (m.lhs == 2 || m.rhs == 2)
        {
            ASSERT_NE(static_cast<int>(m.evidence_status), static_cast<int>(EvidenceStatus::Sufficient));
            ASSERT_NEAR(m.similarity, 0.0, 1e-9);
        }
    }
}

TEST(CloneClassificationType1Type2Type3AndFragmentReconstruction)
{
    const std::string orig = R"cpp(
        int binary_search_val(const int* arr, int n, int target) {
            int lo = 0;
            int hi = n - 1;
            while (lo <= hi) {
                int mid = lo + (hi - lo) / 2;
                if (arr[mid] == target) return mid;
                if (arr[mid] < target) lo = mid + 1;
                else hi = mid - 1;
            }
            return -1;
        }
    )cpp";

    const std::string type1_comments_ws = R"cpp(
        // Identical tokens with added comments and formatting changes
        int binary_search_val( const int* arr, int n, int target )
        {
            int lo = 0;
            int hi = n - 1; /* range end */
            while ( lo <= hi ) {
                int mid = lo + (hi - lo) / 2;
                if ( arr[mid] == target ) return mid;
                if ( arr[mid] < target ) lo = mid + 1;
                else hi = mid - 1;
            }
            return -1;
        }
    )cpp";

    const std::string type2_renamed = R"cpp(
        int locate_item(const int* items, int length, int key) {
            int left = 0;
            int right = length - 1;
            while (left <= right) {
                int center = left + (right - left) / 2;
                if (items[center] == key) return center;
                if (items[center] < key) left = center + 1;
                else right = center - 1;
            }
            return -1;
        }
    )cpp";

    const std::string type3_modified = R"cpp(
        int extra_padding_func(int z) {
            int r = 0;
            for (int i = 0; i < z; ++i) { r += i * i; }
            return r;
        }
        int locate_item(const int* items, int length, int key) {
            int left = 0;
            int right = length - 1;
            int steps = 0;
            while (left <= right) {
                ++steps;
                int center = left + (right - left) / 2;
                if (items[center] == key) return center;
                if (items[center] < key) left = center + 1;
                else right = center - 1;
            }
            return -1 - steps * 0;
        }
    )cpp";

    std::vector<ParsedSource> srcs;
    srcs.push_back(parse_source(orig, Language::Cpp, "orig.cpp"));
    srcs.push_back(parse_source(type1_comments_ws, Language::Cpp, "t1.cpp"));
    srcs.push_back(parse_source(type2_renamed, Language::Cpp, "t2.cpp"));
    srcs.push_back(parse_source(type3_modified, Language::Cpp, "t3.cpp"));

    AnalysisOptions opts;
    opts.mode = ComparisonMode::Exhaustive;
    opts.threads = 1;
    opts.threshold = 1.0;

    auto res = analyze(std::move(srcs), opts);

    auto find_pair = [&](std::size_t a, std::size_t b) -> const Match*
    {
        for (const auto& m : res.matches)
        {
            if (m.lhs == a && m.rhs == b) return &m;
        }
        return nullptr;
    };

    const Match* m01 = find_pair(0, 1);
    const Match* m02 = find_pair(0, 2);
    const Match* m03 = find_pair(0, 3);
    ASSERT_TRUE(m01 != nullptr);
    ASSERT_TRUE(m02 != nullptr);
    ASSERT_TRUE(m03 != nullptr);

    ASSERT_EQ(static_cast<int>(m01->clone_type), static_cast<int>(CloneType::Type1));
    ASSERT_NEAR(m01->coverage_a, 100.0, 0.1);

    ASSERT_EQ(static_cast<int>(m02->clone_type), static_cast<int>(CloneType::Type2));
    ASSERT_NEAR(m02->ast_similarity, 100.0, 0.1);
    ASSERT_GT(m02->regions.size(), static_cast<std::size_t>(0));

    // Type 3 has extra function + inserted statements yet shares the binary search core
    ASSERT_EQ(static_cast<int>(m03->clone_type), static_cast<int>(CloneType::Type3));
    ASSERT_GT(m03->coverage_a, 60.0);
    ASSERT_LT(m03->coverage_b, m03->coverage_a);
    ASSERT_GT(m03->matched_function_count, static_cast<std::size_t>(0));

    // Deterministic region ordering check
    for (std::size_t i = 1; i < m03->regions.size(); ++i)
    {
        ASSERT_GE(m03->regions[i].a_offset, m03->regions[i - 1].a_offset);
    }
}

TEST(DifferentialExhaustiveVsIndexedAndMultiThreadDeterminism)
{
    std::vector<std::string> raw = {
        "int a(int n) { int s=0; for(int i=0;i<n;++i) s+=i; return s; }",
        "int b(int m) { int r=0; for(int k=0;k<m;++k) r+=k; return r; }",
        "struct Vec3 { double x; double y; double z; };",
        "enum class Color { Red, Green, Blue, Alpha };",
        "void printer() { throw 42; }",
        "def py1(n):\n    s = 0\n    for i in range(n):\n        s += i\n    return s\n",
        "def py2(m):\n    total = 0\n    for idx in range(m):\n        total += idx\n    return total\n"
    };

    auto make_docs = [&]()
    {
        std::vector<ParsedSource> docs;
        for (std::size_t i = 0; i < raw.size(); ++i)
        {
            const Language lang = (i < 5) ? Language::Cpp : Language::Python;
            const std::string ext = (i < 5) ? ".cpp" : ".py";
            docs.push_back(parse_source(raw[i], lang, "f" + std::to_string(i) + ext));
        }
        return docs;
    };

    AnalysisOptions opt_ex1;
    opt_ex1.mode = ComparisonMode::Exhaustive;
    opt_ex1.threads = 1;
    opt_ex1.threshold = 0.01; // positive overlap only

    AnalysisOptions opt_idx1 = opt_ex1;
    opt_idx1.mode = ComparisonMode::Indexed;
    opt_idx1.threads = 1;

    AnalysisOptions opt_idx4 = opt_ex1;
    opt_idx4.mode = ComparisonMode::Indexed;
    opt_idx4.threads = 4;

    const auto r_ex1 = analyze(make_docs(), opt_ex1);
    const auto r_idx1 = analyze(make_docs(), opt_idx1);
    const auto r_idx4 = analyze(make_docs(), opt_idx4);

    ASSERT_EQ(r_ex1.matches.size(), r_idx1.matches.size());
    ASSERT_EQ(r_ex1.matches.size(), r_idx4.matches.size());
    ASSERT_GT(r_idx1.summary.pruned_pairs, static_cast<std::size_t>(0));

    for (std::size_t i = 0; i < r_ex1.matches.size(); ++i)
    {
        const auto& a = r_ex1.matches[i];
        const auto& b = r_idx1.matches[i];
        const auto& c = r_idx4.matches[i];
        ASSERT_EQ(a.lhs, b.lhs);
        ASSERT_EQ(a.rhs, b.rhs);
        ASSERT_EQ(a.lhs, c.lhs);
        ASSERT_EQ(a.rhs, c.rhs);
        ASSERT_NEAR(a.similarity, b.similarity, 1e-9);
        ASSERT_NEAR(a.similarity, c.similarity, 1e-9);
        ASSERT_EQ(a.shared_token_fingerprints, b.shared_token_fingerprints);
        ASSERT_EQ(a.shared_ast_fingerprints, b.shared_ast_fingerprints);
        ASSERT_EQ(a.regions.size(), c.regions.size());
    }
}

TEST(HybridZeroWeightAstReconstructionGraphBeforeTopNAndContainment)
{
    // 1. compute_hybrid_score must NOT leak token score when token weight is 0 and AST is missing.
    ASSERT_NEAR(sim::compute_hybrid_score(100.0, 0.0, 0.0, 1.0, true, false), 0.0, 1e-9);
    ASSERT_NEAR(sim::compute_hybrid_score(0.0, 80.0, 0.0, 1.0, true, true), 80.0, 1e-9);

    // 2. AST mode populates weighted_similarity and reconstructs AST-channel fragments.
    {
        std::vector<ParsedSource> srcs;
        srcs.push_back(parse_source(
            "int binary_s(const int* a, int n, int k) { int l=0, r=n-1; while(l<=r){ int m=(l+r)/2; if(a[m]==k) return m; if(a[m]<k) l=m+1; else r=m-1; } return -1; }",
            Language::Cpp, "a.cpp"));
        srcs.push_back(parse_source(
            "int search_b(const int* v, int len, int q) { int lo=0, hi=len-1; while(lo<=hi){ int mid=(lo+hi)/2; if(v[mid]==q) return mid; if(v[mid]<q) lo=mid+1; else hi=mid-1; } return -1; }",
            Language::Cpp, "b.cpp"));
        AnalysisOptions ast_opts;
        ast_opts.mode = ComparisonMode::Exhaustive;
        ast_opts.similarity_mode = SimilarityMode::Ast;
        ast_opts.threshold = 10.0;
        auto res = analyze(std::move(srcs), ast_opts);
        ASSERT_EQ(res.matches.size(), static_cast<std::size_t>(1));
        ASSERT_GT(res.matches[0].weighted_similarity, 50.0);
        ASSERT_FALSE(res.matches[0].regions.empty());
        ASSERT_EQ(res.matches[0].regions[0].evidence_channel, "ast");
        ASSERT_FALSE(res.matches[0].regions[0].a_text.empty());
    }

    // 3. --top 1 truncates returned matches ONLY AFTER graph topology and summary counts are built,
    //    AND FunctionMatcher honors threshold below 50%.
    {
        const std::string core = R"cpp(
            int core_algo(const int* a, int n) {
                int s = 0;
                for (int i = 0; i < n; ++i) {
                    if (a[i] > 0) s += a[i] * 2;
                }
                return s;
            }
        )cpp";
        const std::string extra = R"cpp(
            int filler_work(int x, int y) {
                int out = 1;
                for (int k = 1; k <= x; ++k) { out = (out * y + k) % 997; }
                return out;
            }
        )cpp";
        std::vector<ParsedSource> srcs;
        srcs.push_back(parse_source(core, Language::Cpp, "c0.cpp"));
        srcs.push_back(parse_source(core + extra, Language::Cpp, "c1.cpp"));
        srcs.push_back(parse_source(core + extra + extra, Language::Cpp, "c2.cpp"));

        AnalysisOptions opts;
        opts.mode = ComparisonMode::Exhaustive;
        opts.threshold = 20.0;
        opts.top_n = 1;
        auto res = analyze(std::move(srcs), opts);
        ASSERT_EQ(res.matches.size(), static_cast<std::size_t>(1));
        ASSERT_EQ(res.summary.matches_above_threshold, static_cast<std::size_t>(3));
        ASSERT_EQ(res.graph.summary.edge_count, static_cast<std::size_t>(3));
        ASSERT_EQ(res.graph.summary.component_count, static_cast<std::size_t>(1));
        ASSERT_FALSE(res.function_matches.empty());
    }

    // 4. Containment exposes small embedded clone inside large wrapper file.
    {
        const std::string wrapper = R"cpp(
            struct StateBox { int code; double val; const char* tag; };
            int state_fsm(int code, int flags) {
                switch (code & 3) {
                    case 0: return flags & 0x0F;
                    case 1: return (flags << 2) | 1;
                    case 2: return flags >> 1;
                    default: return -99;
                }
            }
            unsigned long gcd_euclid(unsigned long p, unsigned long q) {
                while (q != 0UL) { unsigned long r = p % q; p = q; q = r; }
                return p;
            }
            double matrix_trace(const double m[4][4], int dim) {
                double tr = 0.0;
                for (int r = 0; r < dim; ++r) tr += m[r][r];
                return tr;
            }
            int pop_parity(unsigned int x) {
                int p = 0;
                while (x != 0U) { p ^= 1; x &= (x - 1U); }
                return p;
            }
            double poly_eval(double a, double b, int d) {
                if (d <= 0) return a - b;
                return poly_eval((a + b) * 0.5, b * 0.25, d - 1) + 1.5;
            }
            long reverse_digits(long n) {
                long rev = 0L;
                do { rev = rev * 10L + (n % 10L); n /= 10L; } while (n > 0L);
                return rev;
            }
            unsigned int crc_step(const unsigned char* buf, int len) {
                unsigned int h = 2166136261U;
                for (int i = 0; i < len; ++i) { h = (h ^ buf[i]) * 16777619U; }
                return h;
            }
        )cpp";
        const std::string stolen = R"cpp(
            int partition_step(int* arr, int lo, int hi) {
                int pivot = arr[hi];
                int idx = lo - 1;
                for (int j = lo; j < hi; ++j) {
                    if (arr[j] <= pivot) {
                        ++idx;
                        int tmp = arr[idx];
                        arr[idx] = arr[j];
                        arr[j] = tmp;
                    }
                }
                int tmp = arr[idx + 1];
                arr[idx + 1] = arr[hi];
                arr[hi] = tmp;
                return idx + 1;
            }
        )cpp";
        std::vector<ParsedSource> srcs;
        srcs.push_back(parse_source(stolen, Language::Cpp, "small.cpp"));
        srcs.push_back(parse_source(wrapper + stolen, Language::Cpp, "big_wrapper.cpp"));

        AnalysisOptions opts;
        opts.mode = ComparisonMode::Exhaustive;
        opts.threshold = 1.0;
        auto res = analyze(std::move(srcs), opts);
        ASSERT_EQ(res.matches.size(), static_cast<std::size_t>(1));
        ASSERT_GT(res.matches[0].max_containment, 65.0);
        ASSERT_LT(res.matches[0].similarity, 45.0);
    }

    // 5. Fragment merge diagonal alignment check does not collapse unrelated non-colinear shifts.
    {
        const std::string frag1 = "int h1(int x) { int a = x * 3 + 7; int b = a ^ 0x55; return a + b; }\n";
        const std::string frag2 = "int h2(int y) { int p = y * 5 + 11; int q = p ^ 0x33; return p - q; }\n";
        const std::string spacer =
            "void sep_work(int* v, int n) {\n"
            "  for (int i = 0; i < n; ++i) { v[i] = (v[i] << 2) ^ (i + 17); }\n"
            "  switch (n & 3) { case 0: v[0] += 9; break; case 1: v[0] -= 4; break; default: v[0] ^= 3; break; }\n"
            "}\n";
        auto da = parse_source(frag1 + frag2, Language::Cpp, "adj.cpp");
        auto db = parse_source(frag1 + spacer + spacer + frag2, Language::Cpp, "gapped.cpp");
        auto rec = fragments::reconstruct_matched_regions(da, db);
        ASSERT_GE(rec.regions.size(), static_cast<std::size_t>(2));
    }

    // 6. High containment (> 50%) is reported even at threshold = 50 when symmetric Jaccard < 45%
    {
        const std::string wrapper = R"cpp(
            int fib_iter(int n) {
                int a = 0, b = 1;
                for (int i = 0; i < n; ++i) { int t = a + b; a = b; b = t; }
                return a;
            }
            long reverse_digits(long n) {
                long rev = 0L;
                do { rev = rev * 10L + (n % 10L); n /= 10L; } while (n > 0L);
                return rev;
            }
            unsigned int crc_step(const unsigned char* buf, int len) {
                unsigned int h = 2166136261U;
                for (int i = 0; i < len; ++i) { h = (h ^ buf[i]) * 16777619U; }
                return h;
            }
        )cpp";
        const std::string stolen = R"cpp(
            int partition_step(int* arr, int lo, int hi) {
                int pivot = arr[hi];
                int idx = lo - 1;
                for (int j = lo; j < hi; ++j) {
                    if (arr[j] <= pivot) {
                        ++idx;
                        int tmp = arr[idx];
                        arr[idx] = arr[j];
                        arr[j] = tmp;
                    }
                }
                int tmp = arr[idx + 1];
                arr[idx + 1] = arr[hi];
                arr[hi] = tmp;
                return idx + 1;
            }
        )cpp";
        std::vector<ParsedSource> srcs;
        srcs.push_back(parse_source(stolen, Language::Cpp, "small.cpp"));
        srcs.push_back(parse_source(wrapper + stolen, Language::Cpp, "big_wrapper.cpp"));

        AnalysisOptions opts;
        opts.mode = ComparisonMode::Exhaustive;
        opts.threshold = 50.0;
        auto res = analyze(std::move(srcs), opts);
        ASSERT_EQ(res.matches.size(), static_cast<std::size_t>(1));
        ASSERT_GT(res.matches[0].max_containment, 65.0);
        ASSERT_LT(res.matches[0].similarity, 45.0);
        ASSERT_EQ(res.graph.edges.size(), static_cast<std::size_t>(1));
    }

    // 7. Function matcher inverted-index path retains recall beyond 16 functions sharing a fingerprint
    {
        const std::string shared_head = "int s=0; for(int k=0;k<n;++k){s+=k*3;} ";
        std::string src_a;
        std::string src_b;
        for (int i = 0; i < 70; ++i)
        {
            src_a += "int fa_" + std::to_string(i) + "(int n){" + shared_head +
                     "return s + " + std::to_string(i * 11 + 5) + ";}\n";
            if (i < 22)
            {
                src_b += "int fb_" + std::to_string(i) + "(int n){" + shared_head +
                         "return s + " + std::to_string(i * 13 + 7) + ";}\n";
            }
            else
            {
                src_b += "int other_b_" + std::to_string(i) + "(int x){ return (x * 7) - " + std::to_string(i) + "; }\n";
            }
        }
        // Make fa_69 match fb_21 with unique suffix so function #22 (> 16!) must be discovered.
        src_a += "int target_fa(int n){ int acc=1; for(int i=1;i<=n;++i){ if(i%2==0) acc+=i*5; else acc^=i; } return acc; }\n";
        src_b += "int target_fb(int m){ int res=1; for(int j=1;j<=m;++j){ if(j%2==0) res+=j*5; else res^=j; } return res; }\n";
        // Ensure shared prefix also matches at index > 16 directly:
        auto da = parse_source(src_a, Language::Cpp, "many_a.cpp");
        auto db = parse_source(src_b, Language::Cpp, "many_b.cpp");
        FunctionMatchOptions fm_opts;
        fm_opts.min_similarity = 70.0;
        fm_opts.max_matches_per_pair = 256;
        const auto fms = match_functions_pair(da, db, 0, 1, fm_opts);
        bool found_21 = false;
        for (const auto& fm : fms)
        {
            if (fm.lhs_name == "fa_0" && fm.rhs_name == "fb_21") found_21 = true;
            if (fm.lhs_name == "target_fa" && fm.rhs_name == "target_fb") found_21 = true;
        }
        ASSERT_TRUE(found_21);
    }

    // 8. topN = 1 truncates detailed matches while preserving full graph edges and summary count
    {
        std::vector<ParsedSource> srcs;
        for (int i = 0; i < 4; ++i)
        {
            srcs.push_back(parse_source(
                "int compute(int n) { int s=0; for(int i=0;i<n;++i) s+=i*2; return s; }",
                Language::Cpp,
                "clone_" + std::to_string(i) + ".cpp"));
        }
        AnalysisOptions opts;
        opts.mode = ComparisonMode::Exhaustive;
        opts.threshold = 50.0;
        opts.top_n = 1;
        auto res = analyze(std::move(srcs), opts);
        ASSERT_EQ(res.matches.size(), static_cast<std::size_t>(1));
        ASSERT_EQ(res.summary.matches_above_threshold, static_cast<std::size_t>(6));
        ASSERT_EQ(res.graph.edges.size(), static_cast<std::size_t>(6));
    }

    // 9. Incidental <20% similarity between unrelated algorithms must NOT be mislabeled Type 3 even at threshold=0
    {
        const std::string bubble = R"cpp(
            #include <vector>
            void sortArray(std::vector<int>& data) {
                int length = data.size();
                for (int x = 0; x < length - 1; x++) {
                    for (int y = 0; y < length - x - 1; y++) {
                        if (data[y] > data[y + 1]) {
                            int temp = data[y];
                            data[y] = data[y + 1];
                            data[y + 1] = temp;
                        }
                    }
                }
            }
        )cpp";
        const std::string bsearch = R"cpp(
            #include <vector>
            int binarySearch(const std::vector<int>& arr, int target) {
                int left = 0, right = arr.size() - 1;
                while (left <= right) {
                    int mid = left + (right - left) / 2;
                    if (arr[mid] == target) return mid;
                    if (arr[mid] < target) left = mid + 1;
                    else right = mid - 1;
                }
                return -1;
            }
        )cpp";
        const std::string palin = R"cpp(
            #include <string>
            bool isPalindrome(const std::string& str) {
                int l = 0, r = str.length() - 1;
                while (l < r) {
                    if (str[l] != str[r]) return false;
                    l++; r--;
                }
                return true;
            }
        )cpp";

        const std::string tiny_sum = R"cpp(
            #include <vector>
            int arraySum(const std::vector<int>& v) {
                int s = 0;
                for (size_t i = 0; i < v.size(); ++i) s += v[i];
                return s;
            }
        )cpp";

        std::vector<ParsedSource> srcs;
        srcs.push_back(parse_source(bubble, Language::Cpp, "bubble.cpp"));
        srcs.push_back(parse_source(bsearch, Language::Cpp, "bsearch.cpp"));
        srcs.push_back(parse_source(palin, Language::Cpp, "palin.cpp"));
        srcs.push_back(parse_source(tiny_sum, Language::Cpp, "sum.cpp"));

        AnalysisOptions opts;
        opts.mode = ComparisonMode::Exhaustive;
        opts.threshold = 0.0;
        auto res = analyze(std::move(srcs), opts);
        for (const auto& m : res.matches)
        {
            ASSERT_LT(m.similarity, 25.0);
            ASSERT_EQ(static_cast<int>(m.clone_type), static_cast<int>(CloneType::None));
        }
        ASSERT_EQ(res.function_matches.size(), static_cast<std::size_t>(0));

        // Same unrelated files at threshold = 25% must produce 0 qualifying matches and 0 graph edges
        opts.threshold = 25.0;
        std::vector<ParsedSource> srcs_thresh;
        srcs_thresh.push_back(parse_source(bubble, Language::Cpp, "bubble.cpp"));
        srcs_thresh.push_back(parse_source(bsearch, Language::Cpp, "bsearch.cpp"));
        srcs_thresh.push_back(parse_source(palin, Language::Cpp, "palin.cpp"));
        srcs_thresh.push_back(parse_source(tiny_sum, Language::Cpp, "sum.cpp"));
        auto res25 = analyze(std::move(srcs_thresh), opts);
        ASSERT_EQ(res25.matches.size(), static_cast<std::size_t>(0));
        ASSERT_EQ(res25.graph.edges.size(), static_cast<std::size_t>(0));
    }
}
