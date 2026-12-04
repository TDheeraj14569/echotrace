#ifndef ECHOTRACE_REPORTING_REPORTING_HPP
#define ECHOTRACE_REPORTING_REPORTING_HPP

#include "echotrace/analysis/analysis.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

namespace echotrace::reporting
{

using analysis::AnalysisResult;

enum class ReportFormat
{
    Text,
    Csv,
    Json,
    Html
};

ReportFormat parse_format(const std::string& name);

struct ReportMeta
{
    std::string root;
    std::string timestamp;
    double duration_ms = 0.0;
    std::size_t k = 5;
    std::size_t window = 4;
    std::size_t ast_k = 5;
    std::size_t ast_window = 4;
    std::size_t threads = 0;
    double threshold = 0.0;
    std::size_t top_n = 0;
    analysis::ComparisonMode mode = analysis::ComparisonMode::Indexed;
    SimilarityMode similarity_mode = SimilarityMode::Hybrid;
    double weight_token = 0.5;
    double weight_ast = 0.5;
    HeaderLanguageDefault header_default = HeaderLanguageDefault::C;
    std::string baseline_path;
};

std::string render_text(const AnalysisResult& result, const ReportMeta& meta);
std::string render_csv(const AnalysisResult& result, const ReportMeta& meta);
std::string render_json(const AnalysisResult& result,
                        const ReportMeta& meta,
                        std::size_t fragment_limit = std::numeric_limits<std::size_t>::max());
std::string render_html(const AnalysisResult& result,
                        const ReportMeta& meta,
                        std::size_t fragment_limit = std::numeric_limits<std::size_t>::max());

std::string render(const AnalysisResult& result,
                   const ReportMeta& meta,
                   ReportFormat format,
                   std::size_t fragment_limit = std::numeric_limits<std::size_t>::max());

} // namespace echotrace::reporting

#endif // ECHOTRACE_REPORTING_REPORTING_HPP
