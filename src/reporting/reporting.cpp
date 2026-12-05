#include "echotrace/reporting/reporting.hpp"
#include "echotrace/core/version.hpp"
#include "echotrace/utilities/text.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace echotrace::reporting
{

namespace
{

double round2(double v) noexcept
{
    return std::round(v * 100.0) / 100.0;
}

double round4(double v) noexcept
{
    return std::round(v * 10000.0) / 10000.0;
}

std::string fmt_double(double v, int decimals = 2)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
    return std::string(buf);
}

std::string oneline(std::string_view s, std::size_t max_len = 100)
{
    std::string out;
    out.reserve(std::min(s.size(), max_len + 4));
    bool was_space = false;
    for (char c : s)
    {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c == ' ')
        {
            if (was_space) continue;
            was_space = true;
        }
        else
        {
            was_space = false;
        }
        out.push_back(c);
        if (out.size() > max_len + 3) break;
    }
    if (out.size() > max_len)
    {
        std::size_t cut = (max_len >= 3) ? (max_len - 3) : 0;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80)
        {
            --cut;
        }
        out.resize(cut);
        out += "...";
    }
    return out;
}

const std::string& display(const AnalysisResult& r, std::size_t idx)
{
    return r.sources.at(idx).path;
}

const char* mode_name(analysis::ComparisonMode m)
{
    return (m == analysis::ComparisonMode::Indexed) ? "indexed" : "exhaustive";
}

} // namespace

ReportFormat parse_format(const std::string& name)
{
    const auto lower = text::to_lower(text::trim(name));
    if (lower == "text" || lower == "txt") return ReportFormat::Text;
    if (lower == "csv") return ReportFormat::Csv;
    if (lower == "json") return ReportFormat::Json;
    if (lower == "html" || lower == "htm") return ReportFormat::Html;
    throw std::invalid_argument("unknown report format '" + name +
                                "' (expected text, csv, json, or html)");
}

