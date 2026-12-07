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
#include <unordered_set>

namespace echotrace::analysis
{

namespace
{

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point a, Clock::time_point b) noexcept
{
    return std::chrono::duration<double, std::milli>(b - a).count();
}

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
        result.baseline = load_baseline(options.baseline_path, base_po, options.max_file_bytes);
    }

    if (!result.baseline.warnings.empty())
    {
        result.warnings.insert(result.warnings.end(),
                               result.baseline.warnings.begin(),
                               result.baseline.warnings.end());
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
    std::vector<std::pair<std::size_t, std::size_t>> indexed_pairs;

    const bool use_exhaustive =
        (options.mode == ComparisonMode::Exhaustive) ||
        (options.threshold <= 0.0 && options.include_zero_overlap_in_indexed);

    struct ExhaustiveRow
    {
        const std::vector<std::size_t>* docs = nullptr;
        std::size_t row = 0;
    };
    std::vector<ExhaustiveRow> exhaustive_rows;

    if (use_exhaustive)
    {
        // Avoid allocating O(N^2) PairWorkItem vectors for multi-thousand-file exhaustive runs.
        std::vector<int> sorted_langs;
        sorted_langs.reserve(docs_by_lang.size());
        for (const auto& [lk, _] : docs_by_lang)
        {
            sorted_langs.push_back(lk);
        }
        std::sort(sorted_langs.begin(), sorted_langs.end());

        for (const int lk : sorted_langs)
        {
            const auto& idxs = docs_by_lang.at(lk);
            for (std::size_t a = 0; a + 1 < idxs.size(); ++a)
            {
                exhaustive_rows.push_back(ExhaustiveRow{&idxs, a});
            }
        }
        result.summary.candidate_pairs = same_lang_pairs;
    }
    else
    {
        const auto inv = indexing::build_index(result.sources, options.similarity_mode);
        indexed_pairs = indexing::candidate_pairs(
            inv, options.min_shared_for_candidate, options.similarity_mode, {}, &result.warnings);
        result.summary.candidate_pairs = indexed_pairs.size();
    }

    const auto t_idx1 = Clock::now();
    result.summary.timings.indexing_ms = elapsed_ms(t_idx0, t_idx1);

    // Step 3: Lock-free parallel comparison without O(N^2) empty-match allocation.
    const auto t_cmp0 = Clock::now();
    const std::size_t workers = resolve_worker_count(options.threads);
    const std::size_t total_work = use_exhaustive ? same_lang_pairs : indexed_pairs.size();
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

    auto match_cmp = [](const Match& x, const Match& y) noexcept
    {
        if (x.similarity != y.similarity) return x.similarity > y.similarity;
        if (x.max_containment != y.max_containment) return x.max_containment > y.max_containment;
        if (x.lhs != y.lhs) return x.lhs < y.lhs;
        return x.rhs < y.rhs;
    };

    auto qualifies_threshold = [&](const Match& m) noexcept -> bool
    {
        if (options.threshold <= 0.0)
        {
            return m.evidence_status == EvidenceStatus::Sufficient || use_exhaustive;
        }
        if (m.evidence_status != EvidenceStatus::Sufficient)
        {
            return false;
        }
        const double containment_floor = std::max(options.threshold, 60.0);
        return (m.similarity + 1e-9 >= options.threshold) ||
               (m.max_containment + 1e-9 >= containment_floor);
    };

    const std::size_t bucket_keep_cap = (options.max_kept_matches > 0)
        ? std::max(options.max_kept_matches, options.top_n)
        : std::size_t{0};

    std::vector<Match> kept;
    double highest_sim = 0.0;
    double sum_qualifying_sim = 0.0;
    std::size_t sufficient_evaluated = 0;
    double sum_sufficient_sim = 0.0;
    std::size_t matches_above_thresh = 0;

    const std::size_t work_items = use_exhaustive ? exhaustive_rows.size() : indexed_pairs.size();
    if (work_items > 0)
    {
        const std::size_t num_buckets = std::min(workers, std::max<std::size_t>(1, work_items));
        std::vector<std::vector<Match>> buckets(num_buckets);
        std::vector<double> bucket_max(num_buckets, 0.0);
        std::vector<double> bucket_sum(num_buckets, 0.0);
        std::vector<std::size_t> bucket_suff(num_buckets, 0);
        std::vector<std::size_t> bucket_above(num_buckets, 0);
        std::vector<double> bucket_above_sum(num_buckets, 0.0);

        auto record_pair = [&](std::size_t b, std::size_t lhs, std::size_t rhs)
        {
            auto m = evaluate_pair_scores(
                lhs, rhs, result.sources, options, tok_idf_by_lang, ast_idf_by_lang);

            if (m.evidence_status == EvidenceStatus::Sufficient)
            {
                if (m.similarity > bucket_max[b]) bucket_max[b] = m.similarity;
                bucket_sum[b] += m.similarity;
                ++bucket_suff[b];
                if (m.similarity + 1e-9 >= options.threshold ||
                    m.max_containment + 1e-9 >= options.threshold)
                {
                    ++bucket_above[b];
                    bucket_above_sum[b] += m.similarity;
                }
            }

            if (qualifies_threshold(m))
            {
                auto& out_vec = buckets[b];
                out_vec.push_back(std::move(m));
                if (bucket_keep_cap > 0 && out_vec.size() >= bucket_keep_cap * 2)
                {
                    std::sort(out_vec.begin(), out_vec.end(), match_cmp);
                    out_vec.resize(bucket_keep_cap);
                }
            }
        };

        if (use_exhaustive)
        {
            parallel_for_indices(num_buckets, workers, [&](std::size_t b)
            {
                // Round-robin over rows balances O(N^2) triangular row sizes evenly.
                for (std::size_t r = b; r < exhaustive_rows.size(); r += num_buckets)
                {
                    const auto& er = exhaustive_rows[r];
                    const auto& idxs = *er.docs;
                    const std::size_t lhs = idxs[er.row];
                    for (std::size_t col = er.row + 1; col < idxs.size(); ++col)
                    {
                        record_pair(b, lhs, idxs[col]);
                    }
                }
            });
        }
        else
        {
            const std::size_t chunk_size = (indexed_pairs.size() + num_buckets - 1) / num_buckets;
            parallel_for_indices(num_buckets, workers, [&](std::size_t b)
            {
                const std::size_t begin = b * chunk_size;
                const std::size_t end = std::min(indexed_pairs.size(), begin + chunk_size);
                for (std::size_t idx = begin; idx < end; ++idx)
                {
                    record_pair(b, indexed_pairs[idx].first, indexed_pairs[idx].second);
                }
            });
        }

        std::size_t total_kept = 0;
        for (std::size_t b = 0; b < num_buckets; ++b)
        {
            total_kept += buckets[b].size();
            highest_sim = std::max(highest_sim, bucket_max[b]);
            sum_sufficient_sim += bucket_sum[b];
            sufficient_evaluated += bucket_suff[b];
            matches_above_thresh += bucket_above[b];
            sum_qualifying_sim += bucket_above_sum[b];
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

    // Free candidate indices immediately before fragment reconstruction.
    {
        std::vector<std::pair<std::size_t, std::size_t>> empty_idx;
        indexed_pairs.swap(empty_idx);
        std::vector<ExhaustiveRow> empty_rows;
        exhaustive_rows.swap(empty_rows);
    }

    std::sort(kept.begin(), kept.end(), match_cmp);

    if (bucket_keep_cap > 0 && kept.size() > bucket_keep_cap)
    {
        kept.resize(bucket_keep_cap);
    }

    if (options.top_n == 0 && options.max_kept_matches > 0 && matches_above_thresh > options.max_kept_matches)
    {
        result.warnings.push_back(
            "Match list capped at " + std::to_string(kept.size()) + " of " +
            std::to_string(matches_above_thresh) + " qualifying pairs to bound memory; pass --top N to override.");
    }

    result.summary.matches_above_threshold = matches_above_thresh;
    result.summary.highest = highest_sim;
    result.summary.average = (sufficient_evaluated > 0)
        ? (sum_sufficient_sim / static_cast<double>(sufficient_evaluated))
        : (matches_above_thresh > 0 ? sum_qualifying_sim / static_cast<double>(matches_above_thresh) : 0.0);

    const auto t_cmp1 = Clock::now();
    result.summary.timings.comparison_ms = elapsed_ms(t_cmp0, t_cmp1);

    // Step 4: Bounded parallel matched-region reconstruction & function matching ONLY on
    // matches surviving --top N (saving memory on massive boilerplate corpora), while keeping
    // full graph edges over all kept qualifying pairs.
    const auto t_frag0 = Clock::now();
    const std::size_t report_count = (options.top_n > 0)
        ? std::min(kept.size(), options.top_n)
        : kept.size();

    FunctionMatchOptions fn_opts;
    fn_opts.min_similarity = std::max(30.0, options.threshold);
    fn_opts.weight_token = options.weight_token;
    fn_opts.weight_ast = options.weight_ast;
    fn_opts.similarity_mode = options.similarity_mode;

    fragments::FragmentOptions frag_opts = options.fragment_options;
    frag_opts.similarity_mode = options.similarity_mode;

    std::vector<std::vector<FunctionMatch>> per_pair_funcs(report_count);

    parallel_for_indices(report_count, workers, [&](std::size_t idx)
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

            if (m.similarity > 0.0 || m.max_containment > 0.0 || options.threshold <= 0.0)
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
            ci.max_containment = m.max_containment;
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

    // Step 5: Build relationship graph over ALL qualifying kept matches BEFORE applying --top N!
    const auto t_graph0 = Clock::now();
    std::vector<graph::EdgeInput> edge_inputs;
    edge_inputs.reserve(kept.size());
    const double graph_containment_floor = (options.threshold > 0.0)
        ? std::max(options.threshold, 60.0)
        : 0.0;
    for (std::size_t idx = 0; idx < kept.size(); ++idx)
    {
        const auto& m = kept[idx];
        if (m.evidence_status != EvidenceStatus::Sufficient) continue;
        if (m.similarity <= 0.0 && m.max_containment <= 0.0) continue;
        if (m.similarity + 1e-9 < options.threshold && m.max_containment + 1e-9 < graph_containment_floor)
        {
            continue;
        }

        const bool has_reconstructed = (idx < report_count);
        const CloneType edge_clone_type = has_reconstructed
            ? m.clone_type
            : ((m.similarity >= 80.0 || m.ast_similarity >= 85.0)
                   ? CloneType::Type2
                   : ((m.similarity >= 25.0 || m.max_containment >= 60.0)
                          ? CloneType::Type3
                          : CloneType::None));
        edge_inputs.push_back(graph::EdgeInput{
            m.lhs,
            m.rhs,
            m.similarity,
            m.token_similarity,
            m.ast_similarity,
            m.weighted_similarity,
            m.shared_token_fingerprints + m.shared_ast_fingerprints,
            m.region_count,
            has_reconstructed ? m.coverage_a : m.containment_a,
            has_reconstructed ? m.coverage_b : m.containment_b,
            edge_clone_type,
            m.evidence_status,
            m.max_containment
        });
    }
    result.graph = graph::build_clone_graph(result.sources, edge_inputs);
    const auto t_graph1 = Clock::now();
    result.summary.timings.graph_ms = elapsed_ms(t_graph0, t_graph1);

    if (kept.size() > report_count)
    {
        kept.resize(report_count);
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

    auto discovered = fs::discover_sources(root, d_opts);

    // Exclude any baseline files/directory nested inside the submission root so starter files
    // passed via --baseline are never also scored as student submissions.
    if (!options.baseline_path.empty())
    {
        namespace stdfs = std::filesystem;
        auto canonical_norm = [](const stdfs::path& p) -> std::string
        {
            std::error_code ec;
            stdfs::path cp = stdfs::weakly_canonical(p, ec);
            std::string s = text::normalize_slashes((ec ? p.lexically_normal() : cp).string());
            while (s.size() > 1 && s.back() == '/') s.pop_back();
#ifdef _WIN32
            s = text::to_lower(s);
#endif
            return s;
        };

        std::unordered_set<std::string> base_files_canon;
        std::string base_dir_canon;
        std::error_code bec;
        const stdfs::path bp(options.baseline_path);
        const auto bstat = stdfs::status(bp, bec);
        if (!bec && stdfs::is_directory(bstat))
        {
            base_dir_canon = canonical_norm(bp);
            for (const auto& bf : fs::discover_sources(options.baseline_path))
            {
                base_files_canon.insert(canonical_norm(stdfs::path(bf.path)));
            }
        }
        else if (!bec && stdfs::is_regular_file(bstat))
        {
            base_files_canon.insert(canonical_norm(bp));
        }

        std::vector<fs::DiscoveredFile> filtered;
        filtered.reserve(discovered.size());
        std::size_t excluded_nested = 0;
        for (auto& df : discovered)
        {
            const std::string cpath = canonical_norm(stdfs::path(df.path));
            const bool exact_hit = base_files_canon.count(cpath) > 0;
            const bool inside_dir = !base_dir_canon.empty() &&
                (cpath == base_dir_canon ||
                 (cpath.size() > base_dir_canon.size() &&
                  cpath.compare(0, base_dir_canon.size(), base_dir_canon) == 0 &&
                  cpath[base_dir_canon.size()] == '/'));
            if (exact_hit || inside_dir)
            {
                ++excluded_nested;
                continue;
            }
            filtered.push_back(std::move(df));
        }
        if (excluded_nested > 0)
        {
            disc_warnings.push_back(
                "excluded " + std::to_string(excluded_nested) +
                " baseline file(s) nested inside submission root '" +
                text::normalize_slashes(options.baseline_path) + "'");
        }
        discovered = std::move(filtered);
    }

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
