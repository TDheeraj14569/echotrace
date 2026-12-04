#include "echotrace/utilities/fs_traversal.hpp"
#include "echotrace/core/language.hpp"
#include "echotrace/utilities/text.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <system_error>
#include <unordered_set>

namespace echotrace::fs
{

namespace stdfs = std::filesystem;

namespace
{

void walk(const stdfs::path& root,
          const stdfs::path& base,
          const DiscoveryOptions& options,
          std::unordered_set<std::string>& visited_dirs,
          std::vector<DiscoveredFile>& out)
{
    std::error_code ec;
    const auto canon_dir = stdfs::canonical(root, ec);
    const std::string dir_key = ec ? root.lexically_normal().string() : canon_dir.string();
    if (!visited_dirs.insert(dir_key).second)
    {
        if (options.warnings)
        {
            options.warnings->push_back("skipped cyclic directory symlink '" +
                                        text::normalize_slashes(root.string()) + "'");
        }
        return;
    }

    for (auto it = stdfs::directory_iterator(root, ec);
         !ec && it != stdfs::directory_iterator();
         it.increment(ec))
    {
        const auto& entry = *it;
        const auto name = entry.path().filename().string();

        std::error_code entry_ec;
        const bool is_sym = entry.is_symlink(entry_ec);
        const auto target_status = entry.status(entry_ec);
        if (entry_ec)
        {
            if (options.warnings)
            {
                options.warnings->push_back("skipped unreadable entry '" +
                                            text::normalize_slashes(entry.path().string()) +
                                            "': " + entry_ec.message());
            }
            continue;
        }

        if (stdfs::is_directory(target_status))
        {
            if (is_ignored_directory(name))
            {
                continue;
            }
            walk(entry.path(), base, options, visited_dirs, out);
        }
        else if (stdfs::is_regular_file(target_status))
        {
            if (!has_supported_extension(name))
            {
                continue;
            }

            DiscoveredFile file;
            file.path = entry.path().string();

            std::error_code rel_ec;
            auto rel = stdfs::relative(entry.path(), base, rel_ec);
            file.display = text::normalize_slashes(rel_ec ? name : rel.string());
            (void)is_sym;
            out.push_back(std::move(file));
        }
    }

    if (ec)
    {
        throw std::runtime_error("directory traversal failed under '" + root.string() +
                                 "': " + ec.message());
    }
}

} // namespace

bool has_supported_extension(const std::string& filename)
{
    return echotrace::has_supported_extension(filename);
}

bool is_ignored_directory(const std::string& dir_name)
{
    if (dir_name.empty())
    {
        return false;
    }
    if (dir_name[0] == '.')
    {
        return true;
    }
    if (dir_name == "build" || dir_name == "out" || dir_name == "bin" ||
        dir_name == "dist" || dir_name == "node_modules" ||
        dir_name == "__pycache__" || dir_name == "target" || dir_name == "venv")
    {
        return true;
    }
    if (dir_name.size() >= 11 && dir_name.compare(0, 11, "cmake-build") == 0)
    {
        return true;
    }
    return false;
}

std::vector<DiscoveredFile> discover_sources(const std::string& root,
                                             const DiscoveryOptions& options)
{
    std::error_code ec;
    const stdfs::path root_path(root);
    const auto status = stdfs::status(root_path, ec);
    if (ec)
    {
        throw std::runtime_error("cannot access '" + root + "': " + ec.message());
    }

    std::vector<DiscoveredFile> out;

    if (stdfs::is_directory(status))
    {
        std::unordered_set<std::string> visited_dirs;
        walk(root_path, root_path, options, visited_dirs, out);
    }
    else if (stdfs::is_regular_file(status))
    {
        const auto name = root_path.filename().string();
        if (has_supported_extension(name))
        {
            out.push_back({root_path.string(), text::normalize_slashes(name)});
        }
        else
        {
            throw std::runtime_error("'" + root + "' is not a supported source file");
        }
    }
    else
    {
        throw std::runtime_error("'" + root + "' is neither a file nor a directory");
    }

    if (options.deduplicate)
    {
        std::unordered_set<std::string> seen;
        std::vector<DiscoveredFile> unique;
        unique.reserve(out.size());
        for (auto& f : out)
        {
            std::error_code cec;
            const auto canon = stdfs::canonical(f.path, cec).string();
            const auto key = cec ? f.path : canon;
            if (seen.insert(key).second)
            {
                unique.push_back(std::move(f));
            }
        }
        out = std::move(unique);
    }

    std::sort(out.begin(), out.end(),
              [](const DiscoveredFile& a, const DiscoveredFile& b)
              { return a.display < b.display; });

    return out;
}

} // namespace echotrace::fs
