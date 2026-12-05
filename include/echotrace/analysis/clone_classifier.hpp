#ifndef ECHOTRACE_ANALYSIS_CLONE_CLASSIFIER_HPP
#define ECHOTRACE_ANALYSIS_CLONE_CLASSIFIER_HPP

#include "echotrace/core/types.hpp"

#include <cstddef>
#include <string>

namespace echotrace::analysis
{

struct CloneClassificationInput
{
    EvidenceStatus evidence_status = EvidenceStatus::InsufficientEvidence;
    double token_similarity = 0.0;
    double ast_similarity = 0.0;
    double hybrid_similarity = 0.0;
    double weighted_similarity = 0.0;
    double coverage_a = 0.0;
    double coverage_b = 0.0;
    double max_containment = 0.0;
    double raw_lexical_match_ratio = 0.0;
    std::size_t region_count = 0;
    std::size_t longest_region_tokens = 0;
    std::size_t matched_function_count = 0;
    std::size_t shared_fingerprint_count = 0;
    std::size_t token_count_a = 0;
    std::size_t token_count_b = 0;
};

struct CloneClassificationResult
{
    CloneType type = CloneType::None;
    std::string explanation;
};

/// Classify syntactic clone relationship into Type 1, Type 2, Type 3, or None
/// based strictly on measured lexical/AST/coverage/fragment evidence.
/// Type 4 semantic claims are explicitly never emitted.
CloneClassificationResult classify_clone(const CloneClassificationInput& input,
                                         SimilarityMode mode = SimilarityMode::Hybrid);

} // namespace echotrace::analysis

#endif // ECHOTRACE_ANALYSIS_CLONE_CLASSIFIER_HPP
