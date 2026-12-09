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
    if (id.empty()) return false;
    return id.find_first_of("/\\:") == std::string::npos &&
           id != "." && id != "..";
}
} // namespace

size_t LayoutRegistry::scan(const std::string& directory)
{
    m_layouts.clear();

    // Whole scan is exception-safe: a bad entry is skipped, never fatal.
    try {
        std::error_code ec;
        const fs::path dirPath = pathFromUtf8(directory);
        if (!fs::exists(dirPath, ec) || !fs::is_directory(dirPath, ec))
            return 0;

        // Collect entries deterministically by filename first so duplicate
        // meta.id disambiguation is stable across filesystems.
        std::vector<fs::path> jsonFiles;
        for (const auto& entry : fs::directory_iterator(dirPath, ec)) {
            if (ec) break;
            std::error_code fec;
            if (!entry.is_regular_file(fec) || fec) continue;
            const fs::path& p = entry.path();
            if (!ascii::iequals(pathToUtf8(p.extension()), ".json")) continue;
            jsonFiles.push_back(p);
        }
        std::sort(jsonFiles.begin(), jsonFiles.end());

        std::unordered_set<std::string> usedIds;
        std::unordered_set<std::string> usedNames;

        for (const fs::path& p : jsonFiles) {
            const std::string stem = pathToUtf8(p.stem());
            if (!safeId(stem))
                continue; // reject filenames that could escape the directory

            LayoutInfo info;
            info.path = pathToUtf8(p);
            info.id   = stem;
            info.name = stem;

            ParseResult pr = LayoutParser::parseFile(info.path);
            if (pr.ok()) {
                const auto& meta = pr.layout->meta();
                if (!meta.id.empty() && safeId(meta.id)) info.id = meta.id;
                if (!meta.name.empty())                  info.name = meta.name;
                ValidationReport vr = LayoutValidator::validate(*pr.layout);
                info.valid = vr.ok();
            } else {
                info.valid = false;
            }

            // Guarantee unique selectable layout IDs even if a user copied a
            // layout file via Save As without changing meta.id inside the JSON.
            if (usedIds.find(info.id) != usedIds.end()) {
                info.id = stem;
                int suffix = 2;
                while (usedIds.find(info.id) != usedIds.end())
                    info.id = stem + "_" + std::to_string(suffix++);
            }
            usedIds.insert(info.id);

            if (usedNames.find(info.name) != usedNames.end())
                info.name += " [" + stem + "]";
            usedNames.insert(info.name);

            m_layouts.push_back(std::move(info));
        }
    } catch (const std::exception&) {
        // Filesystem race / encoding issue: keep whatever we gathered.
    }

    std::sort(m_layouts.begin(), m_layouts.end(),
              [](const LayoutInfo& a, const LayoutInfo& b) { return a.name < b.name; });
    return m_layouts.size();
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