std::string render_text(const AnalysisResult& result, const ReportMeta& meta)
{
    std::ostringstream os;
    os << "EchoTrace Analysis Report (v" << kVersion << ", alg " << kAlgorithmVersion << ")\n";
    os << "====================================================================\n\n";
    os << "Root:            " << meta.root << "\n";
    os << "Generated:       " << meta.timestamp << "\n";
    os << "Duration:        " << fmt_double(meta.duration_ms, 2) << " ms\n";
    os << "Mode:            " << mode_name(meta.mode)
       << " | similarity=" << similarity_mode_name(meta.similarity_mode)
       << " (weights token=" << fmt_double(meta.weight_token)
       << ", ast=" << fmt_double(meta.weight_ast) << ")\n";
    os << "Parameters:      k=" << meta.k << ", w=" << meta.window
       << ", ast_k=" << meta.ast_k << ", ast_w=" << meta.ast_window
       << ", threshold=" << fmt_double(meta.threshold) << "%"
       << ", threads=" << (meta.threads == 0 ? std::string("auto") : std::to_string(meta.threads)) << "\n";
    if (!result.baseline.empty())
    {
        os << "Baseline files:  " << result.baseline.files.size()
           << " (suppressed token_fp=" << result.summary.baseline_suppressed_token
           << ", ast_fp=" << result.summary.baseline_suppressed_ast << ")\n";
    }
    os << "\nSummary\n-------\n";
    os << "Files:                  " << result.summary.files << "\n";
    os << "Possible pairs:         " << result.summary.possible_pairs << "\n";
    os << "Same-language pairs:    " << result.summary.same_language_pairs << "\n";
    os << "Candidate pairs:        " << result.summary.candidate_pairs << "\n";
    os << "Evaluated pairs:        " << result.summary.evaluated_pairs << "\n";
    os << "Pruned pairs:           " << result.summary.pruned_pairs << "\n";
    os << "Highest similarity:     " << fmt_double(result.summary.highest) << "%\n";
    os << "Average similarity:     " << fmt_double(result.summary.average) << "%\n";
    os << "Matches (>= threshold): " << result.summary.matches_above_threshold << "\n";
    os << "Insufficient evidence:  " << result.summary.insufficient_evidence_files << "\n";
    os << "Incomplete parses:      " << result.summary.incomplete_parse_files << "\n";
    os << "Graph components/clust: " << result.graph.summary.component_count
       << " / " << result.graph.summary.cluster_count
       << " (isolated=" << result.graph.summary.isolated_files
       << ", modularity=" << fmt_double(result.graph.summary.modularity, 3) << ")\n\n";

    os << "Ranked Matches\n--------------\n";
    if (result.matches.empty())
    {
        os << "(no qualifying matches)\n";
    }
    else
    {
        std::size_t rank = 1;
        for (const auto& m : result.matches)
        {
            os << "#" << rank++ << " "
               << display(result, m.lhs) << " <-> " << display(result, m.rhs)
               << " [" << language_name(result.sources.at(m.lhs).language) << ", "
               << clone_type_name(m.clone_type) << "]\n"
               << "   Primary=" << fmt_double(m.similarity) << "%"
               << " | Token=" << fmt_double(m.token_similarity) << "%"
               << " | AST=" << fmt_double(m.ast_similarity) << "%"
               << " | Weighted=" << fmt_double(m.weighted_similarity) << "%"
               << " | Cov=(" << fmt_double(m.coverage_a, 1) << "%, "
               << fmt_double(m.coverage_b, 1) << "%)"
               << " | Regions=" << m.region_count
               << " | Funcs=" << m.matched_function_count << "\n"
               << "   Evidence: " << m.explanation << "\n";
        }
    }

    if (!result.function_matches.empty())
    {
        os << "\nFunction-Level Matches (" << result.function_matches.size() << ")\n";
        os << "----------------------------------\n";
        const std::size_t lim = std::min<std::size_t>(25, result.function_matches.size());
        for (std::size_t i = 0; i < lim; ++i)
        {
            const auto& fm = result.function_matches[i];
            os << "- " << fm.lhs_file_path << ":" << fm.lhs_name << " (L" << fm.lhs_start_line << "-" << fm.lhs_end_line << ")"
               << " <-> " << fm.rhs_file_path << ":" << fm.rhs_name << " (L" << fm.rhs_start_line << "-" << fm.rhs_end_line << ")"
               << " | hybrid=" << fmt_double(fm.hybrid_similarity) << "% (" << clone_type_name(fm.clone_type) << ")\n";
        }
    }

    if (!result.warnings.empty())
    {
        os << "\nWarnings\n--------\n";
        for (const auto& w : result.warnings)
        {
            os << "- " << w << "\n";
        }
    }
    return os.str();
}

std::string render_csv(const AnalysisResult& result, const ReportMeta& /*meta*/)
{
    std::ostringstream os;
    os << "rank,file_a,file_b,language,similarity,token_similarity,ast_similarity,"
       << "hybrid_similarity,weighted_similarity,coverage_a,coverage_b,"
       << "containment_a,containment_b,max_containment,"
       << "shared_token_fingerprints,shared_ast_fingerprints,"
       << "matched_tokens_a,matched_tokens_b,longest_region_tokens,"
       << "region_count,matched_function_count,clone_type,evidence_status\n";
    std::size_t rank = 1;
    for (const auto& m : result.matches)
    {
        os << rank++ << ','
           << text::csv_escape(display(result, m.lhs)) << ','
           << text::csv_escape(display(result, m.rhs)) << ','
           << text::csv_escape(language_name(result.sources.at(m.lhs).language)) << ','
           << fmt_double(m.similarity) << ','
           << fmt_double(m.token_similarity) << ','
           << fmt_double(m.ast_similarity) << ','
           << fmt_double(m.hybrid_similarity) << ','
           << fmt_double(m.weighted_similarity) << ','
           << fmt_double(m.coverage_a) << ','
           << fmt_double(m.coverage_b) << ','
           << fmt_double(m.containment_a) << ','
           << fmt_double(m.containment_b) << ','
           << fmt_double(m.max_containment) << ','
           << m.shared_token_fingerprints << ','
           << m.shared_ast_fingerprints << ','
           << m.matched_tokens_a << ','
           << m.matched_tokens_b << ','
           << m.longest_region_tokens << ','
           << m.region_count << ','
           << m.matched_function_count << ','
           << text::csv_escape(clone_type_name(m.clone_type)) << ','
           << text::csv_escape(evidence_status_name(m.evidence_status)) << '\n';
    }
    return os.str();
}

