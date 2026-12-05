#ifndef ECHOTRACE_ANALYSIS_BENCHMARK_HPP
#define ECHOTRACE_ANALYSIS_BENCHMARK_HPP

#include "echotrace/analysis/analysis.hpp"
#include "echotrace/core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace echotrace::analysis
{

struct BenchmarkConfig
{
    std::size_t files = 40;
    std::size_t lines_per_file = 60;
    std::size_t k = 5;
    std::size_t window = 4;
    std::uint64_t seed = 42;
    std::size_t threads = 0; // 0 = auto
    double detection_threshold = 35.0;
    SimilarityMode similarity_mode = SimilarityMode::Hybrid;
};

struct ConfusionMatrix
{
    std::size_t tp = 0;
    std::size_t fp = 0;
    std::size_t tn = 0;
    std::size_t fn = 0;
    double precision = 0.0;
    double recall = 0.0;
    double f1 = 0.0;
};

struct CategoryEval
{
    std::string category;
    std::size_t total_pairs = 0;
    std::size_t detected = 0;
    double detection_rate = 0.0;
    double avg_similarity = 0.0;
};

struct LanguageEval
{
    std::string language;
    std::size_t file_count = 0;
    ConfusionMatrix matrix;
};

struct PerformanceRun
{
    std::string label;
    std::string mode;
    std::size_t threads = 1;
    std::size_t possible_pairs = 0;
    std::size_t same_language_pairs = 0;
    std::size_t candidate_pairs = 0;
    std::size_t evaluated_pairs = 0;
    std::size_t pruned_pairs = 0;
    StageTimings timings{};
};

struct BenchmarkReport
{
    BenchmarkConfig config;
    std::string hardware_summary;
    std::size_t generated_files = 0;
    std::size_t total_source_bytes = 0;
    std::size_t total_tokens = 0;
    std::size_t total_ast_symbols = 0;
    std::size_t total_fingerprints = 0;

    ConfusionMatrix overall;
    std::vector<CategoryEval> by_category;
    std::vector<LanguageEval> by_language;
    std::vector<PerformanceRun> performance;
};

/// Execute deterministic seeded synthetic detection-quality evaluation and
/// multi-configuration performance benchmark (Indexed vs Exhaustive, 1T vs MT).
BenchmarkReport run_benchmark_suite(const BenchmarkConfig& config = {});

std::string render_benchmark_text(const BenchmarkReport& report);
std::string render_benchmark_json(const BenchmarkReport& report);

} // namespace echotrace::analysis

#endif // ECHOTRACE_ANALYSIS_BENCHMARK_HPP
