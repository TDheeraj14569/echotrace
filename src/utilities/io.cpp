#include "echotrace/utilities/io.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace echotrace::io
{

std::string read_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
    {
        throw std::runtime_error("could not open '" + path + "'");
    }

    const auto end = in.tellg();
    if (end < 0)
    {
        throw std::runtime_error("could not measure '" + path + "'");
    }

    std::string out(static_cast<std::size_t>(end), '\0');
    in.seekg(0, std::ios::beg);

    if (!out.empty())
    {
        in.read(&out[0], static_cast<std::streamsize>(out.size()));
        if (!in)
        {
            throw std::runtime_error("could not read '" + path + "'");
        }
    }

    return out;
}

void write_file_atomic(const std::string& path, std::string_view content)
{
    const std::filesystem::path target(path);
    const std::filesystem::path parent = target.parent_path();
    std::error_code ec;
    if (!parent.empty() && !std::filesystem::exists(parent, ec))
    {
        std::filesystem::create_directories(parent, ec);
        if (ec)
        {
            throw std::runtime_error("could not create parent directory for '" + path + "': " + ec.message());
        }
    }

    const std::filesystem::path tmp = path + ".echotrace.tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            throw std::runtime_error("could not open temporary output file '" + tmp.string() + "'");
        }
        if (!content.empty())
        {
            out.write(content.data(), static_cast<std::streamsize>(content.size()));
        }
        out.flush();
        if (!out)
        {
            std::filesystem::remove(tmp, ec);
            throw std::runtime_error("failed while writing temporary output file '" + tmp.string() + "'");
        }
    }

    std::filesystem::rename(tmp, target, ec);
    if (ec)
    {
        std::filesystem::remove(tmp, ec);
        throw std::runtime_error("could not commit report to '" + path + "': " + ec.message());
    }
}

} // namespace echotrace::io
