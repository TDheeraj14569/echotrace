#ifndef ECHOTRACE_CORE_LANGUAGE_HPP
#define ECHOTRACE_CORE_LANGUAGE_HPP

#include <string>
#include <string_view>
#include <vector>

namespace echotrace
{

/// Programming languages supported by EchoTrace.
/// C and C++ have distinct enum entries and separate Tree-sitter parsers.
/// JavaScript and TypeScript have distinct enum entries; .tsx selects the TSX
/// grammar variant within TypeScript.
enum class Language
{
    Unknown,
    C,
    Cpp,
    Python,
    Java,
    JavaScript,
    TypeScript
};

/// Specific Tree-sitter parser grammar variant.
enum class ParserGrammar
{
    Unknown,
    C,
    Cpp,
    Python,
    Java,
    JavaScript,
    TypeScript,
    Tsx
};

/// Default handling for ambiguous `.h` C/C++ header files when no explicit
/// override is specified. Documented default: C (overridable via CLI/API).
enum class HeaderLanguageDefault
{
    C,
    Cpp
};

/// Options controlling file extension classification.
struct LanguageDetectionOptions
{
    /// Explicit override for all files (when != Language::Unknown).
    Language force_language = Language::Unknown;

    /// Classification applied to ambiguous `.h` headers when [force_language]
    /// is Unknown. Default is C, overridable to Cpp.
    HeaderLanguageDefault header_default = HeaderLanguageDefault::C;
};

/// Detect language from filename/extension using documented rules.
/// Returns Language::Unknown for unsupported extensions.
Language detect_language(std::string_view filename,
                         const LanguageDetectionOptions& opts = {});

/// Resolve the specific Tree-sitter parser grammar for [filename] and [lang].
ParserGrammar select_parser_grammar(std::string_view filename, Language lang);

/// Parse a language identifier string (e.g. "c", "cpp", "c++", "python",
/// "java", "javascript", "js", "typescript", "ts"). Returns Unknown if invalid.
Language parse_language_name(std::string_view name);

/// Canonical human-readable display name.
const char* language_name(Language lang);

/// Canonical machine-readable identifier slug.
const char* language_slug(Language lang);

/// Supported extensions associated with [lang].
const std::vector<std::string_view>& language_extensions(Language lang);

/// True when [filename] has any extension recognized by EchoTrace.
bool has_supported_extension(std::string_view filename);

/// True when two files belong to the same compatible language group and
/// neither is Unknown. C and C++ are NOT merged; JS and TS are NOT merged.
bool languages_compatible(Language a, Language b);

} // namespace echotrace

#endif // ECHOTRACE_CORE_LANGUAGE_HPP
