#ifndef ECHOTRACE_CORE_VERSION_HPP
#define ECHOTRACE_CORE_VERSION_HPP

#define ECHOTRACE_VERSION_MAJOR 2
#define ECHOTRACE_VERSION_MINOR 0
#define ECHOTRACE_VERSION_PATCH 0

namespace echotrace
{

/// Engine semantic version.
inline constexpr const char* kVersion = "2.0.0";

/// Fingerprint/AST comparison algorithm version. Bumped whenever tokenization,
/// canonical AST representation, rolling hash, or winnowing semantics change.
inline constexpr const char* kAlgorithmVersion = "2.0.0-winnow64-tsast";

/// JSON report schema version.
inline constexpr const char* kJsonSchemaVersion = "2.0.0";

/// Vendored Tree-sitter core version identifier.
inline constexpr const char* kTreeSitterVersion = "0.27.2";

} // namespace echotrace

#endif // ECHOTRACE_CORE_VERSION_HPP
