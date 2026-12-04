#include "echotrace/analysis/benchmark.hpp"

#include <iostream>

int main()
{
    echotrace::analysis::BenchmarkConfig cfg;
    cfg.files = 60;
    cfg.lines_per_file = 60;
    cfg.seed = 42;
    cfg.detection_threshold = 35.0;

    const auto report = echotrace::analysis::run_benchmark_suite(cfg);
    std::cout << echotrace::analysis::render_benchmark_text(report);
    return 0;
}
