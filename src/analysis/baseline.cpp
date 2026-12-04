#include "echotrace/analysis/baseline.hpp"
#include "echotrace/utilities/fs_traversal.hpp"
#include "echotrace/utilities/io.hpp"

#include <algorithm>
#include <exception>

namespace echotrace::analysis
{

namespace
{

template <typename SetType>
std::size_t filter_fingerprint_result(fingerprint::FingerprintResult& fp, const SetType& baseline_set)
{
    if (baseline_set.empty() || fp.set.empty())
    {
        return 0;
    }

    std::size_t removed = 0;
    for (auto it = fp.set.begin(); it != fp.set.end();)
    {
        if (baseline_set.find(*it) != baseline_set.end())
        {
            fp.index.erase(*it);
            it = fp.set.erase(it);
            ++removed;
        }
        else
        {
            ++it;
        }
    }
    return removed;
}

} // namespace

BaselineCorpus build_baseline_from_sources(const std::vector<ParsedSource>& baseline_sources)
{
    BaselineCorpus corpus;
    for (const auto& bs : baseline_sources)
    {
        if (bs.language == Language::Unknown)
        {
            corpus.warnings.push_back("baseline file '" + bs.path + "' has unsupported language");
            continue;
        }
        const int lang_key = static_cast<int>(bs.language);
        auto& tok_set = corpus.token_hashes[lang_key];
        tok_set.insert(bs.token_fp.set.begin(), bs.token_fp.set.end());

        auto& ast_set = corpus.ast_hashes[lang_key];
        ast_set.insert(bs.ast_fp.set.begin(), bs.ast_fp.set.end());

        corpus.files.push_back(BaselineFileInfo{
            bs.path,
            bs.language,
            bs.parse_status,
            bs.token_fp.set.size(),
            bs.ast_fp.set.size()
        });

        if (bs.parse_status == ParseStatus::Incomplete)
        {
            corpus.warnings.push_back("baseline file '" + bs.path + "' had syntax errors");
        }
    }
    return corpus;
}

BaselineCorpus load_baseline(const std::string& baseline_path,
                             const ParseOptions& parse_opts)
{
    BaselineCorpus corpus;
    if (baseline_path.empty())
    {
        return corpus;
    }

    fs::DiscoveryOptions dopts;
    dopts.warnings = &corpus.warnings;
    const auto discovered = fs::discover_sources(baseline_path, dopts);
    if (discovered.empty())
    {
        corpus.warnings.push_back("baseline path '" + baseline_path + "' contains no supported source files");
        return corpus;
    }

    std::vector<ParsedSource> parsed_list;
    parsed_list.reserve(discovered.size());
    for (const auto& f : discovered)
    {
        try
        {
            const std::string content = io::read_file(f.path);
            const Language lang = detect_language(f.path, parse_opts.detection);
            auto parsed = parse_source(content, lang, f.display, parse_opts);
            parsed_list.push_back(std::move(parsed));
        }
        catch (const std::exception& ex)
        {
            corpus.warnings.push_back("failed to read baseline file '" + f.display + "': " + ex.what());
        }
    }

    auto built = build_baseline_from_sources(parsed_list);
    built.warnings.insert(built.warnings.begin(), corpus.warnings.begin(), corpus.warnings.end());
    return built;
}

void apply_baseline(ParsedSource& doc, const BaselineCorpus& baseline)
{
    doc.effective_token_fp = doc.token_fp;
    doc.effective_ast_fp = doc.ast_fp;
    doc.baseline_suppressed_token = 0;
    doc.baseline_suppressed_ast = 0;

    if (doc.language == Language::Unknown)
    {
        doc.evidence_status = EvidenceStatus::InsufficientEvidence;
        return;
    }

    const bool had_orig = !doc.token_fp.set.empty() || !doc.ast_fp.set.empty();
    const int lang_key = static_cast<int>(doc.language);

    if (const auto it = baseline.token_hashes.find(lang_key); it != baseline.token_hashes.end())
    {
        doc.baseline_suppressed_token = filter_fingerprint_result(doc.effective_token_fp, it->second);
    }
    if (const auto it = baseline.ast_hashes.find(lang_key); it != baseline.ast_hashes.end())
    {
        doc.baseline_suppressed_ast = filter_fingerprint_result(doc.effective_ast_fp, it->second);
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

    if (doc.effective_token_fp.set.empty() && doc.effective_ast_fp.set.empty())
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
