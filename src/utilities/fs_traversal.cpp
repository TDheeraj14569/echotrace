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

void walk(const stdfs::path& current,
          const stdfs::path& base,
          const DiscoveryOptions& options,
          std::unordered_set<std::string>& visited_dirs,
          std::unordered_set<std::string>& active_ancestors,
          std::size_t& ignored_dir_count,
          std::vector<DiscoveredFile>& out)
{
    std::error_code ec;
    const auto canon_dir = stdfs::canonical(current, ec);
    const std::string dir_key = ec ? current.lexically_normal().string() : canon_dir.string();

    if (active_ancestors.count(dir_key) > 0)
    {
        if (options.warnings)
        {
            options.warnings->push_back("skipped cyclic directory symlink '" +
                                        text::normalize_slashes(current.string()) + "'");
        }
        return;
    }

    if (!visited_dirs.insert(dir_key).second)
    {
        if (options.warnings)
        {
            options.warnings->push_back("skipped duplicate directory symlink '" +
                                        text::normalize_slashes(current.string()) + "'");
        }
        return;
    }

    active_ancestors.insert(dir_key);
    struct ActiveGuard
    {
        std::unordered_set<std::string>& set;
        std::string key;
        ~ActiveGuard() { set.erase(key); }
    } active_guard{active_ancestors, dir_key};

    std::error_code dir_ec;
    auto it = stdfs::directory_iterator(current, dir_ec);
    if (dir_ec)
    {
        if (current == base)
        {
            throw std::runtime_error("directory traversal failed under '" + current.string() +
                                     "': " + dir_ec.message());
        }
        if (options.warnings)
        {
            options.warnings->push_back("skipped unreadable subdirectory '" +
                                        text::normalize_slashes(current.string()) +
                                        "': " + dir_ec.message());
        }
        return;
    }

    for (; !dir_ec && it != stdfs::directory_iterator(); it.increment(dir_ec))
    {
        const auto& entry = *it;
        const auto name = entry.path().filename().string();

        std::error_code entry_ec;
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
                ++ignored_dir_count;
                continue;
            }
            walk(entry.path(), base, options, visited_dirs, active_ancestors, ignored_dir_count, out);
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
            out.push_back(std::move(file));
        }
    }

    if (dir_ec)
    {
        if (current == base)
        {
            throw std::runtime_error("directory traversal failed under '" + current.string() +
                                     "': " + dir_ec.message());
        }
        if (options.warnings)
        {
            options.warnings->push_back("partial directory read in '" +
                                        text::normalize_slashes(current.string()) +
                                        "': " + dir_ec.message());
        }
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
    const std::string lower = text::to_lower(dir_name);
    if (lower == "build" || lower == "out" || lower == "bin" ||
        lower == "dist" || lower == "node_modules" ||
        lower == "__pycache__" || lower == "target" || lower == "venv")
    {
        return true;
    }
    if (lower.size() >= 11 && lower.compare(0, 11, "cmake-build") == 0)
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
        std::unordered_set<std::string> active_ancestors;
        std::size_t ignored_dir_count = 0;
        walk(root_path, root_path, options, visited_dirs, active_ancestors, ignored_dir_count, out);
        if (options.warnings && ignored_dir_count > 0)
        {
            options.warnings->push_back(
                "ignored " + std::to_string(ignored_dir_count) +
                " build/dependency/hidden directory(ies) (e.g. build, node_modules, .git)");
        }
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
