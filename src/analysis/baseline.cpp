#include "echotrace/analysis/baseline.hpp"
#include "echotrace/utilities/fs_traversal.hpp"
#include "echotrace/utilities/io.hpp"
#include "echotrace/utilities/text.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <stdexcept>

namespace echotrace::analysis
{

namespace
{

std::size_t count_suppressed_hashes(const fingerprint::FingerprintResult& fp,
                                    const std::unordered_set<std::uint64_t>& baseline_set)
{
    if (baseline_set.empty() || fp.set.empty())
    {
        return 0;
    }
    std::size_t removed = 0;
    for (const auto h : fp.set)
    {
        if (baseline_set.count(h) > 0)
        {
            ++removed;
        }
    }
    return removed;
}

std::shared_ptr<fingerprint::FingerprintResult> build_filtered_fp(
    const fingerprint::FingerprintResult& src,
    const std::unordered_set<std::uint64_t>& baseline_set)
{
    auto out = std::make_shared<fingerprint::FingerprintResult>();
    out->effective_k = src.effective_k;
    out->effective_window = src.effective_window;
    out->used_short_fallback = src.used_short_fallback;

    out->set.data.reserve(src.set.size());
    for (const auto h : src.set)
    {
        if (baseline_set.count(h) == 0)
        {
            out->set.data.push_back(h);
        }
    }

    out->sorted_picks.reserve(src.sorted_picks.size());
    for (const auto& pick : src.sorted_picks)
    {
        if (baseline_set.count(pick.hash) == 0)
        {
            out->sorted_picks.push_back(pick);
        }
    }
    return out;
}

} // namespace

BaselineCorpus build_baseline_from_sources(const std::vector<ParsedSource>& baseline_sources)
{
    BaselineCorpus corpus;
    for (const auto& bs : baseline_sources)
    {
        if (bs.language == Language::Unknown) continue;
        const int lang_key = static_cast<int>(bs.language);

        auto& tok_set = corpus.token_hashes[lang_key];
        tok_set.insert(bs.token_fp().set.begin(), bs.token_fp().set.end());

        auto& ast_set = corpus.ast_hashes[lang_key];
        ast_set.insert(bs.ast_fp().set.begin(), bs.ast_fp().set.end());

        corpus.files.push_back(BaselineFileInfo{
            bs.path,
            bs.language,
            bs.parse_status,
            bs.token_fp().set.size(),
            bs.ast_fp().set.size()
        });
    }
    return corpus;
}

BaselineCorpus load_baseline(const std::string& path,
                             const ParseOptions& opts,
                             std::size_t max_file_bytes)
{
    std::error_code ec;
    const auto status = std::filesystem::status(std::filesystem::path(path), ec);
    if (ec)
    {
        throw std::runtime_error("cannot access baseline path '" + path + "': " + ec.message());
    }

    std::vector<std::string> warnings;
    std::vector<fs::DiscoveredFile> discovered;
    if (std::filesystem::is_directory(status))
    {
        fs::DiscoveryOptions d_opts;
        d_opts.deduplicate = true;
        d_opts.warnings = &warnings;
        discovered = fs::discover_sources(path, d_opts);
    }
    else if (std::filesystem::is_regular_file(status))
    {
        discovered.push_back({path, text::normalize_slashes(std::filesystem::path(path).filename().string())});
    }
    else
    {
        throw std::runtime_error("baseline path '" + path + "' is not a file or directory");
    }

    std::vector<ParsedSource> baseline_sources;
    baseline_sources.reserve(discovered.size());

    for (const auto& f : discovered)
    {
        const Language lang = detect_language(f.display, opts.detection);
        if (lang == Language::Unknown) continue;

        try
        {
            if (max_file_bytes > 0)
            {
                std::error_code sz_ec;
                const auto fsz = std::filesystem::file_size(std::filesystem::path(f.path), sz_ec);
                if (!sz_ec && fsz > max_file_bytes)
                {
                    warnings.push_back(
                        "skipped oversized baseline file '" + f.display + "' (" +
                        std::to_string(fsz) + " bytes exceeds limit " +
                        std::to_string(max_file_bytes) + ")");
                    continue;
                }
            }

            const std::string content = io::read_file(f.path);
            baseline_sources.push_back(parse_source(content, lang, f.display, opts));
        }
        catch (const std::exception& ex)
        {
            warnings.push_back("failed reading baseline '" + f.display + "': " + ex.what());
        }
    }

    auto corpus = build_baseline_from_sources(baseline_sources);
    corpus.warnings.insert(corpus.warnings.end(), warnings.begin(), warnings.end());
    return corpus;
}

void apply_baseline(ParsedSource& doc, const BaselineCorpus& baseline)
{
    doc.baseline_suppressed_token = 0;
    doc.baseline_suppressed_ast = 0;

    if (doc.language == Language::Unknown)
    {
        doc.effective_token_fp_ptr.reset();
        doc.effective_ast_fp_ptr.reset();
        doc.evidence_status = EvidenceStatus::InsufficientEvidence;
        return;
    }

    const bool had_orig = !doc.token_fp().set.empty() || !doc.ast_fp().set.empty();
    const int lang_key = static_cast<int>(doc.language);

    if (const auto it = baseline.token_hashes.find(lang_key); it != baseline.token_hashes.end())
    {
        const std::size_t removed = count_suppressed_hashes(doc.token_fp(), it->second);
        doc.baseline_suppressed_token = removed;
        doc.effective_token_fp_ptr = (removed > 0)
            ? build_filtered_fp(doc.token_fp(), it->second)
            : doc.token_fp_ptr;
    }
    else
    {
        doc.effective_token_fp_ptr = doc.token_fp_ptr;
    }

    if (const auto it = baseline.ast_hashes.find(lang_key); it != baseline.ast_hashes.end())
    {
        const std::size_t removed = count_suppressed_hashes(doc.ast_fp(), it->second);
        doc.baseline_suppressed_ast = removed;
        doc.effective_ast_fp_ptr = (removed > 0)
            ? build_filtered_fp(doc.ast_fp(), it->second)
            : doc.ast_fp_ptr;
    }
    else
    {
        doc.effective_ast_fp_ptr = doc.ast_fp_ptr;
    }

    // Prune baseline fingerprints from extracted FunctionUnits so starter functions
    // do not produce misleading function-level matches either.
    for (auto& fn : doc.functions)
    {
        if (const auto it = baseline.token_hashes.find(lang_key); it != baseline.token_hashes.end())
        {
            fn.token_fingerprints.erase(
                std::remove_if(fn.token_fingerprints.begin(), fn.token_fingerprints.end(),
                               [&it](std::uint64_t h) { return it->second.count(h) > 0; }),
                fn.token_fingerprints.end());
        }
        if (const auto it = baseline.ast_hashes.find(lang_key); it != baseline.ast_hashes.end())
        {
            fn.ast_fingerprints.erase(
                std::remove_if(fn.ast_fingerprints.begin(), fn.ast_fingerprints.end(),
                               [&it](std::uint64_t h) { return it->second.count(h) > 0; }),
                fn.ast_fingerprints.end());
        }
    }

    if (doc.effective_token_fp().set.empty() && doc.effective_ast_fp().set.empty())
    {
        doc.evidence_status = had_orig ? EvidenceStatus::BaselineOnly
                                       : EvidenceStatus::InsufficientEvidence;
    }
    else
    {
        doc.evidence_status = EvidenceStatus::Sufficient;
    }
}

} // namespace echotrace::analysis