std::string render_json(const AnalysisResult& result,
                        const ReportMeta& meta,
                        std::size_t fragment_limit)
{
    nlohmann::json j;
    j["schema_version"] = kJsonSchemaVersion;
    j["tool"] = "EchoTrace";
    j["version"] = kVersion;
    j["algorithm_version"] = kAlgorithmVersion;
    j["parser"] = std::string("tree-sitter ") + kTreeSitterVersion;
    j["root"] = meta.root;
    j["timestamp"] = meta.timestamp;
    j["duration_ms"] = round2(meta.duration_ms > 0.0 ? meta.duration_ms : result.summary.timings.total_ms);

    j["parameters"] = {
        {"k", meta.k},
        {"window", meta.window},
        {"ast_k", meta.ast_k},
        {"ast_window", meta.ast_window},
        {"threads", meta.threads},
        {"threshold", round2(meta.threshold)},
        {"top_n", meta.top_n},
        {"mode", mode_name(meta.mode)},
        {"similarity_mode", similarity_mode_name(meta.similarity_mode)},
        {"weights", {{"token", round2(meta.weight_token)}, {"ast", round2(meta.weight_ast)}}},
        {"header_default", meta.header_default == HeaderLanguageDefault::Cpp ? "cpp" : "c"},
        {"baseline_path", meta.baseline_path}
    };

    nlohmann::json base_files = nlohmann::json::array();
    for (const auto& bf : result.baseline.files)
    {
        base_files.push_back({
            {"path", bf.path},
            {"language", language_name(bf.language)},
            {"parse_status", parse_status_name(bf.parse_status)},
            {"token_fingerprints", bf.token_fingerprints},
            {"ast_fingerprints", bf.ast_fingerprints}
        });
    }
    j["baseline"] = {
        {"used", !result.baseline.empty()},
        {"file_count", result.baseline.files.size()},
        {"files", std::move(base_files)},
        {"suppressed_token_fingerprints", result.summary.baseline_suppressed_token},
        {"suppressed_ast_fingerprints", result.summary.baseline_suppressed_ast}
    };

    nlohmann::json files_arr = nlohmann::json::array();
    for (const auto& s : result.sources)
    {
        nlohmann::json diags = nlohmann::json::array();
        for (const auto& d : s.diagnostics)
        {
            diags.push_back({
                {"message", d.message},
                {"line", d.line},
                {"column", d.column},
                {"offset", d.offset},
                {"length", d.length}
            });
        }
        files_arr.push_back({
            {"id", s.file_id},
            {"path", s.path},
            {"language", language_name(s.language)},
            {"language_slug", language_slug(s.language)},
            {"size_bytes", s.size_bytes},
            {"parse_status", parse_status_name(s.parse_status)},
            {"evidence_status", evidence_status_name(s.evidence_status)},
            {"tokens", s.tokens.size()},
            {"ast_symbols", s.ast_symbols.size()},
            {"token_fingerprints", s.effective_token_fp().set.size()},
            {"ast_fingerprints", s.effective_ast_fp().set.size()},
            {"baseline_suppressed_token", s.baseline_suppressed_token},
            {"baseline_suppressed_ast", s.baseline_suppressed_ast},
            {"functions_extracted", s.functions.size()},
            {"has_syntax_errors", s.has_syntax_errors()},
            {"diagnostics", std::move(diags)}
        });
    }
    j["files"] = std::move(files_arr);

    j["summary"] = {
        {"files", result.summary.files},
        {"possible_pairs", result.summary.possible_pairs},
        {"same_language_pairs", result.summary.same_language_pairs},
        {"candidate_pairs", result.summary.candidate_pairs},
        {"evaluated_pairs", result.summary.evaluated_pairs},
        {"pruned_pairs", result.summary.pruned_pairs},
        {"comparisons", result.summary.evaluated_pairs},
        {"highest_similarity", round2(result.summary.highest)},
        {"average_similarity", round2(result.summary.average)},
        {"matches_above_threshold", result.summary.matches_above_threshold},
        {"total_token_fingerprints", result.summary.total_token_fingerprints},
        {"total_ast_fingerprints", result.summary.total_ast_fingerprints},
        {"total_fingerprints", result.summary.total_token_fingerprints + result.summary.total_ast_fingerprints},
        {"insufficient_evidence_files", result.summary.insufficient_evidence_files},
        {"incomplete_parse_files", result.summary.incomplete_parse_files},
        {"baseline_suppressed_token", result.summary.baseline_suppressed_token},
        {"baseline_suppressed_ast", result.summary.baseline_suppressed_ast},
        {"normalization", {{"parens_collapsed", result.summary.normalization.parens_collapsed}}},
        {"timings", {
            {"discovery_ms", round2(result.summary.timings.discovery_ms)},
            {"baseline_ms", round2(result.summary.timings.baseline_ms)},
            {"parsing_ms", round2(result.summary.timings.parsing_ms)},
            {"indexing_ms", round2(result.summary.timings.indexing_ms)},
            {"comparison_ms", round2(result.summary.timings.comparison_ms)},
            {"fragments_ms", round2(result.summary.timings.fragments_ms)},
            {"graph_ms", round2(result.summary.timings.graph_ms)},
            {"total_ms", round2(result.summary.timings.total_ms)}
        }}
    };

    j["warnings"] = result.warnings;

    nlohmann::json matches_arr = nlohmann::json::array();
    const std::size_t with_frags = std::min(fragment_limit, result.matches.size());
    for (std::size_t idx = 0; idx < result.matches.size(); ++idx)
    {
        const auto& m = result.matches[idx];
        nlohmann::json mj = {
            {"rank", idx + 1},
            {"lhs", m.lhs},
            {"rhs", m.rhs},
            {"file_a", display(result, m.lhs)},
            {"file_b", display(result, m.rhs)},
            {"language", language_name(result.sources.at(m.lhs).language)},
            {"similarity", round2(m.similarity)},
            {"token_similarity", round2(m.token_similarity)},
            {"ast_similarity", round2(m.ast_similarity)},
            {"hybrid_similarity", round2(m.hybrid_similarity)},
            {"weighted_similarity", round2(m.weighted_similarity)},
            {"shared_token_fingerprints", m.shared_token_fingerprints},
            {"shared_ast_fingerprints", m.shared_ast_fingerprints},
            {"shared_fingerprints", m.shared_token_fingerprints + m.shared_ast_fingerprints},
            {"matched_tokens_a", m.matched_tokens_a},
            {"matched_tokens_b", m.matched_tokens_b},
            {"coverage_a", round2(m.coverage_a)},
            {"coverage_b", round2(m.coverage_b)},
            {"containment_a", round2(m.containment_a)},
            {"containment_b", round2(m.containment_b)},
            {"max_containment", round2(m.max_containment)},
            {"longest_region_tokens", m.longest_region_tokens},
            {"region_count", m.region_count},
            {"matched_function_count", m.matched_function_count},
            {"clone_type", clone_type_name(m.clone_type)},
            {"evidence_status", evidence_status_name(m.evidence_status)},
            {"explanation", m.explanation}
        };

        if (idx < with_frags)
        {
            nlohmann::json frags_arr = nlohmann::json::array();
            for (const auto& r : m.regions)
            {
                frags_arr.push_back({
                    {"a_offset", r.a_offset},
                    {"a_length", r.a_length},
                    {"a_start_line", r.a_start_line},
                    {"a_start_col", r.a_start_col},
                    {"a_end_line", r.a_end_line},
                    {"a_end_col", r.a_end_col},
                    {"a_token_start", r.a_token_start},
                    {"a_token_end", r.a_token_end},
                    {"a_text", r.a_text},
                    {"b_offset", r.b_offset},
                    {"b_length", r.b_length},
                    {"b_start_line", r.b_start_line},
                    {"b_start_col", r.b_start_col},
                    {"b_end_line", r.b_end_line},
                    {"b_end_col", r.b_end_col},
                    {"b_token_start", r.b_token_start},
                    {"b_token_end", r.b_token_end},
                    {"b_text", r.b_text},
                    {"matched_tokens", r.matched_tokens},
                    {"exact_lexical_match", r.exact_lexical_match},
                    {"anchor_count", r.anchor_count},
                    {"evidence_channel", r.evidence_channel}
                });
            }
            mj["fragments"] = std::move(frags_arr);
        }
        matches_arr.push_back(std::move(mj));
    }
    j["matches"] = std::move(matches_arr);

    nlohmann::json funcs_arr = nlohmann::json::array();
    for (const auto& fm : result.function_matches)
    {
        funcs_arr.push_back({
            {"lhs_file", fm.lhs_file},
            {"rhs_file", fm.rhs_file},
            {"file_a", fm.lhs_file_path},
            {"file_b", fm.rhs_file_path},
            {"func_a", fm.lhs_name},
            {"func_b", fm.rhs_name},
            {"kind", fm.kind},
            {"lhs_start_line", fm.lhs_start_line},
            {"lhs_end_line", fm.lhs_end_line},
            {"rhs_start_line", fm.rhs_start_line},
            {"rhs_end_line", fm.rhs_end_line},
            {"token_similarity", round2(fm.token_similarity)},
            {"ast_similarity", round2(fm.ast_similarity)},
            {"hybrid_similarity", round2(fm.hybrid_similarity)},
            {"clone_type", clone_type_name(fm.clone_type)}
        });
    }
    j["function_matches"] = std::move(funcs_arr);

    // Embed full graph object directly from graph serializer.
    j["graph"] = nlohmann::json::parse(graph::render_graph_json(result.graph));

    // Also keep round4 utility used for precision formatting consistency.
    (void)round4(0.0);

    return j.dump(2) + "\n";
}

