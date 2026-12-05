#include "echotrace/utilities/text.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace echotrace::text
{

std::string trim(std::string_view s)
{
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r'))
    {
        ++b;
    }
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r'))
    {
        --e;
    }
    return std::string(s.data() + b, e - b);
}

std::string to_lower(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        out.push_back(static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c));
    }
    return out;
}

bool ends_with_any(std::string_view s, std::initializer_list<std::string_view> suffixes)
{
    for (auto suf : suffixes)
    {
        if (s.size() >= suf.size() && s.substr(s.size() - suf.size()) == suf)
        {
            return true;
        }
    }
    return false;
}

std::string normalize_slashes(std::string_view path)
{
    std::string out(path);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

std::string html_escape(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '&':  out += "&amp;"; break;
        case '<':  out += "&lt;"; break;
        case '>':  out += "&gt;"; break;
        case '"':  out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string csv_escape(std::string_view s)
{
    // Defuse spreadsheet formula injection (=, +, -, @, TAB, CR) when CSV is opened in Excel/Calc.
    bool formula_risk = false;
    if (!s.empty())
    {
        const char first = s.front();
        if (first == '=' || first == '+' || first == '-' ||
            first == '@' || first == '\t' || first == '\r')
        {
            formula_risk = true;
        }
    }

    const bool needs_quote = formula_risk || s.find_first_of(",\"\n\r") != std::string_view::npos;
    std::string out;
    out.reserve(s.size() + 4);
    if (needs_quote)
    {
        out.push_back('"');
        if (formula_risk)
        {
            out.push_back('\'');
        }
        for (char c : s)
        {
            if (c == '"')
            {
                out += "\"\"";
            }
            else
            {
                out.push_back(c);
            }
        }
        out.push_back('"');
    }
    else
    {
        out.append(s.data(), s.size());
    }
    return out;
}

std::string json_escape(std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c)
        {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20 || c == 0x7F)
            {
                char buf[7];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            }
            else
            {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

std::size_t utf8_bom_length(std::string_view s) noexcept
{
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF)
    {
        return 3;
    }
    return 0;
}

bool is_valid_utf8_text(std::string_view s) noexcept
{
    std::size_t i = utf8_bom_length(s);
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0x00)
        {
            return false; // Reject embedded NUL bytes (binary/malformed input)
        }
        if (c <= 0x7F)
        {
            ++i;
            continue;
        }

        std::size_t seq_len = 0;
        std::uint32_t cp = 0;
        std::uint32_t min_cp = 0;

        if ((c & 0xE0) == 0xC0)
        {
            seq_len = 2;
            cp = c & 0x1F;
            min_cp = 0x80;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            seq_len = 3;
            cp = c & 0x0F;
            min_cp = 0x800;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            seq_len = 4;
            cp = c & 0x07;
            min_cp = 0x10000;
        }
        else
        {
            return false;
        }

        if (i + seq_len > s.size())
        {
            return false;
        }
        for (std::size_t k = 1; k < seq_len; ++k)
        {
            const unsigned char cont = static_cast<unsigned char>(s[i + k]);
            if ((cont & 0xC0) != 0x80)
            {
                return false;
            }
            cp = (cp << 6) | (cont & 0x3F);
        }

        if (cp < min_cp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        {
            return false;
        }
        i += seq_len;
    }
    return true;
}

std::size_t utf8_byte_to_utf16_offset(std::string_view utf8, std::size_t byte_offset) noexcept
{
    const std::size_t limit = std::min(byte_offset, utf8.size());
    std::size_t utf16 = 0;
    std::size_t i = 0;

    while (i < limit)
    {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        if (c < 0x80)
        {
            ++i;
            ++utf16;
        }
        else if ((c & 0xE0) == 0xC0 && i + 1 < limit)
        {
            i += 2;
            ++utf16;
        }
        else if ((c & 0xF0) == 0xE0 && i + 2 < limit)
        {
            i += 3;
            ++utf16;
        }
        else if ((c & 0xF8) == 0xF0 && i + 3 < limit)
        {
            i += 4;
            utf16 += 2; // Astral plane -> UTF-16 surrogate pair
        }
        else
        {
            ++i;
            ++utf16;
        }
    }
    return utf16;
}

LineIndex::LineIndex(std::string_view source)
    : line_starts_{0}, source_size_(source.size())
{
    line_starts_.reserve(source.size() / 40 + 1);
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        if (source[i] == '\n')
        {
            line_starts_.push_back(i + 1);
        }
    }
}

std::pair<std::size_t, std::size_t> LineIndex::line_col(std::size_t byte_offset) const noexcept
{
    const std::size_t clamped = std::min(byte_offset, source_size_);
    auto it = std::upper_bound(line_starts_.begin(), line_starts_.end(), clamped);
    if (it == line_starts_.begin())
    {
        return {1, 1};
    }
    --it;
    const std::size_t line_idx = static_cast<std::size_t>(it - line_starts_.begin());
    const std::size_t col = (clamped - *it) + 1;
    return {line_idx + 1, col};
}

} // namespace echotrace::text
