#ifndef ECHOTRACE_UTILITIES_TEXT_HPP
#define ECHOTRACE_UTILITIES_TEXT_HPP

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace echotrace::text
{

/// Trim leading and trailing ASCII whitespace from [s].
std::string trim(std::string_view s);

/// Lower-case an ASCII string (locale-independent).
std::string to_lower(std::string_view s);

/// True if [s] ends with any of [suffixes] (case-insensitive ASCII).
bool ends_with_any(std::string_view s, std::initializer_list<std::string_view> suffixes);

/// Normalize path separators to POSIX '/' for deterministic cross-platform display.
std::string normalize_slashes(std::string_view path);

/// Escape [s] for safe inclusion in an HTML text node or attribute.
std::string html_escape(std::string_view s);

/// Quote and escape [s] for RFC-4180 CSV output.
std::string csv_escape(std::string_view s);

/// Escape [s] for safe inclusion inside a JSON string literal (without quotes).
/// Handles quotes, backslashes, control chars, and preserves valid UTF-8 cleanly.
std::string json_escape(std::string_view s);

/// Return byte offset after UTF-8 BOM (3 if present at start of [s], else 0).
std::size_t utf8_bom_length(std::string_view s) noexcept;

/// True if [s] contains valid UTF-8 byte sequences (after optional BOM) and no NUL bytes.
bool is_valid_utf8_text(std::string_view s) noexcept;

/// Compute number of UTF-16 code units corresponding to UTF-8 prefix [0, byte_offset).
std::size_t utf8_byte_to_utf16_offset(std::string_view utf8, std::size_t byte_offset) noexcept;

/// Precomputed line start byte offsets for O(log L) byte-offset -> (line, col) conversion.
class LineIndex
{
public:
    LineIndex() = default;
    explicit LineIndex(std::string_view source);

    /// Convert 0-based UTF-8 byte offset into 1-based (line, column in UTF-8 bytes/cols).
    std::pair<std::size_t, std::size_t> line_col(std::size_t byte_offset) const noexcept;

    std::size_t line_count() const noexcept { return line_starts_.size(); }

private:
    std::vector<std::size_t> line_starts_{0};
    std::size_t source_size_ = 0;
};

} // namespace echotrace::text

#endif // ECHOTRACE_UTILITIES_TEXT_HPP
