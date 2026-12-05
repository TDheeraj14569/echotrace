#include "echotrace/analysis/analysis.hpp"
#include "echotrace/similarity/indexing.hpp"
#include "echotrace/similarity/similarity.hpp"
#include "echotrace/utilities/fs_traversal.hpp"
#include "echotrace/utilities/io.hpp"
#include "echotrace/utilities/text.hpp"
#include "echotrace/utilities/thread_pool.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <unordered_map>

namespace echotrace::analysis
{

namespace
{

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point a, Clock::time_point b) noexcept
{
    return std::chrono::duration<double, std::milli>(b - a).count();
}

struct PairWorkItem
{
    std::size_t lhs = 0;
    std::size_t rhs = 0;
};

using IdfMapByLang = std::unordered_map<int, std::unordered_map<std::uint64_t, double>>;

Match evaluate_pair_scores(std::size_t lhs,
                           std::size_t rhs,
                           const std::vector<ParsedSource>& sources,
                           const AnalysisOptions& options,
                           const IdfMapByLang& tok_idf_by_lang,
                           const IdfMapByLang& ast_idf_by_lang)
{
    Match m;
    m.lhs = lhs;
    m.rhs = rhs;

    const auto& a = sources[lhs];
    const auto& b = sources[rhs];

    if (!languages_compatible(a.language, b.language))
    {
        m.evidence_status = EvidenceStatus::IncompatibleLanguages;
        m.explanation = "Incompatible source languages compared separately.";
        return m;
    }

    if (a.evidence_status != EvidenceStatus::Sufficient ||
        b.evidence_status != EvidenceStatus::Sufficient)
    {
        m.evidence_status = (a.evidence_status == EvidenceStatus::BaselineOnly ||
                             b.evidence_status == EvidenceStatus::BaselineOnly)
            ? EvidenceStatus::BaselineOnly
            : EvidenceStatus::InsufficientEvidence;
        m.explanation = (m.evidence_status == EvidenceStatus::BaselineOnly)
            ? "Submission matches baseline starter code only; no unique non-baseline fingerprints remain."
            : "Insufficient non-comment fingerprint evidence in one or both files.";
        return m;
    }

    const auto tok = sim::jaccard_detail(a.effective_token_fp().set, b.effective_token_fp().set);
    const auto ast = sim::jaccard_detail(a.effective_ast_fp().set, b.effective_ast_fp().set);

    const bool tok_ok = (tok.status == EvidenceStatus::Sufficient);
    const bool ast_ok = (ast.status == EvidenceStatus::Sufficient);

    const int lang_key = static_cast<int>(a.language);
    double w_tok = tok.percent;
    if (tok_ok)
    {
        if (const auto idf_it = tok_idf_by_lang.find(lang_key); idf_it != tok_idf_by_lang.end())
        {
            w_tok = sim::weighted_jaccard_detail(
                a.effective_token_fp().set, b.effective_token_fp().set, idf_it->second).percent;
        }
    }
    double w_ast = ast.percent;
    if (ast_ok)
    {
        if (const auto idf_it = ast_idf_by_lang.find(lang_key); idf_it != ast_idf_by_lang.end())
        {
            w_ast = sim::weighted_jaccard_detail(
                a.effective_ast_fp().set, b.effective_ast_fp().set, idf_it->second).percent;
        }
    }

    m.token_similarity = tok.percent;
    m.ast_similarity = ast.percent;
    m.shared_token_fingerprints = tok.intersection;
    m.shared_ast_fingerprints = ast.intersection;
    m.hybrid_similarity = sim::compute_hybrid_score(
        tok.percent, ast.percent, options.weight_token, options.weight_ast, tok_ok, ast_ok);

    if (options.similarity_mode == SimilarityMode::Token)
    {
        m.weighted_similarity = tok_ok ? w_tok : 0.0;
        m.similarity = tok_ok ? m.token_similarity : 0.0;
        m.evidence_status = tok_ok ? EvidenceStatus::Sufficient : EvidenceStatus::InsufficientEvidence;
    }
    else if (options.similarity_mode == SimilarityMode::Ast)
    {
        m.weighted_similarity = ast_ok ? w_ast : 0.0;
        m.similarity = ast_ok ? m.ast_similarity : 0.0;
        m.evidence_status = ast_ok ? EvidenceStatus::Sufficient : EvidenceStatus::InsufficientEvidence;
    }
    else
    {
        m.weighted_similarity = sim::compute_hybrid_score(
            w_tok, w_ast, options.weight_token, options.weight_ast, tok_ok, ast_ok);
        m.similarity = m.hybrid_similarity;
        m.evidence_status = (tok_ok || ast_ok) ? EvidenceStatus::Sufficient : EvidenceStatus::InsufficientEvidence;
    }

    // Compute containment ratios (helpful for partial copy inside large files).
    if (options.similarity_mode == SimilarityMode::Ast || (!tok_ok && ast_ok))
    {
        const std::size_t na = a.effective_ast_fp().set.size();
        const std::size_t nb = b.effective_ast_fp().set.size();
        m.containment_a = (na > 0) ? (100.0 * static_cast<double>(ast.intersection) / static_cast<double>(na)) : 0.0;
        m.containment_b = (nb > 0) ? (100.0 * static_cast<double>(ast.intersection) / static_cast<double>(nb)) : 0.0;
    }
    else
    {
        const std::size_t na = a.effective_token_fp().set.size();
        const std::size_t nb = b.effective_token_fp().set.size();
        m.containment_a = (na > 0) ? (100.0 * static_cast<double>(tok.intersection) / static_cast<double>(na)) : 0.0;
        m.containment_b = (nb > 0) ? (100.0 * static_cast<double>(tok.intersection) / static_cast<double>(nb)) : 0.0;
    }
    m.max_containment = std::max(m.containment_a, m.containment_b);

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

    const std::size_t n = result.sources.size();
    result.summary.files = n;
    result.summary.possible_pairs = (n >= 2) ? (n * (n - 1) / 2) : 0;

    // Step 1: Load and apply baseline starter code suppression.
    const auto t_base0 = Clock::now();
    if (preloaded_baseline != nullptr)
    {
        result.baseline = *preloaded_baseline;
    }
    else if (!options.baseline_path.empty())
    {
        ParseOptions base_po;
        base_po.k = options.k;
        base_po.window = options.window;
        base_po.ast_k = options.ast_k;
        base_po.ast_window = options.ast_window;
        base_po.normalization = options.normalization;
        base_po.detection = options.detection;
        result.baseline = load_baseline(options.baseline_path, base_po);
    }

    if (!result.baseline.empty())
    {
        for (auto& src : result.sources)
        {
            apply_baseline(src, result.baseline);
        }
    }
    const auto t_base1 = Clock::now();
    result.summary.timings.baseline_ms = elapsed_ms(t_base0, t_base1);

    // Accumulate corpus counts & warnings deterministically.
    std::unordered_map<int, std::vector<std::size_t>> docs_by_lang;
    std::unordered_map<int, std::vector<const fingerprint::SortedHashSet*>> tok_fp_by_lang;
    std::unordered_map<int, std::vector<const fingerprint::SortedHashSet*>> ast_fp_by_lang;

    for (std::size_t i = 0; i < n; ++i)
    {
        result.sources[i].file_id = i;
        const auto& s = result.sources[i];
        result.summary.total_token_fingerprints += s.effective_token_fp().set.size();
        result.summary.total_ast_fingerprints += s.effective_ast_fp().set.size();
        result.summary.baseline_suppressed_token += s.baseline_suppressed_token;
        result.summary.baseline_suppressed_ast += s.baseline_suppressed_ast;
        result.summary.normalization.parens_collapsed += s.norm_stats.parens_collapsed;

        if (s.evidence_status != EvidenceStatus::Sufficient)
        {
            ++result.summary.insufficient_evidence_files;
        }
        if (s.has_syntax_errors())
        {
            ++result.summary.incomplete_parse_files;
        }
        for (const auto& w : s.warnings)
        {
            result.warnings.push_back(w);
        }

        if (s.language != Language::Unknown)
        {
            const int lkey = static_cast<int>(s.language);
            docs_by_lang[lkey].push_back(i);
            tok_fp_by_lang[lkey].push_back(&s.effective_token_fp().set);
            ast_fp_by_lang[lkey].push_back(&s.effective_ast_fp().set);
        }
    }

    std::size_t same_lang_pairs = 0;
    for (const auto& [lk, idxs] : docs_by_lang)
    {
        (void)lk;
        const std::size_t k = idxs.size();
        if (k >= 2)
        {
            same_lang_pairs += k * (k - 1) / 2;
        }
    }
    result.summary.same_language_pairs = same_lang_pairs;

    IdfMapByLang tok_idf_by_lang;
    for (const auto& [lk, vec] : tok_fp_by_lang)
    {
        tok_idf_by_lang[lk] = sim::compute_idf_weights(vec);
    }
    IdfMapByLang ast_idf_by_lang;
    for (const auto& [lk, vec] : ast_fp_by_lang)
    {
        ast_idf_by_lang[lk] = sim::compute_idf_weights(vec);
    }

    // Step 2: Candidate pair selection (Indexed vs Exhaustive same-language pairs).
    const auto t_idx0 = Clock::now();
    std::vector<PairWorkItem> pairs;

    const bool use_exhaustive =
        (options.mode == ComparisonMode::Exhaustive) ||
        (options.threshold <= 0.0 && options.include_zero_overlap_in_indexed);

    if (use_exhaustive)
    {
        pairs.reserve(same_lang_pairs);
        for (const auto& [lk, idxs] : docs_by_lang)
        {
            (void)lk;
            for (std::size_t a = 0; a < idxs.size(); ++a)
            {
                for (std::size_t b = a + 1; b < idxs.size(); ++b)
                {
                    pairs.push_back({idxs[a], idxs[b]});
                }
            }
        }
        std::sort(pairs.begin(), pairs.end(),
                  [](const PairWorkItem& x, const PairWorkItem& y)
                  {
                      if (x.lhs != y.lhs) return x.lhs < y.lhs;
                      return x.rhs < y.rhs;
                  });
        result.summary.candidate_pairs = same_lang_pairs;
    }
    else
    {
        const auto inv = indexing::build_index(result.sources, options.similarity_mode);
        const auto cand = indexing::candidate_pairs(
            inv, options.min_shared_for_candidate, options.similarity_mode, {}, &result.warnings);
        pairs.reserve(cand.size());
        for (const auto& [i, j] : cand)
        {
            pairs.push_back({i, j});
        }
        result.summary.candidate_pairs = pairs.size();
    }

    const auto t_idx1 = Clock::now();
    result.summary.timings.indexing_ms = elapsed_ms(t_idx0, t_idx1);

    // Step 3: Lock-free parallel comparison without O(N^2) empty-match allocation.
    const auto t_cmp0 = Clock::now();
    const std::size_t workers = resolve_worker_count(options.threads);
    const std::size_t total_work = pairs.size();
    result.summary.evaluated_pairs = total_work;
    result.summary.pruned_pairs = (same_lang_pairs >= total_work)
        ? (same_lang_pairs - total_work)
        : 0;

    if (!use_exhaustive && options.threshold <= 0.0 && result.summary.pruned_pairs > 0)
    {
        result.warnings.push_back(
            "Indexed mode skipped " + std::to_string(result.summary.pruned_pairs) +
            " zero-overlap pair(s) at --threshold 0; pass --mode exhaustive to inspect zero-overlap pairs.");
    }

    std::vector<Match> kept;
    double highest_sim = 0.0;
    double sum_qualifying_sim = 0.0;
    std::size_t sufficient_evaluated = 0;
    double sum_sufficient_sim = 0.0;

    if (total_work > 0)
    {
        const std::size_t num_buckets = std::min(workers, std::max<std::size_t>(1, total_work));
        std::vector<std::vector<Match>> buckets(num_buckets);
        std::vector<double> bucket_max(num_buckets, 0.0);
        std::vector<double> bucket_sum(num_buckets, 0.0);
        std::vector<std::size_t> bucket_suff(num_buckets, 0);

        const std::size_t chunk_size = (total_work + num_buckets - 1) / num_buckets;
        parallel_for_indices(num_buckets, workers, [&](std::size_t b)
        {
            const std::size_t begin = b * chunk_size;
            const std::size_t end = std::min(total_work, begin + chunk_size);
            auto& out_vec = buckets[b];
            double local_max = 0.0;
            double local_sum = 0.0;
            std::size_t local_suff = 0;

            for (std::size_t idx = begin; idx < end; ++idx)
            {
                auto m = evaluate_pair_scores(
                    pairs[idx].lhs, pairs[idx].rhs, result.sources, options,
                    tok_idf_by_lang, ast_idf_by_lang);

                if (m.evidence_status == EvidenceStatus::Sufficient)
                {
                    if (m.similarity > local_max) local_max = m.similarity;
                    local_sum += m.similarity;
                    ++local_suff;
                }

                const bool keep_pair = (options.threshold <= 0.0)
                    ? (m.evidence_status == EvidenceStatus::Sufficient || use_exhaustive)
                    : (m.evidence_status == EvidenceStatus::Sufficient &&
                       m.similarity + 1e-9 >= options.threshold);

                if (keep_pair)
                {
                    out_vec.push_back(std::move(m));
                }
            }

            bucket_max[b] = local_max;
            bucket_sum[b] = local_sum;
            bucket_suff[b] = local_suff;
        });

        std::size_t total_kept = 0;
        for (std::size_t b = 0; b < num_buckets; ++b)
        {
            total_kept += buckets[b].size();
            highest_sim = std::max(highest_sim, bucket_max[b]);
            sum_sufficient_sim += bucket_sum[b];
            sufficient_evaluated += bucket_suff[b];
        }
        kept.reserve(total_kept);
        for (auto& vec : buckets)
        {
            for (auto& m : vec)
            {
                kept.push_back(std::move(m));
            }
        }
    }

    // Free candidate pair list immediately before fragment reconstruction.
    {
        std::vector<PairWorkItem> empty_pairs;
        pairs.swap(empty_pairs);
    }

    std::sort(kept.begin(), kept.end(),
              [](const Match& x, const Match& y)
              {
                  if (x.similarity != y.similarity) return x.similarity > y.similarity;
                  if (x.lhs != y.lhs) return x.lhs < y.lhs;
                  return x.rhs < y.rhs;
              });

    std::size_t matches_above_thresh = 0;
    for (const auto& m : kept)
    {
        if (m.evidence_status == EvidenceStatus::Sufficient &&
            m.similarity + 1e-9 >= options.threshold)
        {
            ++matches_above_thresh;
            sum_qualifying_sim += m.similarity;
        }
    }

    result.summary.matches_above_threshold = matches_above_thresh;
    result.summary.highest = highest_sim;
    result.summary.average = (sufficient_evaluated > 0)
        ? (sum_sufficient_sim / static_cast<double>(sufficient_evaluated))
        : (matches_above_thresh > 0 ? sum_qualifying_sim / static_cast<double>(matches_above_thresh) : 0.0);

    const auto t_cmp1 = Clock::now();
    result.summary.timings.comparison_ms = elapsed_ms(t_cmp0, t_cmp1);

    // Step 4: Bounded parallel matched-region reconstruction & function matching on full kept set
    // (WITHOUT arbitrary 4-thread cap and BEFORE --top N truncation!).
    const auto t_frag0 = Clock::now();

    FunctionMatchOptions fn_opts;
    fn_opts.min_similarity = options.threshold;
    fn_opts.weight_token = options.weight_token;
    fn_opts.weight_ast = options.weight_ast;
    fn_opts.similarity_mode = options.similarity_mode;

    fragments::FragmentOptions frag_opts = options.fragment_options;
    frag_opts.similarity_mode = options.similarity_mode;

    std::vector<std::vector<FunctionMatch>> per_pair_funcs(kept.size());

    parallel_for_indices(kept.size(), workers, [&](std::size_t idx)
    {
        auto& m = kept[idx];
        const auto& a = result.sources[m.lhs];
        const auto& b = result.sources[m.rhs];

        if (m.evidence_status != EvidenceStatus::Sufficient)
        {
            return;
        }

        if (m.shared_token_fingerprints > 0 || m.shared_ast_fingerprints > 0)
        {
            auto rec = fragments::reconstruct_matched_regions(a, b, frag_opts);
            m.matched_tokens_a = rec.matched_tokens_a;
            m.matched_tokens_b = rec.matched_tokens_b;
            m.coverage_a = rec.coverage_a;
            m.coverage_b = rec.coverage_b;
            m.longest_region_tokens = rec.longest_region_tokens;
            m.region_count = rec.regions.size();
            m.regions = std::move(rec.regions);

            if (m.similarity > 0.0 || options.threshold <= 0.0)
            {
                per_pair_funcs[idx] = match_functions_pair(a, b, m.lhs, m.rhs, fn_opts);
                m.matched_function_count = per_pair_funcs[idx].size();
            }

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
            ci.shared_fingerprint_count = m.shared_token_fingerprints + m.shared_ast_fingerprints;
            ci.token_count_a = a.tokens.size();
            ci.token_count_b = b.tokens.size();

            auto cres = classify_clone(ci, options.similarity_mode);
            m.clone_type = cres.type;
            m.explanation = std::move(cres.explanation);
        }
        else
        {
            m.clone_type = CloneType::None;
            m.explanation = "Zero shared Winnowing fingerprints across compared files.";
        }
    });

    for (auto& vec : per_pair_funcs)
    {
        for (auto& fm : vec)
        {
            result.function_matches.push_back(std::move(fm));
        }
    }
    std::sort(result.function_matches.begin(), result.function_matches.end(),
              [](const FunctionMatch& x, const FunctionMatch& y)
              {
                  if (x.hybrid_similarity != y.hybrid_similarity)
                      return x.hybrid_similarity > y.hybrid_similarity;
                  if (x.lhs_file != y.lhs_file) return x.lhs_file < y.lhs_file;
                  if (x.rhs_file != y.rhs_file) return x.rhs_file < y.rhs_file;
                  return x.lhs_start_line < y.lhs_start_line;
              });

    const auto t_frag1 = Clock::now();
    result.summary.timings.fragments_ms = elapsed_ms(t_frag0, t_frag1);

    // Step 5: Build relationship graph over ALL qualifying matches BEFORE applying --top N!
    const auto t_graph0 = Clock::now();
    std::vector<graph::EdgeInput> edge_inputs;
    edge_inputs.reserve(kept.size());
    for (const auto& m : kept)
    {
        if (m.evidence_status != EvidenceStatus::Sufficient) continue;
        if (m.similarity <= 0.0 || m.similarity + 1e-9 < options.threshold) continue;
        edge_inputs.push_back(graph::EdgeInput{
            m.lhs,
            m.rhs,
            m.similarity,
            m.token_similarity,
            m.ast_similarity,
            m.weighted_similarity,
            m.shared_token_fingerprints + m.shared_ast_fingerprints,
            m.region_count,
            m.coverage_a,
            m.coverage_b,
            m.clone_type,
            m.evidence_status
        });
    }
    result.graph = graph::build_clone_graph(result.sources, edge_inputs);
    const auto t_graph1 = Clock::now();
    result.summary.timings.graph_ms = elapsed_ms(t_graph0, t_graph1);

    // Truncate returned matches list ONLY AFTER graph and summary reflect full qualifying corpus.
    if (options.top_n != 0 && kept.size() > options.top_n)
    {
        kept.resize(options.top_n);
    }

    result.matches = std::move(kept);
    result.summary.timings.total_ms = elapsed_ms(t_start, Clock::now());
    return result;
}

AnalysisResult analyze_directory(const std::string& root, const AnalysisOptions& options)
{
    const auto t0 = Clock::now();

    std::vector<std::string> disc_warnings;
    fs::DiscoveryOptions d_opts;
    d_opts.deduplicate = true;
    d_opts.warnings = &disc_warnings;

    const auto discovered = fs::discover_sources(root, d_opts);
    const auto t_disc = Clock::now();

    ParseOptions po;
    po.k = options.k;
    po.window = options.window;
    po.ast_k = options.ast_k;
    po.ast_window = options.ast_window;
    po.normalization = options.normalization;
    po.detection = options.detection;

    const std::size_t n = discovered.size();
    std::vector<ParsedSource> sources(n);
    const std::size_t workers = resolve_worker_count(options.threads);

    // Step 2: Parse all discovered files in parallel with explicit size-limit guard.
    parallel_for_indices(n, workers, [&](std::size_t i)
    {
        const auto& f = discovered[i];
        const Language lang = detect_language(f.display, options.detection);
        try
        {
            if (options.max_file_bytes > 0)
            {
                std::error_code sz_ec;
                const auto fsz = std::filesystem::file_size(std::filesystem::path(f.path), sz_ec);
                if (!sz_ec && fsz > options.max_file_bytes)
                {
                    ParsedSource skipped;
                    skipped.path = text::normalize_slashes(f.display);
                    skipped.size_bytes = static_cast<std::size_t>(fsz);
                    skipped.language = lang;
                    skipped.parse_status = ParseStatus::Empty;
                    skipped.evidence_status = EvidenceStatus::InsufficientEvidence;
                    skipped.warnings.push_back(
                        "skipped oversized file '" + skipped.path + "' (" +
                        std::to_string(fsz) + " bytes exceeds limit " +
                        std::to_string(options.max_file_bytes) + ")");
                    sources[i] = std::move(skipped);
                    return;
                }
            }

            const std::string content = io::read_file(f.path);
            sources[i] = parse_source(content, lang, f.display, po);
        }
        catch (const std::exception& ex)
        {
            ParsedSource failed;
            failed.path = text::normalize_slashes(f.display);
            failed.language = lang;
            failed.parse_status = ParseStatus::Empty;
            failed.evidence_status = EvidenceStatus::InsufficientEvidence;
            failed.warnings.push_back("failed reading '" + failed.path + "': " + ex.what());
            sources[i] = std::move(failed);
        }
    });

    const auto t_parse = Clock::now();

    auto res = analyze(std::move(sources), options);
    res.summary.timings.discovery_ms = elapsed_ms(t0, t_disc);
    res.summary.timings.parsing_ms = elapsed_ms(t_disc, t_parse);
    res.summary.timings.total_ms = elapsed_ms(t0, Clock::now());
    res.warnings.insert(res.warnings.begin(), disc_warnings.begin(), disc_warnings.end());
    return res;
}

} // namespace echotrace::analysis
