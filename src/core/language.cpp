#include "echotrace/core/language.hpp"
#include "echotrace/utilities/text.hpp"

#include <algorithm>
#include <filesystem>

namespace echotrace
{

namespace
{

bool contains_ext(std::string_view ext, Language lang)
{
    const auto& list = language_extensions(lang);
    return std::find(list.begin(), list.end(), ext) != list.end();
}

std::string lower_extension(std::string_view filename)
{
    const std::filesystem::path p(filename);
    return text::to_lower(p.extension().string());
}

} // namespace

Language detect_language(std::string_view filename, const LanguageDetectionOptions& opts)
{
    const std::string ext = lower_extension(filename);
    if (ext.empty())
    {
        return Language::Unknown;
    }

    if (opts.force_language != Language::Unknown)
    {
        // Only apply force_language if extension is actually a known source file
        // (caller explicitly overriding ambiguous `.h` or forced input language).
        if (has_supported_extension(filename))
        {
            return opts.force_language;
        }
        return Language::Unknown;
    }

    if (ext == ".h")
    {
        return (opts.header_default == HeaderLanguageDefault::Cpp) ? Language::Cpp : Language::C;
    }
    if (ext == ".c")
    {
        return Language::C;
    }
    if (contains_ext(ext, Language::Cpp))
    {
        return Language::Cpp;
    }
    if (contains_ext(ext, Language::Python))
    {
        return Language::Python;
    }
    if (contains_ext(ext, Language::Java))
    {
        return Language::Java;
    }
    if (contains_ext(ext, Language::JavaScript))
    {
        return Language::JavaScript;
    }
    if (contains_ext(ext, Language::TypeScript))
    {
        return Language::TypeScript;
    }
    return Language::Unknown;
}

ParserGrammar select_parser_grammar(std::string_view filename, Language lang)
{
    switch (lang)
    {
    case Language::C:
        return ParserGrammar::C;
    case Language::Cpp:
        return ParserGrammar::Cpp;
    case Language::Python:
        return ParserGrammar::Python;
    case Language::Java:
        return ParserGrammar::Java;
    case Language::JavaScript:
        return ParserGrammar::JavaScript;
    case Language::TypeScript:
    {
        const std::string ext = lower_extension(filename);
        return (ext == ".tsx") ? ParserGrammar::Tsx : ParserGrammar::TypeScript;
    }
    case Language::Unknown:
    default:
        return ParserGrammar::Unknown;
    }
}

Language parse_language_name(std::string_view name)
{
    const std::string lower = text::to_lower(text::trim(name));
    if (lower == "c") return Language::C;
    if (lower == "cpp" || lower == "c++" || lower == "cxx") return Language::Cpp;
    if (lower == "py" || lower == "python") return Language::Python;
    if (lower == "java") return Language::Java;
    if (lower == "js" || lower == "javascript" || lower == "jsx") return Language::JavaScript;
    if (lower == "ts" || lower == "typescript" || lower == "tsx") return Language::TypeScript;
    return Language::Unknown;
}

const char* language_name(Language lang)
{
    switch (lang)
    {
    case Language::C:          return "C";
    case Language::Cpp:        return "C++";
    case Language::Python:     return "Python";
    case Language::Java:       return "Java";
    case Language::JavaScript: return "JavaScript";
    case Language::TypeScript: return "TypeScript";
    case Language::Unknown:    return "Unknown";
    }
    return "Unknown";
}

const char* language_slug(Language lang)
{
    switch (lang)
    {
    case Language::C:          return "c";
    case Language::Cpp:        return "cpp";
    case Language::Python:     return "python";
    case Language::Java:       return "java";
    case Language::JavaScript: return "javascript";
    case Language::TypeScript: return "typescript";
    case Language::Unknown:    return "unknown";
    }
    return "unknown";
}

const std::vector<std::string_view>& language_extensions(Language lang)
{
    static const std::vector<std::string_view> exts_c          = {".c", ".h"};
    static const std::vector<std::string_view> exts_cpp        = {".cpp", ".cc", ".cxx", ".hpp", ".hh", ".hxx"};
    static const std::vector<std::string_view> exts_python     = {".py", ".pyw"};
    static const std::vector<std::string_view> exts_java       = {".java"};
    static const std::vector<std::string_view> exts_javascript = {".js", ".jsx"};
    static const std::vector<std::string_view> exts_typescript = {".ts", ".tsx"};
    static const std::vector<std::string_view> exts_empty      = {};

    switch (lang)
    {
    case Language::C:          return exts_c;
    case Language::Cpp:        return exts_cpp;
    case Language::Python:     return exts_python;
    case Language::Java:       return exts_java;
    case Language::JavaScript: return exts_javascript;
    case Language::TypeScript: return exts_typescript;
    case Language::Unknown:    return exts_empty;
    }
    return exts_empty;
}

bool has_supported_extension(std::string_view filename)
{
    const std::string ext = lower_extension(filename);
    if (ext.empty())
    {
        return false;
    }
    return contains_ext(ext, Language::C) ||
           contains_ext(ext, Language::Cpp) ||
           contains_ext(ext, Language::Python) ||
           contains_ext(ext, Language::Java) ||
           contains_ext(ext, Language::JavaScript) ||
           contains_ext(ext, Language::TypeScript);
}

bool languages_compatible(Language a, Language b)
{
    return a != Language::Unknown && a == b;
}

} // namespace echotrace
