// EchoTrace command-line interface.
// Supports explicit subcommands (`analyze`, `compare`, `benchmark`) as well as
// backward-compatible positional usage (`<dir>` or `<left> <right>`).

#include "echotrace/analysis/analysis.hpp"
#include "echotrace/analysis/baseline.hpp"
#include "echotrace/analysis/benchmark.hpp"
#include "echotrace/core/language.hpp"
#include "echotrace/core/version.hpp"
#include "echotrace/parsing/document.hpp"
#include "echotrace/reporting/reporting.hpp"
#include "echotrace/similarity/similarity.hpp"
#include "echotrace/utilities/io.hpp"
#include "echotrace/utilities/text.hpp"
#include "echotrace/utilities/thread_pool.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{

namespace stdfs = std::filesystem;
using namespace echotrace;

enum class CommandKind
{
    Auto,
    Analyze,
    Compare,
    Benchmark
};

struct Cli
{
    CommandKind command = CommandKind::Auto;
    bool help = false;
    bool version = false;
    bool self_test = false;

    std::size_t k = 5;
    std::size_t window = 4;
    std::size_t threads = 0; // 0 == auto
    double threshold = 0.0;
    bool has_threshold = false;
    std::size_t top_n = 0;   // 0 == all
    std::size_t max_file_bytes = 16ULL * 1024ULL * 1024ULL;

    analysis::ComparisonMode mode = analysis::ComparisonMode::Indexed;
    SimilarityMode similarity_mode = SimilarityMode::Hybrid;
    double weight_token = 0.5;
    double weight_ast = 0.5;
    bool no_normalize = false;

    Language force_language = Language::Unknown;
    HeaderLanguageDefault header_default = HeaderLanguageDefault::C;
    std::string baseline;
    std::string manifest;

    // Benchmark options
    std::size_t bench_files = 40;
    std::size_t bench_lines = 60;
    std::uint64_t bench_seed = 42;

    std::string format; // empty -> auto per command
    std::string output;
    std::vector<std::string> paths;
};

