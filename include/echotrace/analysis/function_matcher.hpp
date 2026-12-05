#ifndef ECHOTRACE_ANALYSIS_FUNCTION_MATCHER_HPP
#define ECHOTRACE_ANALYSIS_FUNCTION_MATCHER_HPP

#include "echotrace/core/types.hpp"
#include "echotrace/parsing/document.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace echotrace::analysis
{

struct FunctionMatch
{
    std::size_t lhs_file = 0;
    std::size_t rhs_file = 0;
    std::size_t lhs_func_idx = 0;
    std::size_t rhs_func_idx = 0;

    std::string lhs_file_path;
    std::string rhs_file_path;
    std::string lhs_name;
    std::string rhs_name;
    std::string kind;

    std::size_t lhs_start_line = 1;
    std::size_t lhs_end_line = 1;
    std::size_t rhs_start_line = 1;
    std::size_t rhs_end_line = 1;

    double token_similarity = 0.0;
    double ast_similarity = 0.0;
    double hybrid_similarity = 0.0;
    CloneType clone_type = CloneType::None;
};

struct FunctionMatchOptions
{
    std::size_t min_tokens = 6;
    double min_similarity = 50.0;
    double weight_token = 0.5;
    double weight_ast = 0.5;
    SimilarityMode similarity_mode = SimilarityMode::Hybrid;
    std::size_t max_matches_per_pair = 256;
};

/// Compare extracted concrete function definitions between [a] and [b].
/// Never compares constructors with non-constructors or incompatible languages.
std::vector<FunctionMatch> match_functions_pair(const ParsedSource& a,
                                                const ParsedSource& b,
                                                std::size_t a_file_idx,
                                                std::size_t b_file_idx,
                                                const FunctionMatchOptions& opts = {});

} // namespace echotrace::analysis

#endif // ECHOTRACE_ANALYSIS_FUNCTION_MATCHER_HPP
