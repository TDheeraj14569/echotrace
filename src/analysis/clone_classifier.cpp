#include "echotrace/analysis/clone_classifier.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace echotrace::analysis
{

namespace
{

std::string fmt1(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    return std::string(buf);
}

} // namespace

CloneClassificationResult classify_clone(const CloneClassificationInput& in,
                                         SimilarityMode mode)
{
    CloneClassificationResult res;
    if (in.evidence_status != EvidenceStatus::Sufficient)
    {
        res.type = CloneType::None;
        res.explanation = "Insufficient non-baseline fingerprint evidence for reliable syntactic comparison.";
        return res;
    }

    const double primary = (mode == SimilarityMode::Token)
        ? in.token_similarity
        : ((mode == SimilarityMode::Ast) ? in.ast_similarity : in.hybrid_similarity);

    const double min_cov = std::min(in.coverage_a, in.coverage_b);
    const double max_cov = std::max(in.coverage_a, in.coverage_b);

    // Require minimum corroborating span/fingerprint support before asserting Type 3 on longer files
    // so coincidental single boilerplate k-grams do not trigger false syntactic clone labels.
    const bool has_meaningful_support =
        (std::max(in.token_count_a, in.token_count_b) < 10 && primary >= 70.0) ||
        (in.longest_region_tokens >= 6) ||
        (in.shared_fingerprint_count >= 2) ||
        (in.matched_function_count >= 1) ||
        (in.ast_similarity >= 40.0);

    const bool type1 = (in.token_similarity >= 95.0) &&
                       (in.ast_similarity >= 95.0 || in.ast_similarity == 0.0) &&
                       (min_cov >= 95.0) &&
                       (in.raw_lexical_match_ratio >= 0.99);

    const bool type2 = !type1 &&
                       ((in.token_similarity >= 80.0 || in.ast_similarity >= 85.0) &&
                        max_cov >= 70.0 &&
                        (in.region_count >= 1 || in.ast_similarity >= 85.0));

    const bool type3 = !type1 && !type2 && has_meaningful_support &&
                       ((primary >= 25.0 || in.weighted_similarity >= 25.0 ||
                         in.matched_function_count >= 1 ||
                         (in.max_containment >= 60.0 && in.longest_region_tokens >= 18) ||
                         (max_cov >= 55.0 && primary >= 20.0)) &&
                        (in.region_count >= 1 || in.matched_function_count >= 1 || in.ast_similarity >= 25.0));

    std::ostringstream os;
    os << "Token " << fmt1(in.token_similarity) << "%, AST " << fmt1(in.ast_similarity)
       << "%, Weighted " << fmt1(in.weighted_similarity) << "%; coverage "
       << fmt1(in.coverage_a) << "% (A) / " << fmt1(in.coverage_b) << "% (B) across "
       << in.region_count << " region(s)";
    if (in.matched_function_count > 0)
    {
        os << ", " << in.matched_function_count << " matched function(s)";
    }

    if (type1)
    {
        res.type = CloneType::Type1;
        os << "; raw non-comment lexemes match -> Type 1 (formatting/comment clone).";
    }
    else if (type2)
    {
        res.type = CloneType::Type2;
        os << "; syntactic structure matches with renamed identifiers/literals -> Type 2 (structural clone).";
    }
    else if (type3)
    {
        res.type = CloneType::Type3;
        os << "; partial or edited regions align -> Type 3 (near-miss/partial clone).";
    }
    else
    {
        res.type = CloneType::None;
        os << "; below syntactic clone classification criteria.";
    }

    res.explanation = os.str();
    return res;
}

} // namespace echotrace::analysis