bool starts_with(std::string_view s, std::string_view prefix)
{
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

std::size_t parse_uint(std::string_view raw, std::string_view opt, bool allow_zero)
{
    std::string t(raw);
    if (t.empty() || t[0] == '-' || t[0] == '+')
    {
        throw std::invalid_argument(std::string(opt) + " expects a non-negative integer");
    }
    std::size_t consumed = 0;
    unsigned long long val = 0;
    try
    {
        val = std::stoull(t, &consumed, 10);
    }
    catch (const std::exception&)
    {
        throw std::invalid_argument(std::string(opt) + " expects an integer");
    }
    if (consumed != t.size() || (!allow_zero && val == 0))
    {
        throw std::invalid_argument(std::string(opt) +
            (allow_zero ? " expects an integer >= 0" : " expects a positive integer"));
    }
    if (val > static_cast<unsigned long long>(std::numeric_limits<std::size_t>::max()))
    {
        throw std::out_of_range(std::string(opt) + " exceeds maximum integer size");
    }
    return static_cast<std::size_t>(val);
}

double parse_percent(std::string_view raw, std::string_view opt)
{
    std::string t(raw);
    std::size_t consumed = 0;
    double val = 0.0;
    try
    {
        val = std::stod(t, &consumed);
    }
    catch (const std::exception&)
    {
        throw std::invalid_argument(std::string(opt) + " expects a finite number in [0, 100]");
    }
    if (consumed != t.size() || !std::isfinite(val))
    {
        throw std::invalid_argument(std::string(opt) + " expects a finite number in [0, 100]");
    }
    if (val < 0.0 || val > 100.0)
    {
        throw std::invalid_argument(std::string(opt) + " must be within [0, 100]");
    }
    return val;
}

void parse_weights(std::string_view raw, double& w_tok, double& w_ast)
{
    const auto comma = raw.find(',');
    if (comma == std::string_view::npos)
    {
        throw std::invalid_argument("--weights expects 'token_weight,ast_weight' (e.g. 0.5,0.5)");
    }
    const std::string a(raw.substr(0, comma));
    const std::string b(raw.substr(comma + 1));
    std::size_t ca = 0, cb = 0;
    double va = 0.0, vb = 0.0;
    try
    {
        va = std::stod(a, &ca);
        vb = std::stod(b, &cb);
    }
    catch (const std::exception&)
    {
        throw std::invalid_argument("--weights expects finite non-negative numbers");
    }
    if (ca != a.size() || cb != b.size() || !std::isfinite(va) || !std::isfinite(vb) ||
        va < 0.0 || vb < 0.0 || (va + vb) <= 0.0)
    {
        throw std::invalid_argument("--weights values must be finite, >= 0, and sum > 0");
    }
    w_tok = va / (va + vb);
    w_ast = vb / (va + vb);
}

SimilarityMode parse_similarity_mode(std::string_view raw)
{
    const auto lower = text::to_lower(text::trim(raw));
    if (lower == "token") return SimilarityMode::Token;
    if (lower == "ast") return SimilarityMode::Ast;
    if (lower == "hybrid") return SimilarityMode::Hybrid;
    throw std::invalid_argument("unknown --similarity mode '" + std::string(raw) +
                                "' (expected token, ast, or hybrid)");
}

analysis::ComparisonMode parse_comparison_mode(std::string_view raw)
{
    const auto lower = text::to_lower(text::trim(raw));
    if (lower == "indexed") return analysis::ComparisonMode::Indexed;
    if (lower == "exhaustive") return analysis::ComparisonMode::Exhaustive;
    throw std::invalid_argument("unknown --mode '" + std::string(raw) +
                                "' (expected indexed or exhaustive)");
}

HeaderLanguageDefault parse_header_default(std::string_view raw)
{
    const auto lower = text::to_lower(text::trim(raw));
    if (lower == "c") return HeaderLanguageDefault::C;
    if (lower == "cpp" || lower == "c++") return HeaderLanguageDefault::Cpp;
    throw std::invalid_argument("unknown --header-language '" + std::string(raw) + "' (expected c or cpp)");
}

Cli parse_args(int argc, char* argv[])
{
    Cli cli;
    int start_idx = 1;

    if (argc > 1)
    {
        const std::string_view first(argv[1]);
        if (first == "analyze" || first == "analyse")
        {
            cli.command = CommandKind::Analyze;
            start_idx = 2;
        }
        else if (first == "compare")
        {
            cli.command = CommandKind::Compare;
            start_idx = 2;
        }
        else if (first == "benchmark")
        {
            cli.command = CommandKind::Benchmark;
            start_idx = 2;
        }
    }

    for (int i = start_idx; i < argc; ++i)
    {
        const std::string_view arg(argv[i]);
        auto take_next = [&](std::string_view opt) -> std::string_view
        {
            if (i + 1 >= argc)
            {
                throw std::invalid_argument(std::string(opt) + " requires a value");
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h") cli.help = true;
        else if (arg == "--version" || arg == "-v") cli.version = true;
        else if (arg == "--self-test") cli.self_test = true;
        else if (arg == "--k" || arg == "-k") cli.k = parse_uint(take_next(arg), arg, false);
        else if (starts_with(arg, "--k=")) cli.k = parse_uint(arg.substr(4), "--k", false);
        else if (arg == "--window" || arg == "--w" || arg == "-w") cli.window = parse_uint(take_next(arg), arg, false);
        else if (starts_with(arg, "--window=")) cli.window = parse_uint(arg.substr(9), "--window", false);
        else if (starts_with(arg, "--w=")) cli.window = parse_uint(arg.substr(4), "--w", false);
        else if (arg == "--threads" || arg == "-j") cli.threads = parse_uint(take_next(arg), arg, true);
        else if (starts_with(arg, "--threads=")) cli.threads = parse_uint(arg.substr(10), "--threads", true);
        else if (arg == "--threshold" || arg == "--min") { cli.threshold = parse_percent(take_next(arg), arg); cli.has_threshold = true; }
        else if (starts_with(arg, "--threshold=")) { cli.threshold = parse_percent(arg.substr(12), "--threshold"); cli.has_threshold = true; }
        else if (arg == "--top" || arg == "--top-n") cli.top_n = parse_uint(take_next(arg), arg, true);
        else if (starts_with(arg, "--top=")) cli.top_n = parse_uint(arg.substr(6), "--top", true);
        else if (arg == "--max-file-bytes") cli.max_file_bytes = parse_uint(take_next(arg), arg, true);
        else if (starts_with(arg, "--max-file-bytes=")) cli.max_file_bytes = parse_uint(arg.substr(17), "--max-file-bytes", true);
        else if (arg == "--mode") cli.mode = parse_comparison_mode(take_next(arg));
        else if (starts_with(arg, "--mode=")) cli.mode = parse_comparison_mode(arg.substr(7));
        else if (arg == "--similarity") cli.similarity_mode = parse_similarity_mode(take_next(arg));
        else if (starts_with(arg, "--similarity=")) cli.similarity_mode = parse_similarity_mode(arg.substr(13));
        else if (arg == "--weights") parse_weights(take_next(arg), cli.weight_token, cli.weight_ast);
        else if (starts_with(arg, "--weights=")) parse_weights(arg.substr(10), cli.weight_token, cli.weight_ast);
        else if (arg == "--baseline") cli.baseline = std::string(take_next(arg));
        else if (starts_with(arg, "--baseline=")) cli.baseline = std::string(arg.substr(11));
        else if (arg == "--manifest") cli.manifest = std::string(take_next(arg));
        else if (starts_with(arg, "--manifest=")) cli.manifest = std::string(arg.substr(11));
        else if (arg == "--language")
        {
            const auto v = take_next(arg);
            cli.force_language = parse_language_name(v);
            if (cli.force_language == Language::Unknown)
            {
                throw std::invalid_argument("unknown --language '" + std::string(v) + "'");
            }
        }
        else if (starts_with(arg, "--language="))
        {
            const auto v = arg.substr(11);
            cli.force_language = parse_language_name(v);
            if (cli.force_language == Language::Unknown)
            {
                throw std::invalid_argument("unknown --language '" + std::string(v) + "'");
            }
        }
        else if (arg == "--header-language") cli.header_default = parse_header_default(take_next(arg));
        else if (starts_with(arg, "--header-language=")) cli.header_default = parse_header_default(arg.substr(18));
        else if (arg == "--format") cli.format = std::string(take_next(arg));
        else if (starts_with(arg, "--format=")) cli.format = std::string(arg.substr(9));
        else if (arg == "--output" || arg == "-o") cli.output = std::string(take_next(arg));
        else if (starts_with(arg, "--output=")) cli.output = std::string(arg.substr(9));
        else if (arg == "--no-normalize") cli.no_normalize = true;
        else if (arg == "--dir") cli.paths.emplace_back(take_next(arg));
        else if (arg == "--files") cli.bench_files = parse_uint(take_next(arg), arg, false);
        else if (starts_with(arg, "--files=")) cli.bench_files = parse_uint(arg.substr(8), "--files", false);
        else if (arg == "--lines") cli.bench_lines = parse_uint(take_next(arg), arg, false);
        else if (starts_with(arg, "--lines=")) cli.bench_lines = parse_uint(arg.substr(8), "--lines", false);
        else if (arg == "--seed") cli.bench_seed = parse_uint(take_next(arg), arg, true);
        else if (starts_with(arg, "--seed=")) cli.bench_seed = parse_uint(arg.substr(7), "--seed", true);
        else if (!arg.empty() && arg[0] == '-')
        {
            throw std::invalid_argument("unknown option '" + std::string(arg) + "'");
        }
        else
        {
            cli.paths.emplace_back(arg);
        }
    }

    return cli;
}

void print_usage(std::ostream& out, std::string_view exe)
{
    out << "EchoTrace " << kVersion << " (algorithm " << kAlgorithmVersion << ")\n"
        << "Explainable code-clone detection and provenance analysis platform\n\n"
        << "Usage:\n"
        << "  " << exe << " analyze <dir_or_files...> [options]\n"
        << "  " << exe << " compare <left_file> <right_file> [options]\n"
        << "  " << exe << " benchmark [options]\n"
        << "  " << exe << " <directory> [options]                 (positional shorthand)\n"
        << "  " << exe << " <left_file> <right_file> [options]    (positional two-file shorthand)\n"
        << "  " << exe << " --self-test | --version | --help\n\n"
        << "Analysis options:\n"
        << "  --similarity token|ast|hybrid  scoring technique (default: hybrid)\n"
        << "  --mode exhaustive|indexed      comparison search strategy (default: indexed)\n"
        << "  --weights W_TOK,W_AST          hybrid weights (default: 0.5,0.5)\n"
        << "  -k, --k N                      k-gram size >= 1 (default: 5)\n"
        << "  -w, --window N                 winnowing window >= 1 (default: 4)\n"
        << "  --threshold, --min PCT         minimum similarity percentage [0,100] (default: 0)\n"
        << "  --top N                        keep top N matches, 0 = all (default: 0)\n"
        << "  --max-file-bytes N             skip files larger than N bytes, 0 = unlimited (default: 16777216)\n"
        << "  -j, --threads N                worker threads, 0 = auto (default: 0)\n"
        << "  --baseline PATH                starter/boilerplate file or directory\n"
        << "  --language LANG                force language (c|cpp|python|java|js|ts)\n"
        << "  --header-language c|cpp        default handling for .h headers (default: c)\n"
        << "  --manifest FILE                JSON manifest mapping collision-safe paths\n"
        << "  --no-normalize                 disable identifier/literal/type normalization & paren collapsing\n\n"
        << "Benchmark options:\n"
        << "  --files N                      synthetic benchmark files (default: 40)\n"
        << "  --lines N                      approximate lines per file (default: 60)\n"
        << "  --seed N                       deterministic PRNG seed (default: 42)\n\n"
        << "Output options:\n"
        << "  --format text|csv|json|html    report format (default: text)\n"
        << "  -o, --output FILE              write report atomically to FILE\n";
}

void print_version(std::ostream& out)
{
    out << "EchoTrace " << kVersion << "\n"
        << "Algorithm: " << kAlgorithmVersion << "\n"
        << "Schema:    " << kJsonSchemaVersion << "\n"
        << "Parser:    tree-sitter " << kTreeSitterVersion << "\n"
        << "Languages: C (.c), C++ (.cpp/.cc/.cxx/.hpp/.hh/.hxx), Headers (.h default c), "
        << "Python (.py/.pyw), Java (.java), JavaScript (.js/.jsx), TypeScript (.ts/.tsx)\n";
}

std::string now_iso()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    std::ostringstream os;
    os << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    return os.str();
}

analysis::AnalysisOptions build_analysis_options(const Cli& cli)
{
    analysis::AnalysisOptions opts;
    opts.k = cli.k;
    opts.window = cli.window;
    opts.ast_k = cli.k;
    opts.ast_window = cli.window;
    opts.threads = cli.threads;
    opts.threshold = cli.threshold;
    opts.top_n = cli.top_n;
    opts.max_file_bytes = cli.max_file_bytes;
    opts.mode = cli.mode;
    opts.similarity_mode = cli.similarity_mode;
    opts.weight_token = cli.weight_token;
    opts.weight_ast = cli.weight_ast;
    opts.normalization.collapse_redundant_parens = !cli.no_normalize;
    opts.normalization.normalize_identifiers = !cli.no_normalize;
    opts.normalization.normalize_literals = !cli.no_normalize;
    opts.normalization.normalize_types = !cli.no_normalize;
    opts.detection.force_language = cli.force_language;
    opts.detection.header_default = cli.header_default;
    opts.baseline_path = cli.baseline;
    return opts;
}

void write_or_print(const std::string& output_path, const std::string& content)
{
    if (output_path.empty())
    {
        std::cout << content;
    }
    else
    {
        io::write_file_atomic(output_path, content);
    }
}

ParsedSource read_and_parse_bounded(const std::string& path,
                                    const std::string& disp,
                                    const analysis::AnalysisOptions& opts,
                                    const ParseOptions& po)
{
    const Language lang = detect_language(disp, opts.detection);
    try
    {
        if (opts.max_file_bytes > 0)
        {
            std::error_code ec;
            const auto fsz = stdfs::file_size(stdfs::path(path), ec);
            if (!ec && fsz > opts.max_file_bytes)
            {
                ParsedSource skipped;
                skipped.path = text::normalize_slashes(disp);
                skipped.size_bytes = static_cast<std::size_t>(fsz);
                skipped.language = lang;
                skipped.parse_status = ParseStatus::Empty;
                skipped.evidence_status = EvidenceStatus::InsufficientEvidence;
                skipped.warnings.push_back(
                    "skipped oversized file '" + skipped.path + "' (" +
                    std::to_string(fsz) + " bytes exceeds limit " +
                    std::to_string(opts.max_file_bytes) + ")");
                return skipped;
            }
        }
        return parse_source(io::read_file(path), lang, disp, po);
    }
    catch (const std::exception& ex)
    {
        ParsedSource failed;
        failed.path = text::normalize_slashes(disp);
        failed.language = lang;
        failed.parse_status = ParseStatus::Empty;
        failed.evidence_status = EvidenceStatus::InsufficientEvidence;
        failed.warnings.push_back("failed reading '" + failed.path + "': " + ex.what());
        return failed;
    }
}

int run_self_test(const Cli& cli)
{
    const auto opts = build_analysis_options(cli);
    ParseOptions po;
    po.k = opts.k;
    po.window = opts.window;
    po.ast_k = opts.ast_k;
    po.ast_window = opts.ast_window;
    po.normalization = opts.normalization;

    auto check_pair = [&](const char* label, const char* a_src, const char* b_src, Language lang, double min_expected, double max_expected)
    {
        std::vector<ParsedSource> srcs;
        srcs.push_back(parse_source(a_src, lang, "left.cpp", po));
        srcs.push_back(parse_source(b_src, lang, "right.cpp", po));
        analysis::AnalysisOptions ao = opts;
        ao.mode = analysis::ComparisonMode::Exhaustive;
        ao.threshold = 0.0;
        auto res = analysis::analyze(std::move(srcs), ao);
        const double score = res.matches.empty() ? 0.0 : res.matches[0].similarity;
        std::cout << std::left << std::setw(22) << label << " similarity: "
                  << std::fixed << std::setprecision(2) << std::setw(6) << score << "%\n";
        return score >= min_expected && score <= max_expected;
    };

    std::cout << "EchoTrace Engine Self-Test (v" << kVersion << ", " << kAlgorithmVersion << ")\n";
    std::cout << "-------------------------------------------------------------------\n";
    const bool ok1 = check_pair("Exact clone",
        "int add(int a, int b) { int t = a + b; return t; }",
        "int add(int a, int b) { int t = a + b; return t; }",
        Language::Cpp, 99.0, 100.0);
    const bool ok2 = check_pair("Renamed variables",
        "int sum_up(int n) { int s = 0; for (int i = 0; i < n; ++i) s += i; return s; }",
        "int total(int limit) { int acc = 0; for (int idx = 0; idx < limit; ++idx) acc += idx; return acc; }",
        Language::Cpp, 80.0, 100.0);
    const bool ok3 = check_pair("Unrelated code",
        "#include <iostream>\nint main() { std::cout << \"hi\"; return 0; }",
        "void sort(int* a, int n) { for (int i=1;i<n;++i) { int k=a[i]; int j=i-1; while(j>=0&&a[j]>k){a[j+1]=a[j];--j;} a[j+1]=k; } }",
        Language::Cpp, 0.0, 30.0);

    if (ok1 && ok2 && ok3)
    {
        std::cout << "Self-test PASSED.\n";
        return 0;
    }
    std::cerr << "Self-test FAILED expectations.\n";
    return 1;
}

analysis::AnalysisResult run_from_manifest(const Cli& cli, const analysis::AnalysisOptions& opts)
{
    const std::string raw = io::read_file(cli.manifest);
    nlohmann::json j;
    try
    {
        j = nlohmann::json::parse(raw);
    }
    catch (const nlohmann::json::parse_error& ex)
    {
        throw std::invalid_argument("invalid manifest JSON: " + std::string(ex.what()));
    }
    if (!j.is_object() || !j.contains("files") || !j["files"].is_array())
    {
        throw std::invalid_argument("manifest JSON must contain a 'files' array");
    }

    ParseOptions po;
    po.k = opts.k;
    po.window = opts.window;
    po.ast_k = opts.ast_k;
    po.ast_window = opts.ast_window;
    po.normalization = opts.normalization;
    po.detection = opts.detection;

    const std::size_t workers = resolve_worker_count(opts.threads);

    std::vector<std::pair<std::string, std::string>> base_specs;
    if (j.contains("baseline") && j["baseline"].is_array())
    {
        base_specs.reserve(j["baseline"].size());
        for (const auto& item : j["baseline"])
        {
            if (!item.is_object() || !item.contains("path") || !item["path"].is_string())
            {
                throw std::invalid_argument("manifest baseline entries must contain a string 'path'");
            }
            const std::string path = item["path"].get<std::string>();
            const std::string disp = item.value("display", stdfs::path(path).filename().string());
            base_specs.emplace_back(path, disp);
        }
    }

    std::vector<ParsedSource> baseline_docs(base_specs.size());
    parallel_for_indices(base_specs.size(), workers, [&](std::size_t i)
    {
        baseline_docs[i] = read_and_parse_bounded(base_specs[i].first, base_specs[i].second, opts, po);
    });

    analysis::BaselineCorpus base_corpus;
    if (!baseline_docs.empty())
    {
        base_corpus = analysis::build_baseline_from_sources(baseline_docs);
        for (const auto& bd : baseline_docs)
        {
            base_corpus.warnings.insert(base_corpus.warnings.end(), bd.warnings.begin(), bd.warnings.end());
        }
    }
    else if (!opts.baseline_path.empty())
    {
        base_corpus = analysis::load_baseline(opts.baseline_path, po, opts.max_file_bytes);
    }

    std::vector<std::pair<std::string, std::string>> file_specs;
    file_specs.reserve(j["files"].size());
    for (const auto& item : j["files"])
    {
        if (!item.is_object() || !item.contains("path") || !item["path"].is_string())
        {
            throw std::invalid_argument("manifest file entries must contain a string 'path'");
        }
        const std::string path = item["path"].get<std::string>();
        const std::string disp = item.value("display", stdfs::path(path).filename().string());
        file_specs.emplace_back(path, disp);
    }

    if (file_specs.empty())
    {
        throw std::invalid_argument("manifest contains no submission files");
    }

    std::vector<ParsedSource> srcs(file_specs.size());
    parallel_for_indices(file_specs.size(), workers, [&](std::size_t i)
    {
        srcs[i] = read_and_parse_bounded(file_specs[i].first, file_specs[i].second, opts, po);
    });

    return analysis::analyze(std::move(srcs), opts, base_corpus.empty() ? nullptr : &base_corpus);
}

int run_analyze_or_compare(const Cli& cli, bool compare_two)
{
    // Validate output format upfront before doing heavy parsing/analysis work.
    const std::string fmt_str = cli.format.empty() ? "text" : cli.format;
    const auto format = reporting::parse_format(fmt_str);

    const auto start = std::chrono::steady_clock::now();
    auto opts = build_analysis_options(cli);
    if (compare_two)
    {
        opts.mode = analysis::ComparisonMode::Exhaustive;
        opts.include_zero_overlap_in_indexed = true;
    }

    analysis::AnalysisResult result;
    std::string root_label;

    if (!cli.manifest.empty())
    {
        root_label = "manifest";
        result = run_from_manifest(cli, opts);
    }
    else if (cli.paths.size() == 1 && stdfs::is_directory(cli.paths[0]))
    {
        if (compare_two)
        {
            throw std::invalid_argument("compare requires two files, not a directory");
        }
        root_label = cli.paths[0];
        result = analysis::analyze_directory(cli.paths[0], opts);
    }
    else
    {
        if (compare_two && cli.paths.size() != 2)
        {
            throw std::invalid_argument("compare requires exactly two files");
        }
        if (cli.paths.empty())
        {
            throw std::invalid_argument("expected input directory, files, or --manifest");
        }

        ParseOptions po;
        po.k = opts.k;
        po.window = opts.window;
        po.ast_k = opts.ast_k;
        po.ast_window = opts.ast_window;
        po.normalization = opts.normalization;
        po.detection = opts.detection;

        analysis::BaselineCorpus base_corpus;
        if (!opts.baseline_path.empty())
        {
            base_corpus = analysis::load_baseline(opts.baseline_path, po, opts.max_file_bytes);
        }

        std::vector<ParsedSource> srcs;
        srcs.reserve(cli.paths.size());
        for (const auto& p : cli.paths)
        {
            if (stdfs::is_directory(p))
            {
                throw std::invalid_argument("cannot mix directories and multiple file arguments ('" + p + "')");
            }
            srcs.push_back(read_and_parse_bounded(p, text::normalize_slashes(p), opts, po));
        }

        root_label = compare_two ? (cli.paths[0] + " vs " + cli.paths[1]) : "files";
        result = analysis::analyze(std::move(srcs), opts, base_corpus.empty() ? nullptr : &base_corpus);
    }

    const auto end = std::chrono::steady_clock::now();
    const double wall_ms = std::chrono::duration<double, std::milli>(end - start).count();

    reporting::ReportMeta meta;
    meta.root = root_label;
    meta.timestamp = now_iso();
    meta.duration_ms = wall_ms;
    meta.k = opts.k;
    meta.window = opts.window;
    meta.ast_k = opts.ast_k;
    meta.ast_window = opts.ast_window;
    meta.threads = opts.threads;
    meta.threshold = opts.threshold;
    meta.top_n = opts.top_n;
    meta.mode = opts.mode;
    meta.similarity_mode = opts.similarity_mode;
    meta.weight_token = opts.weight_token;
    meta.weight_ast = opts.weight_ast;
    meta.header_default = opts.detection.header_default;
    meta.baseline_path = opts.baseline_path;

    const std::string rendered = reporting::render(result, meta, format);
    write_or_print(cli.output, rendered);

    if (!cli.output.empty())
    {
        std::cerr << "Wrote " << result.matches.size() << " matches to " << cli.output
                  << " (" << std::fixed << std::setprecision(1) << wall_ms << " ms, "
                  << fmt_str << ").\n";
    }
    return 0;
}

int run_benchmark_cmd(const Cli& cli)
{
    const std::string fmt = text::to_lower(cli.format.empty() ? "text" : cli.format);
    if (fmt != "json" && fmt != "text" && fmt != "txt")
    {
        throw std::invalid_argument("benchmark supports --format text or json");
    }

    analysis::BenchmarkConfig cfg;
    cfg.files = cli.bench_files;
    cfg.lines_per_file = cli.bench_lines;
    cfg.k = cli.k;
    cfg.window = cli.window;
    cfg.seed = cli.bench_seed;
    cfg.threads = cli.threads;
    cfg.detection_threshold = cli.has_threshold ? cli.threshold : 35.0;
    cfg.similarity_mode = cli.similarity_mode;

    const auto report = analysis::run_benchmark_suite(cfg);
    if (fmt == "json")
    {
        write_or_print(cli.output, analysis::render_benchmark_json(report));
    }
    else
    {
        write_or_print(cli.output, analysis::render_benchmark_text(report));
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    try
    {
        const auto cli = parse_args(argc, argv);

        if (cli.help)
        {
            print_usage(std::cout, argc > 0 ? argv[0] : "echotrace");
            return 0;
        }
        if (cli.version)
        {
            print_version(std::cout);
            return 0;
        }
        if (cli.self_test)
        {
            return run_self_test(cli);
        }
        if (cli.command == CommandKind::Benchmark)
        {
            return run_benchmark_cmd(cli);
        }
        if (cli.command == CommandKind::Compare)
        {
            return run_analyze_or_compare(cli, true);
        }
        if (cli.command == CommandKind::Analyze)
        {
            return run_analyze_or_compare(cli, false);
        }

        // Positional Auto mode: <dir>, <left> <right>, or --manifest
        if (!cli.manifest.empty())
        {
            return run_analyze_or_compare(cli, false);
        }
        if (cli.paths.empty())
        {
            throw std::invalid_argument("no command or input path given");
        }
        if (cli.paths.size() == 2 &&
            !stdfs::is_directory(cli.paths[0]) &&
            !stdfs::is_directory(cli.paths[1]))
        {
            return run_analyze_or_compare(cli, true);
        }
        return run_analyze_or_compare(cli, false);
    }
    catch (const std::invalid_argument& ex)
    {
        std::cerr << "argument error: " << ex.what() << "\nTry '--help' for usage.\n";
        return 2;
    }
    catch (const std::exception& ex)
    {
        std::cerr << "error: " << ex.what() << "\n";
        return 1;
    }
}
