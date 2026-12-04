#include "echotrace/analysis/analysis.hpp"
#include "echotrace/similarity/indexing.hpp"
#include "echotrace/similarity/similarity.hpp"
#include "echotrace/utilities/fs_traversal.hpp"
#include "echotrace/utilities/io.hpp"
#include "echotrace/utilities/thread_pool.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace echotrace::analysis
{

namespace
{

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start, Clock::time_point end)
{
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// Overflow-safe n*(n-1)/2 computation.
std::size_t choose2_checked(std::size_t n)
{
    if (n < 2) return 0;
    const std::size_t a = (n % 2 == 0) ? (n / 2) : n;
    const std::size_t b = (n % 2 == 0) ? (n - 1) : ((n - 1) / 2);
    if (a > std::numeric_limits<std::size_t>::max() / b)
    {
        throw std::overflow_error("file count exceeds pair count integer capacity");
    }
    return a * b;
}

// Build O(N) row prefix table for O(log N) unranking of exhaustive pairs (i < j).
std::vector<std::size_t> build_row_starts(std::size_t n)
{
    std::vector<std::size_t> row_starts(n, 0);
    for (std::size_t i = 0; i + 1 < n; ++i)
    {
        row_starts[i + 1] = row_starts[i] + (n - 1 - i);
    }
    return row_starts;
}

std::pair<std::size_t, std::size_t> unrank_pair(const std::vector<std::size_t>& row_starts,
                                                std::size_t idx) noexcept
{
    auto it = std::upper_bound(row_starts.begin(), row_starts.end(), idx);
    const std::size_t i = static_cast<std::size_t>((it - row_starts.begin()) - 1);
    const std::size_t j = i + 1 + (idx - row_starts[i]);
    return {i, j};
}

Match evaluate_pair_scores(std::size_t lhs,
                           std::size_t rhs,
                           const ParsedSource& a,
                           const ParsedSource& b,
                           const std::unordered_map<int, std::unordered_map<std::uint64_t, double>>& idf_by_lang,
                           const AnalysisOptions& options)
{
    Match m;
    m.lhs = lhs;
    m.rhs = rhs;

    if (!languages_compatible(a.language, b.language))
    {
        m.evidence_status = EvidenceStatus::IncompatibleLanguages;
        return m;
    }

    if (a.evidence_status != EvidenceStatus::Sufficient ||
        b.evidence_status != EvidenceStatus::Sufficient)
    {
        m.evidence_status = (a.evidence_status == EvidenceStatus::BaselineOnly ||
                             b.evidence_status == EvidenceStatus::BaselineOnly)
            ? EvidenceStatus::BaselineOnly
            : EvidenceStatus::InsufficientEvidence;
        return m;
    }

    const auto tok = sim::jaccard_detail(a.effective_token_fp.set, b.effective_token_fp.set);
    const auto ast = sim::jaccard_detail(a.effective_ast_fp.set, b.effective_ast_fp.set);

    const auto idf_it = idf_by_lang.find(static_cast<int>(a.language));
    const double weighted = (idf_it != idf_by_lang.end())
        ? sim::weighted_jaccard_detail(a.effective_token_fp.set, b.effective_token_fp.set, idf_it->second).percent
        : tok.percent;

    const bool tok_ok = (tok.status == EvidenceStatus::Sufficient);
    const bool ast_ok = (ast.status == EvidenceStatus::Sufficient);
    const double hybrid = sim::compute_hybrid_score(
        tok.percent, ast.percent, options.weight_token, options.weight_ast, tok_ok, ast_ok);

    double primary = 0.0;
    switch (options.similarity_mode)
    {
    case SimilarityMode::Token:  primary = tok.percent; break;
    case SimilarityMode::Ast:    primary = ast.percent; break;
    case SimilarityMode::Hybrid: primary = hybrid; break;
    }

    m.similarity = primary;
    m.token_similarity = tok.percent;
    m.ast_similarity = ast.percent;
    m.hybrid_similarity = hybrid;
    m.weighted_similarity = weighted;
    m.shared_token_fingerprints = tok.intersection;
    m.shared_ast_fingerprints = ast.intersection;
    m.evidence_status = (tok_ok || ast_ok) ? EvidenceStatus::Sufficient : EvidenceStatus::InsufficientEvidence;
    return m;
}

} // namespace

AnalysisResult analyze(std::vector<ParsedSource> sources,
                       const AnalysisOptions& options)
{
    return analyze(std::move(sources), options, nullptr);
}

AnalysisResult analyze(std::vector<ParsedSource> sources,
                       const AnalysisOptions& options,
                       const BaselineCorpus* preloaded_baseline)
{
    const auto t_start = Clock::now();

    AnalysisResult result;
    result.sources = std::move(sources);
    auto& srcs = result.sources;

    for (std::size_t i = 0; i < srcs.size(); ++i)
    {
        srcs[i].file_id = i;
    }

    // Apply baseline suppression if provided.
    const auto t_base0 = Clock::now();
    if (preloaded_baseline && !preloaded_baseline->empty())
    {
        result.baseline = *preloaded_baseline;
        std::unordered_set<int> warned_langs;
        for (auto& s : srcs)
        {
            if (s.language != Language::Unknown &&
                !result.baseline.has_language(s.language) &&
                warned_langs.insert(static_cast<int>(s.language)).second)
            {
                result.warnings.push_back(
                    std::string("no baseline starter files provided for language: ") +
                    language_name(s.language));
            }
            apply_baseline(s, result.baseline);
        }
    }
    const auto t_base1 = Clock::now();
    result.summary.timings.baseline_ms = 0.0;

    // Aggregate per-document stats and group documents by language for IDF calculation.
    std::unordered_map<int, std::vector<const std::unordered_set<std::uint64_t>*>> fp_by_lang;
    std::unordered_map<int, std::size_t> count_by_lang;

    for (const auto& s : srcs)
    {
        result.summary.normalization.parens_collapsed += s.norm_stats.parens_collapsed;
        result.summary.total_token_fingerprints += s.effective_token_fp.set.size();
        result.summary.total_ast_fingerprints += s.effective_ast_fp.set.size();
        result.summary.baseline_suppressed_token += s.baseline_suppressed_token;
        result.summary.baseline_suppressed_ast += s.baseline_suppressed_ast;

        if (s.evidence_status != EvidenceStatus::Sufficient)
        {
            ++result.summary.insufficient_evidence_files;
        }
        if (s.has_syntax_errors())
        {
            ++result.summary.incomplete_parse_files;
        }
        if (s.language != Language::Unknown)
        {
            ++count_by_lang[static_cast<int>(s.language)];
            if (s.evidence_status == EvidenceStatus::Sufficient)
            {
                fp_by_lang[static_cast<int>(s.language)].push_back(&s.effective_token_fp.set);
            }
        }
        for (const auto& w : s.warnings)
        {
            result.warnings.push_back(w);
        }
    }
    for (const auto& w : result.baseline.warnings)
    {
        result.warnings.push_back(w);
    }

    std::unordered_map<int, std::unordered_map<std::uint64_t, double>> idf_by_lang;
    for (const auto& [lk, doc_ptrs] : fp_by_lang)
    {
        idf_by_lang[lk] = sim::compute_idf_weights(doc_ptrs);
    }

    const std::size_t n = srcs.size();
    result.summary.files = n;
    result.summary.possible_pairs = choose2_checked(n);

    std::size_t same_lang_pairs = 0;
    for (const auto& [lk, cnt] : count_by_lang)
    {
        (void)lk;
        same_lang_pairs += choose2_checked(cnt);
    }
    result.summary.same_language_pairs = same_lang_pairs;

    // Candidate generation + comparison
    std::vector<Match> evaluated;
    const auto t_idx0 = Clock::now();

    const bool use_exhaustive =
        (options.mode == ComparisonMode::Exhaustive) ||
        (options.mode == ComparisonMode::Indexed &&
         options.threshold <= 0.0 &&
         options.include_zero_overlap_in_indexed);

    if (!use_exhaustive && n >= 2)
    {
        auto index = indexing::build_index(srcs, options.similarity_mode);
        auto pairs = indexing::candidate_pairs(
            index, options.min_shared_for_candidate, options.similarity_mode);
        const auto t_idx1 = Clock::now();
        result.summary.timings.indexing_ms = elapsed_ms(t_idx0, t_idx1);
        result.summary.candidate_pairs = pairs.size();
        result.summary.evaluated_pairs = pairs.size();
        result.summary.pruned_pairs = (same_lang_pairs >= pairs.size())
            ? (same_lang_pairs - pairs.size())
            : 0;

        evaluated.resize(pairs.size());
        const auto t_cmp0 = Clock::now();
        parallel_for_indices(pairs.size(), options.threads,
                             [&](std::size_t idx)
                             {
                                 const auto [i, j] = pairs[idx];
                                 evaluated[idx] = evaluate_pair_scores(
                                     i, j, srcs[i], srcs[j], idf_by_lang, options);
                             });
        result.summary.timings.comparison_ms = elapsed_ms(t_cmp0, Clock::now());
    }
    else if (n >= 2)
    {
        result.summary.timings.indexing_ms = 0.0;
        const auto row_starts = build_row_starts(n);
        const std::size_t total = result.summary.possible_pairs;

        // Collect only compatible same-language pairs via bounded parallel evaluation.
        std::vector<Match> raw_all(total);
        const auto t_cmp0 = Clock::now();
        parallel_for_indices(total, options.threads,
                             [&](std::size_t idx)
                             {
                                 const auto [i, j] = unrank_pair(row_starts, idx);
                                 raw_all[idx] = evaluate_pair_scores(
                                     i, j, srcs[i], srcs[j], idf_by_lang, options);
                             });
        result.summary.timings.comparison_ms = elapsed_ms(t_cmp0, Clock::now());

        evaluated.reserve(same_lang_pairs);
        for (auto& m : raw_all)
        {
            if (m.evidence_status != EvidenceStatus::IncompatibleLanguages)
            {
                evaluated.push_back(std::move(m));
            }
        }
        result.summary.candidate_pairs = same_lang_pairs;
        result.summary.evaluated_pairs = evaluated.size();
        result.summary.pruned_pairs = 0;
    }

    // Compute distribution summary over all same-language pairs (pruned pairs contribute 0.0).
    if (same_lang_pairs > 0)
    {
        double sum = 0.0;
        double highest = 0.0;
        for (const auto& m : evaluated)
        {
            sum += m.similarity;
            if (m.similarity > highest) highest = m.similarity;
        }
        result.summary.highest = highest;
        result.summary.average = sum / static_cast<double>(same_lang_pairs);
    }

    // Filter kept pairs according to threshold & evidence.
    std::vector<Match> kept;
    kept.reserve(evaluated.size());
    for (auto& m : evaluated)
    {
        const bool sufficient = (m.evidence_status == EvidenceStatus::Sufficient);
        const bool positive_or_allowed = (options.threshold > 0.0)
            ? (sufficient && m.similarity + 1e-9 >= options.threshold)
            : (sufficient ? (m.similarity + 1e-9 >= options.threshold) : (use_exhaustive && m.evidence_status != EvidenceStatus::IncompatibleLanguages));
        if (positive_or_allowed)
        {
            kept.push_back(std::move(m));
        }
    }

    std::stable_sort(kept.begin(), kept.end(),
                     [](const Match& a, const Match& b)
                     {
                         if (a.similarity != b.similarity) return a.similarity > b.similarity;
                         if (a.weighted_similarity != b.weighted_similarity)
                             return a.weighted_similarity > b.weighted_similarity;
                         if (a.lhs != b.lhs) return a.lhs < b.lhs;
                         return a.rhs < b.rhs;
                     });

    result.summary.matches_above_threshold = kept.size();

    if (options.top_n != 0 && kept.size() > options.top_n)
    {
        kept.resize(options.top_n);
    }

    // Reconstruct fragments, directional coverage, function-level matches, and clone types
    // for all kept pairs in bounded parallel workers.
    const auto t_frag0 = Clock::now();
    std::vector<std::vector<FunctionMatch>> per_pair_funcs(kept.size());
    FunctionMatchOptions fn_opts;
    fn_opts.weight_token = options.weight_token;
    fn_opts.weight_ast = options.weight_ast;
    fn_opts.similarity_mode = options.similarity_mode;
    fn_opts.min_similarity = std::max(options.threshold, 50.0);

    parallel_for_indices(kept.size(), options.threads,
                         [&](std::size_t idx)
                         {
                             auto& m = kept[idx];
                             if (m.evidence_status != EvidenceStatus::Sufficient)
                             {
                                 m.clone_type = CloneType::None;
                                 m.explanation = "Insufficient non-baseline fingerprint evidence.";
                                 return;
                             }
                             const auto& a = srcs[m.lhs];
                             const auto& b = srcs[m.rhs];
                             auto rec = fragments::reconstruct_matched_regions(a, b, options.fragment_options);
                             m.matched_tokens_a = rec.matched_tokens_a;
                             m.matched_tokens_b = rec.matched_tokens_b;
                             m.coverage_a = rec.coverage_a;
                             m.coverage_b = rec.coverage_b;
                             m.longest_region_tokens = rec.longest_region_tokens;
                             m.region_count = rec.regions.size();
                             m.regions = std::move(rec.regions);

                             auto fms = match_functions_pair(a, b, m.lhs, m.rhs, fn_opts);
                             m.matched_function_count = fms.size();
                             per_pair_funcs[idx] = std::move(fms);

                             CloneClassificationInput ci;
                             ci.evidence_status = m.evidence_status;
                             ci.token_similarity = m.token_similarity;
                             ci.ast_similarity = m.ast_similarity;
                             ci.hybrid_similarity = m.hybrid_similarity;
                             ci.weighted_similarity = m.weighted_similarity;
                             ci.coverage_a = m.coverage_a;
                             ci.coverage_b = m.coverage_b;
                             ci.raw_lexical_match_ratio = rec.raw_lexical_match_ratio;
                             ci.region_count = m.region_count;
                             ci.longest_region_tokens = m.longest_region_tokens;
                             ci.matched_function_count = m.matched_function_count;
                             ci.token_count_a = a.tokens.size();
                             ci.token_count_b = b.tokens.size();

                             auto classified = classify_clone(ci, options.similarity_mode);
                             m.clone_type = classified.type;
                             m.explanation = std::move(classified.explanation);
                         },
                         4);

    for (auto& vec : per_pair_funcs)
    {
        for (auto& fm : vec)
        {
            result.function_matches.push_back(std::move(fm));
        }
    }
    std::stable_sort(result.function_matches.begin(), result.function_matches.end(),
                     [](const FunctionMatch& x, const FunctionMatch& y)
                     {
                         if (x.hybrid_similarity != y.hybrid_similarity)
                             return x.hybrid_similarity > y.hybrid_similarity;
                         if (x.lhs_file != y.lhs_file) return x.lhs_file < y.lhs_file;
                         return x.rhs_file < y.rhs_file;
                     });

    result.summary.timings.fragments_ms = elapsed_ms(t_frag0, Clock::now());
    result.summary.timings.baseline_ms += elapsed_ms(t_base0, t_base1);
    result.matches = std::move(kept);

    const auto t_graph0 = Clock::now();
    std::vector<graph::EdgeInput> edge_inputs;
    edge_inputs.reserve(result.matches.size());
    for (const auto& m : result.matches)
    {
        graph::EdgeInput ei;
        ei.lhs = m.lhs;
        ei.rhs = m.rhs;
        ei.similarity = m.similarity;
        ei.token_similarity = m.token_similarity;
        ei.ast_similarity = m.ast_similarity;
        ei.weighted_similarity = m.weighted_similarity;
        ei.shared_fingerprints = m.shared_token_fingerprints + m.shared_ast_fingerprints;
        ei.region_count = m.region_count;
        ei.coverage_a = m.coverage_a;
        ei.coverage_b = m.coverage_b;
        ei.clone_type = m.clone_type;
        ei.evidence_status = m.evidence_status;
        edge_inputs.push_back(std::move(ei));
    }
    result.graph = graph::build_clone_graph(result.sources, edge_inputs);
    result.summary.timings.graph_ms = elapsed_ms(t_graph0, Clock::now());
    result.summary.timings.total_ms = elapsed_ms(t_start, Clock::now());
    return result;
}

AnalysisResult analyze_directory(const std::string& root,
                                 const AnalysisOptions& options)
{
    const auto t_all0 = Clock::now();
    std::vector<std::string> warnings;

    ParseOptions parse_opts;
    parse_opts.k = options.k;
    parse_opts.window = options.window;
    parse_opts.ast_k = options.ast_k;
    parse_opts.ast_window = options.ast_window;
    parse_opts.normalization = options.normalization;
    parse_opts.detection = options.detection;

    const auto t_base0 = Clock::now();
    BaselineCorpus baseline;
    std::unordered_set<std::string> baseline_canon_paths;
    if (!options.baseline_path.empty())
    {
        baseline = load_baseline(options.baseline_path, parse_opts);
        fs::DiscoveryOptions b_dopts;
        for (const auto& bf : fs::discover_sources(options.baseline_path, b_dopts))
        {
            std::error_code ec;
            auto canon = std::filesystem::canonical(bf.path, ec).string();
            baseline_canon_paths.insert(ec ? bf.path : canon);
        }
    }
    const double base_ms = elapsed_ms(t_base0, Clock::now());

    const auto t_disc0 = Clock::now();
    fs::DiscoveryOptions dopts;
    dopts.warnings = &warnings;
    const auto files = fs::discover_sources(root, dopts);
    const double disc_ms = elapsed_ms(t_disc0, Clock::now());

    const auto t_parse0 = Clock::now();
    std::vector<ParsedSource> sources;
    sources.reserve(files.size());
    for (const auto& f : files)
    {
        if (!baseline_canon_paths.empty())
        {
            std::error_code ec;
            auto canon = std::filesystem::canonical(f.path, ec).string();
            if (baseline_canon_paths.count(ec ? f.path : canon) > 0)
            {
                continue; // Exclude starter baseline directory if nested under submissions root.
            }
        }
        std::string content;
        try
        {
            content = io::read_file(f.path);
        }
        catch (const std::exception& ex)
        {
            warnings.push_back("skipped '" + f.display + "': " + ex.what());
            continue;
        }
        const Language lang = detect_language(f.path, options.detection);
        auto parsed = parse_source(content, lang, f.display, parse_opts);
        sources.push_back(std::move(parsed));
    }
    const double parse_ms = elapsed_ms(t_parse0, Clock::now());

    if (sources.empty())
    {
        throw std::runtime_error("no parsable source files found under '" + root + "'");
    }

    auto result = analyze(std::move(sources), options, baseline.empty() ? nullptr : &baseline);
    result.summary.timings.discovery_ms = disc_ms;
    result.summary.timings.baseline_ms += base_ms;
    result.summary.timings.parsing_ms = parse_ms;
    result.summary.timings.total_ms = elapsed_ms(t_all0, Clock::now());
    result.warnings.insert(result.warnings.begin(), warnings.begin(), warnings.end());
    return result;
}

} // namespace echotrace::analysis
