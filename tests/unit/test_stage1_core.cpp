#include "test_framework.hpp"
#include "echotrace/core/language.hpp"
#include "echotrace/fingerprint/hash.hpp"
#include "echotrace/fingerprint/winnow.hpp"
#include "echotrace/normalization/normalization.hpp"
#include "echotrace/similarity/similarity.hpp"
#include "echotrace/utilities/fs_traversal.hpp"
#include "echotrace/utilities/io.hpp"
#include "echotrace/utilities/text.hpp"
#include "echotrace/utilities/thread_pool.hpp"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

using namespace echotrace;

TEST(LanguageDetectionSeparatesCandCppAndJsAndTs)
{
    ASSERT_EQ(detect_language("main.c"), Language::C);
    ASSERT_EQ(detect_language("main.cpp"), Language::Cpp);
    ASSERT_EQ(detect_language("main.cc"), Language::Cpp);
    ASSERT_EQ(detect_language("main.cxx"), Language::Cpp);
    ASSERT_EQ(detect_language("defs.hpp"), Language::Cpp);
    ASSERT_EQ(detect_language("defs.hh"), Language::Cpp);
    ASSERT_EQ(detect_language("defs.hxx"), Language::Cpp);
    ASSERT_EQ(detect_language("script.py"), Language::Python);
    ASSERT_EQ(detect_language("gui.pyw"), Language::Python);
    ASSERT_EQ(detect_language("Main.java"), Language::Java);
    ASSERT_EQ(detect_language("app.js"), Language::JavaScript);
    ASSERT_EQ(detect_language("app.jsx"), Language::JavaScript);
    ASSERT_EQ(detect_language("mod.ts"), Language::TypeScript);
    ASSERT_EQ(detect_language("view.tsx"), Language::TypeScript);
    ASSERT_EQ(detect_language("README.md"), Language::Unknown);

    // Header default is C, overridable to C++
    ASSERT_EQ(detect_language("api.h"), Language::C);
    LanguageDetectionOptions cpp_hdr;
    cpp_hdr.header_default = HeaderLanguageDefault::Cpp;
    ASSERT_EQ(detect_language("api.h", cpp_hdr), Language::Cpp);

    // Language compatibility must never merge C and C++ or JS and TS
    ASSERT_FALSE(languages_compatible(Language::C, Language::Cpp));
    ASSERT_FALSE(languages_compatible(Language::JavaScript, Language::TypeScript));
    ASSERT_TRUE(languages_compatible(Language::Cpp, Language::Cpp));
    ASSERT_FALSE(languages_compatible(Language::Unknown, Language::Unknown));

    ASSERT_EQ(select_parser_grammar("mod.ts", Language::TypeScript), ParserGrammar::TypeScript);
    ASSERT_EQ(select_parser_grammar("view.tsx", Language::TypeScript), ParserGrammar::Tsx);
}

TEST(TextUtf8AndUtf16AndLineIndex)
{
    const std::string bom = "\xEF\xBB\xBF" "int x = 1;\n";
    ASSERT_EQ(text::utf8_bom_length(bom), static_cast<std::size_t>(3));
    ASSERT_TRUE(text::is_valid_utf8_text(bom));

    // Astral emoji (4 UTF-8 bytes -> 2 UTF-16 code units)
    const std::string utf8 = "a" "\xF0\x9F\x9A\x80" "bc";
    ASSERT_TRUE(text::is_valid_utf8_text(utf8));
    ASSERT_EQ(text::utf8_byte_to_utf16_offset(utf8, 0), static_cast<std::size_t>(0));
    ASSERT_EQ(text::utf8_byte_to_utf16_offset(utf8, 1), static_cast<std::size_t>(1));
    ASSERT_EQ(text::utf8_byte_to_utf16_offset(utf8, 5), static_cast<std::size_t>(3)); // 1 + 2 surrogate
    ASSERT_EQ(text::utf8_byte_to_utf16_offset(utf8, 6), static_cast<std::size_t>(4));

    // Invalid NUL byte and invalid continuation rejected
    ASSERT_FALSE(text::is_valid_utf8_text(std::string("abc\0def", 7)));
    ASSERT_FALSE(text::is_valid_utf8_text("\xFF\xFE"));

    // CRLF LineIndex
    const std::string crlf = "line1\r\nline2\nline3";
    text::LineIndex idx(crlf);
    ASSERT_EQ(idx.line_count(), static_cast<std::size_t>(3));
    auto lc1 = idx.line_col(0);
    ASSERT_EQ(lc1.first, static_cast<std::size_t>(1));
    ASSERT_EQ(lc1.second, static_cast<std::size_t>(1));
    auto lc2 = idx.line_col(7);
    ASSERT_EQ(lc2.first, static_cast<std::size_t>(2));
    ASSERT_EQ(lc2.second, static_cast<std::size_t>(1));
}

