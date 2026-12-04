#ifndef ECHOTRACE_UTILITIES_FS_TRAVERSAL_HPP
#define ECHOTRACE_UTILITIES_FS_TRAVERSAL_HPP

#include <string>
#include <vector>

namespace echotrace::fs
{

/// A discovered source file: [path] is openable on disk; [display] is the
/// normalized POSIX-style path relative to the scan root.
struct DiscoveredFile
{
    std::string path;
    std::string display;
};

/// Options controlling directory discovery.
struct DiscoveryOptions
{
    /// Collapse paths resolving to the same canonical filesystem entry.
    bool deduplicate = true;

    /// Optional explicit warning output for skipped symlinks/cycles/unreadable entries.
    std::vector<std::string>* warnings = nullptr;
};

/// Recursively discover supported source files under [root].
/// Supported extensions: .c .h .cpp .cc .cxx .hpp .hh .hxx .py .pyw .java .js .jsx .ts .tsx.
/// Safely detects and breaks directory symlink cycles.
/// Results are deterministically sorted by [display].
std::vector<DiscoveredFile> discover_sources(const std::string& root,
                                             const DiscoveryOptions& options = {});

/// True if [filename] has any supported source extension.
bool has_supported_extension(const std::string& filename);

/// True if [dir_name] should be pruned during traversal.
bool is_ignored_directory(const std::string& dir_name);

} // namespace echotrace::fs

#endif // ECHOTRACE_UTILITIES_FS_TRAVERSAL_HPP
