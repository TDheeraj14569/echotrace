#include "test_framework.hpp"
#include "echotrace/analysis/analysis.hpp"
#include "echotrace/analysis/benchmark.hpp"
#include "echotrace/reporting/reporting.hpp"

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

using namespace echotrace;

TEST(ReportingValidatesSchemaJsonCsvWithQuotesAndXssSafeHtml)
{
    std::vector<ParsedSource> srcs;
    srcs.push_back(parse_source("int main() { return 0; }", Language::Cpp, "dir/sub, \"quoted\".cpp"));
    srcs.push_back(parse_source("int main() { const char* s = \"<script>alert(1)</script>\"; return 0; }", Language::Cpp, "<script>xss.cpp"));
    srcs.push_back(parse_source("// comment only", Language::Cpp, "isolated.cpp"));

    analysis::AnalysisOptions opts;
    opts.mode = analysis::ComparisonMode::Exhaustive;
    opts.threshold = 0.0;
    opts.threads = 1;
    auto res = analysis::analyze(std::move(srcs), opts);

    reporting::ReportMeta meta;
    meta.root = "fixture_dir";
    meta.timestamp = "2026-12-04T00:00:00";
    meta.duration_ms = 12.5;
    meta.mode = opts.mode;
    meta.similarity_mode = opts.similarity_mode;

    // 1. JSON validation via strict nlohmann::json::parse
    const std::string json_str = reporting::render_json(res, meta);
    const auto parsed = nlohmann::json::parse(json_str);
    ASSERT_EQ(parsed["schema_version"].get<std::string>(), "2.0.0");
    ASSERT_EQ(parsed["files"].size(), static_cast<std::size_t>(3));
    ASSERT_EQ(parsed["graph"]["nodes"].size(), static_cast<std::size_t>(3));
    ASSERT_TRUE(parsed["summary"].contains("possible_pairs"));
    ASSERT_TRUE(parsed["summary"].contains("same_language_pairs"));
    ASSERT_TRUE(parsed["summary"].contains("pruned_pairs"));

    // 2. CSV escaping handles commas and quotes properly
    const std::string csv_str = reporting::render_csv(res, meta);
    ASSERT_TRUE(csv_str.find("\"dir/sub, \"\"quoted\"\".cpp\"") != std::string::npos);

    // 3. HTML must escape raw <script> tags in BOTH filenames and snippets
    const std::string html_str = reporting::render_html(res, meta);
    ASSERT_TRUE(html_str.find("<script>alert(1)</script>") == std::string::npos);
    ASSERT_TRUE(html_str.find("<script>xss.cpp") == std::string::npos);
    ASSERT_TRUE(html_str.find("&lt;script&gt;") != std::string::npos);
}

TEST(BenchmarkSuiteSeededQualityAndPerformance)
{
    analysis::BenchmarkConfig cfg;
    cfg.files = 24;
    cfg.lines_per_file = 40;
    cfg.seed = 42;
    cfg.threads = 2;
    cfg.detection_threshold = 35.0;

    const auto r1 = analysis::run_benchmark_suite(cfg);
    const auto r2 = analysis::run_benchmark_suite(cfg);

    ASSERT_EQ(r1.generated_files, static_cast<std::size_t>(24));
    ASSERT_EQ(r1.overall.tp, r2.overall.tp);
    ASSERT_EQ(r1.overall.fp, r2.overall.fp);
    ASSERT_EQ(r1.overall.tn, r2.overall.tn);
    ASSERT_EQ(r1.overall.fn, r2.overall.fn);
    ASSERT_GT(r1.overall.f1, 0.70);
    ASSERT_FALSE(r1.by_language.empty());
    ASSERT_GE(r1.performance.size(), static_cast<std::size_t>(2));

    const auto bjson = nlohmann::json::parse(analysis::render_benchmark_json(r1));
    ASSERT_EQ(bjson["quality"]["tp"].get<std::size_t>(), r1.overall.tp);
    ASSERT_FALSE(bjson["performance"].empty());
}

TEST(CsvFormulaInjectionMitigationAndBenchmarkSeedAndParams)
{
    std::vector<ParsedSource> srcs;
    srcs.push_back(parse_source("int main() { return 0; }", Language::Cpp, "=cmd|'/C calc'!A0.cpp"));
    srcs.push_back(parse_source("int main() { return 0; }", Language::Cpp, "+evil.cpp"));

    analysis::AnalysisOptions opts;
    opts.mode = analysis::ComparisonMode::Exhaustive;
    opts.threshold = 0.0;
    auto res = analysis::analyze(std::move(srcs), opts);

    reporting::ReportMeta meta;
    meta.root = "formula_test";
    meta.timestamp = "2026-12-05T00:00:00Z";
    const std::string csv = reporting::render_csv(res, meta);
    ASSERT_TRUE(csv.find("\"'=cmd") != std::string::npos);
    ASSERT_TRUE(csv.find("\"'+evil.cpp\"") != std::string::npos);

    analysis::BenchmarkConfig c1;
    c1.files = 60;
    c1.k = 4;
    c1.window = 3;
    c1.seed = 7;
    c1.detection_threshold = 0.0;

    analysis::BenchmarkConfig c2 = c1;
    c2.seed = 99;

    const auto r1 = analysis::run_benchmark_suite(c1);
    const auto r2 = analysis::run_benchmark_suite(c2);
    ASSERT_EQ(r1.config.k, static_cast<std::size_t>(4));
    ASSERT_EQ(r1.config.window, static_cast<std::size_t>(3));
    ASSERT_EQ(r1.config.detection_threshold, 0.0);
    // At threshold=0, every positive pair must be detected (fn == 0).
    ASSERT_EQ(r1.overall.fn, static_cast<std::size_t>(0));
    ASSERT_NE(r1.total_source_bytes, r2.total_source_bytes);
}