std::string render_html(const AnalysisResult& result,
                        const ReportMeta& meta,
                        std::size_t fragment_limit)
{
    std::ostringstream os;
    os << "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n";
    os << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    os << "<title>EchoTrace Analysis Report</title>\n<style>\n";
    os << "body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;"
       << "margin:0;background:#121417;color:#e8e6e1;line-height:1.5;}\n";
    os << ".wrap{max-width:1180px;margin:0 auto;padding:28px;}\n";
    os << "h1{font-size:1.5rem;margin:0 0 6px;color:#f3f1ec;}\n";
    os << "h2{font-size:1.1rem;margin:28px 0 12px;border-bottom:1px solid #2b3038;padding-bottom:6px;color:#d6d3cd;}\n";
    os << ".meta{color:#9ca3af;font-size:.86rem;margin-bottom:20px;}\n";
    os << ".cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:12px;margin:16px 0 24px;}\n";
    os << ".card{background:#191c20;border:1px solid #2b3038;border-radius:8px;padding:12px 14px;}\n";
    os << ".card .v{font-size:1.35rem;font-weight:700;font-variant-numeric:tabular-nums;}\n";
    os << ".card .l{font-size:.72rem;text-transform:uppercase;letter-spacing:.05em;color:#9ca3af;}\n";
    os << "table{border-collapse:collapse;width:100%;background:#191c20;border:1px solid #2b3038;border-radius:8px;overflow:hidden;}\n";
    os << "th,td{padding:9px 12px;text-align:left;border-bottom:1px solid #262a30;font-size:.86rem;}\n";
    os << "th{background:#1f2328;font-size:.73rem;text-transform:uppercase;letter-spacing:.04em;color:#9ca3af;}\n";
    os << ".pct{font-variant-numeric:tabular-nums;font-weight:600;}\n";
    os << ".hi{color:#e06c75;}.mid{color:#d19a66;}.lo{color:#4d9e72;}\n";
    os << ".badge{display:inline-block;padding:2px 8px;border-radius:4px;font-size:.76rem;background:#23332b;color:#73c095;border:1px solid #2f6f4e;}\n";
    os << ".pair{margin:16px 0;padding:14px;background:#191c20;border:1px solid #2b3038;border-radius:8px;}\n";
    os << ".frag{background:#0e1013;color:#d8dee9;border:1px solid #262a30;border-radius:6px;padding:10px 12px;"
       << "font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:.8rem;"
       << "white-space:pre-wrap;margin:6px 0 12px;overflow-x:auto;}\n";
    os << ".lab{color:#9ca3af;font-size:.74rem;text-transform:uppercase;letter-spacing:.04em;}\n";
    os << "</style>\n</head>\n<body><div class=\"wrap\">\n";
    os << "<h1>EchoTrace Code-Clone Analysis Report</h1>\n";
    os << "<div class=\"meta\">Engine v" << text::html_escape(kVersion)
       << " (" << text::html_escape(kAlgorithmVersion) << ") &middot; Root: "
       << text::html_escape(meta.root)
       << " &middot; " << text::html_escape(meta.timestamp)
       << " &middot; mode=" << mode_name(meta.mode)
       << " &middot; similarity=" << similarity_mode_name(meta.similarity_mode)
       << " &middot; " << fmt_double(meta.duration_ms) << " ms</div>\n";

    const auto cls = [](double s)
    {
        return s >= 70.0 ? "hi" : (s >= 30.0 ? "mid" : "lo");
    };

    os << "<div class=\"cards\">\n";
    auto card = [&](const char* label, const std::string& value, const char* extra = "")
    {
        os << "<div class=\"card\"><div class=\"l\">" << label << "</div>"
           << "<div class=\"v " << extra << "\">" << text::html_escape(value) << "</div></div>\n";
    };
    card("Files", std::to_string(result.summary.files));
    card("Same-Lang Pairs", std::to_string(result.summary.same_language_pairs));
    card("Evaluated / Pruned", std::to_string(result.summary.evaluated_pairs) + " / " + std::to_string(result.summary.pruned_pairs));
    card("Highest", fmt_double(result.summary.highest) + "%", cls(result.summary.highest));
    card("Average", fmt_double(result.summary.average) + "%", cls(result.summary.average));
    card("Matches", std::to_string(result.summary.matches_above_threshold));
    card("Clusters", std::to_string(result.graph.summary.cluster_count));
    card("Baseline Suppressed", std::to_string(result.summary.baseline_suppressed_token + result.summary.baseline_suppressed_ast));
    os << "</div>\n";

    os << "<h2>Ranked Matches</h2>\n<table>\n<thead><tr>"
       << "<th>#</th><th>File A</th><th>File B</th><th>Lang</th><th>Primary</th>"
       << "<th>Token</th><th>AST</th><th>Weighted</th><th>Cov A/B</th><th>Class</th><th>Regions</th>"
       << "</tr></thead>\n<tbody>\n";
    std::size_t rank = 1;
    for (const auto& m : result.matches)
    {
        os << "<tr><td>" << rank++ << "</td>"
           << "<td>" << text::html_escape(display(result, m.lhs)) << "</td>"
           << "<td>" << text::html_escape(display(result, m.rhs)) << "</td>"
           << "<td>" << text::html_escape(language_name(result.sources.at(m.lhs).language)) << "</td>"
           << "<td class=\"pct " << cls(m.similarity) << "\">" << fmt_double(m.similarity) << "%</td>"
           << "<td class=\"pct\">" << fmt_double(m.token_similarity) << "%</td>"
           << "<td class=\"pct\">" << fmt_double(m.ast_similarity) << "%</td>"
           << "<td class=\"pct\">" << fmt_double(m.weighted_similarity) << "%</td>"
           << "<td>" << fmt_double(m.coverage_a, 1) << "% / " << fmt_double(m.coverage_b, 1) << "%</td>"
           << "<td><span class=\"badge\">" << text::html_escape(clone_type_name(m.clone_type)) << "</span></td>"
           << "<td>" << m.region_count << "</td></tr>\n";
    }
    os << "</tbody></table>\n";

    os << "<h2>Relationship Graph Clusters</h2>\n<table>\n<thead><tr>"
       << "<th>Cluster</th><th>Nodes</th><th>Edges</th><th>Avg Sim</th><th>Max Sim</th><th>Density</th>"
       << "</tr></thead>\n<tbody>\n";
    for (const auto& c : result.graph.clusters)
    {
        os << "<tr><td>Cluster #" << c.cluster_id << "</td>"
           << "<td>" << c.node_count << "</td>"
           << "<td>" << c.edge_count << "</td>"
           << "<td>" << fmt_double(c.avg_similarity) << "%</td>"
           << "<td>" << fmt_double(c.strongest_similarity) << "%</td>"
           << "<td>" << fmt_double(c.density, 3) << "</td></tr>\n";
    }
    os << "</tbody></table>\n";

    const std::size_t with_frags = std::min(fragment_limit, result.matches.size());
    if (with_frags > 0)
    {
        os << "<h2>Matched Evidence Regions</h2>\n";
        for (std::size_t idx = 0; idx < with_frags; ++idx)
        {
            const auto& m = result.matches[idx];
            if (m.regions.empty()) continue;
            os << "<div class=\"pair\"><strong>#" << (idx + 1) << " "
               << text::html_escape(display(result, m.lhs)) << " &harr; "
               << text::html_escape(display(result, m.rhs)) << "</strong> &mdash; "
               << text::html_escape(m.explanation) << "\n";
            for (const auto& r : m.regions)
            {
                os << "<div class=\"lab\">A (L" << r.a_start_line << "-" << r.a_end_line
                   << ", " << r.matched_tokens << " tokens)</div>"
                   << "<div class=\"frag\">" << text::html_escape(oneline(r.a_text, 240)) << "</div>\n";
                os << "<div class=\"lab\">B (L" << r.b_start_line << "-" << r.b_end_line
                   << ")</div>"
                   << "<div class=\"frag\">" << text::html_escape(oneline(r.b_text, 240)) << "</div>\n";
            }
            os << "</div>\n";
        }
    }

    if (!result.warnings.empty())
    {
        os << "<h2>Warnings</h2><ul>\n";
        for (const auto& w : result.warnings)
        {
            os << "<li>" << text::html_escape(w) << "</li>\n";
        }
        os << "</ul>\n";
    }

    os << "<p class=\"meta\">Note: EchoTrace reports deterministic lexical, AST, and graph relationships. "
       << "Similarity metrics provide analytical evidence and do not establish authorship or copying direction.</p>\n";
    os << "</div></body></html>\n";
    return os.str();
}

std::string render(const AnalysisResult& result,
                   const ReportMeta& meta,
                   ReportFormat format,
                   std::size_t fragment_limit)
{
    switch (format)
    {
    case ReportFormat::Text: return render_text(result, meta);
    case ReportFormat::Csv:  return render_csv(result, meta);
    case ReportFormat::Json: return render_json(result, meta, fragment_limit);
    case ReportFormat::Html: return render_html(result, meta, fragment_limit);
    }
    return {};
}

} // namespace echotrace::reporting