TEST(HashRollingRecurrenceMatchesDirectEvaluation)
{
    std::vector<std::string> tokens = {
        "int", "V", "=", "N", ";", "for", "(", "int", "V", "=", "N", ";",
        "V", "<", "N", ";", "++", "V", ")", "{", "return", "V", ";", "}"
    };

    for (std::size_t k : {std::size_t{1}, std::size_t{3}, std::size_t{5}, std::size_t{9}})
    {
        const auto rolling = hash::rolling_dual_states(tokens, k);
        ASSERT_EQ(rolling.size(), tokens.size() - k + 1);

        // Independently recompute each k-gram from scratch using direct single-window calls.
        for (std::size_t i = 0; i < rolling.size(); ++i)
        {
            std::vector<std::string> slice(tokens.begin() + static_cast<std::ptrdiff_t>(i),
                                           tokens.begin() + static_cast<std::ptrdiff_t>(i + k));
            const auto direct = hash::rolling_dual_states(slice, k);
            ASSERT_EQ(direct.size(), static_cast<std::size_t>(1));
            ASSERT_EQ(rolling[i].h61, direct[0].h61);
            ASSERT_EQ(rolling[i].h64, direct[0].h64);
        }
    }

    ASSERT_THROW(hash::rolling_token_hashes(tokens, 0), std::invalid_argument);
}

TEST(WinnowEdgeCasesAndShortFallback)
{
    // Window 1 selects every position
    std::vector<std::uint64_t> h = {10, 5, 5, 20, 3, 3};
    auto w1 = fingerprint::winnow_picks(h, 1);
    ASSERT_EQ(w1.size(), h.size());

    // Repeated minima: tie-breaker selects rightmost occurrence in window
    std::vector<std::uint64_t> ties = {5, 10, 5, 10};
    auto wt = fingerprint::winnow_picks(ties, 3);
    // Window [0..2]: min is 5 at rightmost pos 2; Window [1..3]: min is 5 at pos 2.
    ASSERT_EQ(wt.size(), static_cast<std::size_t>(1));
    ASSERT_EQ(wt[0].pos, static_cast<std::size_t>(2));

    // Short non-empty program fallback with k=5 when tokens=3
    std::vector<std::string> short_toks = {"return", "N", ";"};
    auto fp = fingerprint::build_fingerprints(short_toks, 5, 4);
    ASSERT_TRUE(fp.used_short_fallback);
    ASSERT_EQ(fp.effective_k, static_cast<std::size_t>(3));
    ASSERT_FALSE(fp.set.empty());

    // Longer program k=5 must NOT match 3-token fallback slice
    std::vector<std::string> long_toks = {"int", "V", "(", ")", "{", "return", "N", ";", "}"};
    auto fp_long = fingerprint::build_fingerprints(long_toks, 5, 4);
    ASSERT_FALSE(fp_long.used_short_fallback);
    for (auto x : fp.set)
    {
        ASSERT_TRUE(fp_long.set.find(x) == fp_long.set.end());
    }
}

TEST(SimilarityEmptySetsAndWeightedIdf)
{
    std::unordered_set<std::uint64_t> empty1;
    std::unordered_set<std::uint64_t> empty2;
    auto empty_detail = sim::jaccard_detail(empty1, empty2);
    ASSERT_NEAR(empty_detail.percent, 0.0, 1e-9);
    ASSERT_EQ(static_cast<int>(empty_detail.status), static_cast<int>(EvidenceStatus::InsufficientEvidence));

    std::unordered_set<std::uint64_t> a = {1, 2, 3};
    std::unordered_set<std::uint64_t> b = {1, 4};
    std::unordered_set<std::uint64_t> c = {1, 5};
    // Fingerprint 1 appears in all 3 docs (common), while rare 2,3,4,5 have higher IDF.
    auto idf = sim::compute_idf_weights({&a, &b, &c});
    ASSERT_LT(idf[1], idf[2]);

    auto w = sim::weighted_jaccard_detail(a, b, idf);
    ASSERT_EQ(static_cast<int>(w.status), static_cast<int>(EvidenceStatus::Sufficient));
    // Weighted similarity must be strictly less than unweighted 1/4 = 25% because shared element 1 has lowest IDF.
    ASSERT_LT(w.percent, 25.0);
    ASSERT_GT(w.percent, 0.0);
}

TEST(ParallelForIndicesBoundedAndAtomicWrite)
{
    std::vector<int> out(500, 0);
    parallel_for_indices(out.size(), 4, [&out](std::size_t i) {
        out[i] = static_cast<int>(i * 2 + 1);
    }, 17);
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        ASSERT_EQ(out[i], static_cast<int>(i * 2 + 1));
    }

    const auto tmp = std::filesystem::temp_directory_path() / "echotrace_atomic_test.txt";
    io::write_file_atomic(tmp.string(), "hello atomic\n");
    ASSERT_EQ(io::read_file(tmp.string()), "hello atomic\n");
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
}
