#include "test_framework.hpp"
#include "echotrace/analysis/analysis.hpp"
#include "echotrace/reporting/reporting.hpp"
#include "echotrace/utilities/io.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace echotrace;

TEST(IntegrationDirectoryEndToEndWithBaselineAndReports)
{
    const auto base_tmp = std::filesystem::temp_directory_path() /
                          ("echotrace_int_" +
                           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto sub_dir = base_tmp / "submissions";
    const auto starter_dir = base_tmp / "starter";
    std::filesystem::create_directories(sub_dir);
    std::filesystem::create_directories(starter_dir);

    const std::string starter_cpp = R"cpp(
        #include <vector>
        int read_count(const std::vector<int>& v) {
            int n = 0;
            for (int x : v) { if (x > 0) ++n; }
            return n;
        }
    )cpp";

    {
        std::ofstream(starter_dir / "template.cpp") << starter_cpp;
        std::ofstream(sub_dir / "s1.cpp") << starter_cpp << R"cpp(
            int custom_algo(int a, int b) {
                int s = 0;
                for (int i = a; i <= b; ++i) { s += i * i; }
                return s;
            }
        )cpp";
        std::ofstream(sub_dir / "s2.cpp") << starter_cpp << R"cpp(
            int renamed_algo(int lo, int hi) {
                int acc = 0;
                for (int k = lo; k <= hi; ++k) { acc += k * k; }
                return acc;
            }
        )cpp";
        std::ofstream(sub_dir / "s3.py") << R"py(
def fib(n):
    if n <= 1:
        return n
    return fib(n - 1) + fib(n - 2)
)py";
    }

    analysis::AnalysisOptions opts;
    opts.baseline_path = starter_dir.string();
    opts.mode = analysis::ComparisonMode::Indexed;
    opts.similarity_mode = SimilarityMode::Hybrid;
    opts.threads = 2;
    opts.threshold = 10.0;

    auto res = analysis::analyze_directory(sub_dir.string(), opts);
    ASSERT_EQ(res.summary.files, static_cast<std::size_t>(3));
    ASSERT_EQ(res.summary.same_language_pairs, static_cast<std::size_t>(1)); // s1.cpp vs s2.cpp only
    ASSERT_EQ(res.matches.size(), static_cast<std::size_t>(1));
    ASSERT_GT(res.summary.baseline_suppressed_token, static_cast<std::size_t>(0));
    ASSERT_GT(res.matches[0].similarity, 80.0);
    ASSERT_EQ(res.graph.summary.isolated_files, static_cast<std::size_t>(1)); // s3.py isolated

    reporting::ReportMeta meta;
    meta.root = sub_dir.string();
    meta.timestamp = "2026-12-04T12:00:00";
    meta.mode = opts.mode;
    meta.similarity_mode = opts.similarity_mode;
    meta.baseline_path = opts.baseline_path;

    const auto out_json = base_tmp / "report.json";
    io::write_file_atomic(out_json.string(), reporting::render_json(res, meta));
    const auto parsed = nlohmann::json::parse(io::read_file(out_json.string()));
    ASSERT_TRUE(parsed["baseline"]["used"].get<bool>());
    ASSERT_EQ(parsed["matches"].size(), static_cast<std::size_t>(1));

    std::error_code ec;
    std::filesystem::remove_all(base_tmp, ec);
}
