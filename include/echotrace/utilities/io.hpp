#ifndef ECHOTRACE_UTILITIES_IO_HPP
#define ECHOTRACE_UTILITIES_IO_HPP

#include <string>
#include <string_view>

namespace echotrace::io
{

/// Read an entire file in binary mode (preserving UTF-8 bytes and CRLF/LF verbatim).
/// Throws std::runtime_error with diagnostic context on failure.
std::string read_file(const std::string& path);

/// Atomically write [content] to [path] by writing to a temporary sibling file
/// and renaming into place. Throws std::runtime_error on failure.
void write_file_atomic(const std::string& path, std::string_view content);

} // namespace echotrace::io

#endif // ECHOTRACE_UTILITIES_IO_HPP
