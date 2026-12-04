#include "echotrace/parsing/language_adapter.hpp"

#include <stdexcept>

namespace echotrace::parsing
{

const LanguageAdapter& get_c_adapter();
const LanguageAdapter& get_cpp_adapter();
const LanguageAdapter& get_python_adapter();
const LanguageAdapter& get_java_adapter();
const LanguageAdapter& get_javascript_adapter();
const LanguageAdapter& get_typescript_adapter();

const LanguageAdapter& get_language_adapter(Language lang)
{
    switch (lang)
    {
    case Language::C:          return get_c_adapter();
    case Language::Cpp:        return get_cpp_adapter();
    case Language::Python:     return get_python_adapter();
    case Language::Java:       return get_java_adapter();
    case Language::JavaScript: return get_javascript_adapter();
    case Language::TypeScript: return get_typescript_adapter();
    case Language::Unknown:
    default:
        throw std::invalid_argument("Unsupported programming language for Tree-sitter adapter");
    }
}

} // namespace echotrace::parsing
