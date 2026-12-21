#include "LayoutRegistry.hpp"
#include "LayoutParser.hpp"
#include "LayoutValidator.hpp"
#include "PathUtf8.hpp"
#include "Ascii.hpp"

#include <filesystem>
#include <unordered_set>
#include <algorithm>

namespace fs = std::filesystem;

namespace core {

namespace {
// A layout id must be a plain file stem: non-empty and free of path separators
// or drive markers, so it can never be used to reach outside the layouts dir.
bool safeId(const std::string& id)
{
    if (id.empty() || ascii::trim(id) != id) return false;
    for (unsigned char c : id)
        if (c < 0x20 || c == 0x7F) return false;
    return id.find_first_of("/\\:") == std::string::npos &&
           id != "." && id != "..";
}
} // namespace

size_t LayoutRegistry::scan(const std::string& directory)
{
    // An explicit scan can target a new directory. Never expose the previous
    // directory's entries when that request fails.
    if (!refresh(directory, true)) {
        m_files.clear();
        m_layouts.clear();
    }
    return m_layouts.size();
}

std::optional<LayoutStamp> LayoutRegistry::stamp(const std::string& path) const
{
    const auto it = m_files.find(path);
    if (it == m_files.end()) return std::nullopt;
    return it->second;
}

bool LayoutRegistry::refresh(const std::string& directory, bool force)
{
    try {
        // File saves can change both timestamps at once. Compare the files
        // themselves, even when the directory timestamp hasn't changed.
        std::map<std::string, LayoutStamp> files;
        std::error_code ec;
        fs::directory_iterator it(pathFromUtf8(directory), ec), end;
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        for (; !ec && it != end; it.increment(ec)) {
            const auto& p = it->path();
            if (!ascii::iequals(pathToUtf8(p.extension()), ".json")) continue;
            if (!it->is_regular_file(ec)) {
                if (ec == std::errc::no_such_file_or_directory) ec.clear();
                if (ec) return false;
                continue;
            }
            const auto time = it->last_write_time(ec);
            if (ec) return false;
            const auto size = it->file_size(ec);
            if (ec) return false;
            files.emplace(pathToUtf8(p), LayoutStamp{time, size});
        }
        if (ec || (!force && files == m_files)) return false;

        std::vector<LayoutInfo> layouts;
        std::unordered_set<std::string> canonicalIds;
        for (const auto& [path, stamp] : files) {
            (void)stamp;
            const auto stem = pathToUtf8(pathFromUtf8(path).stem());
            if (!safeId(stem)) continue;
            LayoutInfo info{stem, stem, path, false};
            ParseResult pr = LayoutParser::parseFile(path);
            if (pr.ok()) {
                const auto& meta = pr.layout->meta();
                if (safeId(meta.id)) info.id = meta.id;
                if (!meta.name.empty() && meta.name != "unnamed") info.name = meta.name;
                info.valid = LayoutValidator::validate(*pr.layout).ok();
            }
            if (info.id == stem) canonicalIds.insert(stem);
            layouts.push_back(std::move(info));
        }

        std::unordered_set<std::string> usedIds;
        std::unordered_set<std::string> usedNames;

        for (auto& info : layouts) {
            const auto stem = pathToUtf8(pathFromUtf8(info.path).stem());
            // A copy that sorts first must not take the original file's ID.
            const auto taken = [&](const std::string& id) {
                return usedIds.contains(id) || (id != stem && canonicalIds.contains(id));
            };
            if (taken(info.id)) {
                info.id = stem;
                int suffix = 2;
                while (taken(info.id))
                    info.id = stem + "_" + std::to_string(suffix++);
            }
            usedIds.insert(info.id);

            if (!usedNames.insert(info.name).second) {
                info.name += " [" + stem + "]";
                while (!usedNames.insert(info.name).second) info.name += "*";
            }
        }
        std::sort(layouts.begin(), layouts.end(),
                  [](const LayoutInfo& a, const LayoutInfo& b) { return a.name < b.name; });
        m_files.swap(files);
        m_layouts.swap(layouts);
        return true;
    } catch (const std::exception&) {
        // Don't treat a filesystem race or encoding error as a deletion.
        return false;
    }
}

const LayoutInfo* LayoutRegistry::find(const std::string& id) const
{
    for (const auto& l : m_layouts)
        if (l.id == id) return &l;
    return nullptr;
}

LayoutRegistry::LoadOutcome LayoutRegistry::load(const std::string& id) const
{
    LoadOutcome out;
    const LayoutInfo* info = find(id);
    if (!info) {
        out.errors.push_back("no layout with id '" + id + "'");
        return out;
    }

    ParseResult pr = LayoutParser::parseFile(info->path);
    out.errors   = pr.errors;
    out.warnings = pr.warnings;
    if (!pr.ok())
        return out;

    ValidationReport vr = LayoutValidator::validate(*pr.layout);
    for (auto& w : vr.warnings) out.warnings.push_back(w);
    for (auto& e : vr.errors)   out.errors.push_back(e);
    if (!vr.ok())
        return out; // leave layout unset: validation errors are fatal

    out.layout = std::move(*pr.layout);
    return out;
}

} // namespace core
