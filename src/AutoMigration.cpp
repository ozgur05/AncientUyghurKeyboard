#include "AutoMigration.h"
#include "Logger.h"
#include "win/WinPaths.h"
#include "core/Migration.hpp"
#include "core/LayoutParser.hpp"
#include "core/PathUtf8.hpp"
#include "core/Ascii.hpp"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace {
// Extract meta.version from a layout JSON file. Returns 0 on failure.
int LayoutMetaVersion(const fs::path& path)
{
    std::error_code ec;
    if (!fs::exists(path, ec)) return 0;
    auto result = core::LayoutParser::parseFile(core::pathToUtf8(path));
    if (result.layout.has_value())
        return result.layout->meta().version;
    return 0;
}

// Collect the ".json" stems in a directory (layout ids). Missing dir -> empty.
std::vector<std::string> LayoutIdsIn(const std::wstring& dir)
{
    std::vector<std::string> ids;
    std::error_code ec;
    if (!fs::is_directory(fs::path(dir), ec)) return ids;
    for (const auto& e : fs::directory_iterator(fs::path(dir), ec)) {
        if (ec) break;
        std::error_code fec;
        if (e.is_regular_file(fec) && !fec &&
            core::ascii::iequals(core::pathToUtf8(e.path().extension()), ".json")) {
            ids.push_back(core::pathToUtf8(e.path().stem()));
        }
    }
    return ids;
}
} // namespace

int AutoMigration::EnsureDirectories(const Paths& paths)
{
    int created = 0;
    std::error_code ec;
    for (const std::wstring* d : { &paths.dataRoot, &paths.userLayoutsDir }) {
        if (d->empty()) continue;
        if (!fs::exists(fs::path(*d), ec)) {
            if (fs::create_directories(fs::path(*d), ec)) {
                ++created;
                Logger::Instance().Info(L"Created directory: " + *d);
            } else {
                Logger::Instance().Error(L"Failed to create directory: " + *d);
            }
        }
    }
    return created;
}

int AutoMigration::SeedLayouts(const Paths& paths)
{
    // Nothing to copy when the bundled dir is the user dir (portable mode).
    std::error_code ec;
    if (fs::path(paths.bundledLayoutsDir) == fs::path(paths.userLayoutsDir))
        return 0;
    if (!fs::is_directory(fs::path(paths.bundledLayoutsDir), ec))
        return 0;

    auto bundled  = LayoutIdsIn(paths.bundledLayoutsDir);
    auto existing = LayoutIdsIn(paths.userLayoutsDir);

    // --- Phase 1: seed layouts that don't exist at all ---
    auto toCopy = core::Migration::planLayoutSeed(bundled, existing);
    int actions = 0;
    for (const auto& id : toCopy) {
        fs::path src = fs::path(paths.bundledLayoutsDir) / core::pathFromUtf8(id + ".json");
        fs::path dst = fs::path(paths.userLayoutsDir)    / core::pathFromUtf8(id + ".json");
        if (fs::copy_file(src, dst, fs::copy_options::skip_existing, ec)) {
            ++actions;
            Logger::Instance().Info(L"Seeded layout: " + win::Utf8ToWide(id));
        } else if (ec) {
            Logger::Instance().Warn(L"Could not seed layout: " + win::Utf8ToWide(id));
            ec.clear();
        }
    }

    // --- Phase 2: upgrade existing layouts whose bundled version is newer ---
    std::map<std::string, int> bundledVersions, userVersions;
    for (const auto& id : bundled) {
        fs::path src = fs::path(paths.bundledLayoutsDir) / core::pathFromUtf8(id + ".json");
        bundledVersions[id] = LayoutMetaVersion(src);
    }
    for (const auto& id : existing) {
        fs::path dst = fs::path(paths.userLayoutsDir) / core::pathFromUtf8(id + ".json");
        userVersions[id] = LayoutMetaVersion(dst);
    }
    auto toUpgrade = core::Migration::planLayoutUpgrade(bundledVersions, userVersions);
    for (const auto& id : toUpgrade) {
        fs::path src = fs::path(paths.bundledLayoutsDir) / core::pathFromUtf8(id + ".json");
        fs::path dst = fs::path(paths.userLayoutsDir)    / core::pathFromUtf8(id + ".json");
        fs::path bak = fs::path(paths.userLayoutsDir)    / core::pathFromUtf8(id + ".json.bak");
        // Back up the old user file, then overwrite with the newer bundled one.
        if (!fs::copy_file(dst, bak, fs::copy_options::overwrite_existing, ec) && ec)
            Logger::Instance().Warn(L"Could not back up layout: " + win::Utf8ToWide(id));
        ec.clear();
        if (fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec)) {
            ++actions;
            Logger::Instance().Info(L"Upgraded layout (backed up .bak): " + win::Utf8ToWide(id));
        } else if (ec) {
            Logger::Instance().Warn(L"Could not upgrade layout: " + win::Utf8ToWide(id));
            ec.clear();
        }
    }

    return actions;
}

int AutoMigration::MigrateConfigFile(const core::InstallationStatus& status,
                                     const Paths& paths)
{
    // Only rewrite when there is an existing config to migrate. A fresh install
    // has no config yet; Config will write defaults on first save.
    std::error_code ec;
    if (!fs::exists(fs::path(paths.configPath), ec))
        return 0;

    // Read existing config.ini into a key=value map (comments/sections ignored).
    core::ConfigMap existing;
    {
        std::ifstream in(fs::path(paths.configPath), std::ios::binary);
        if (!in.is_open()) return 0;
        std::string line;
        bool firstLine = true;
        while (std::getline(in, line)) {
            if (firstLine) {
                firstLine = false;
                if (line.size() >= 3 &&
                    static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB &&
                    static_cast<unsigned char>(line[2]) == 0xBF) {
                    line.erase(0, 3);
                }
            }
            std::string s = core::ascii::trim(line);
            if (s.empty() || s[0] == '#' || s[0] == ';' || s[0] == '[') continue;
            auto eq = s.find('=');
            if (eq == std::string::npos) continue;
            std::string key = core::ascii::trim(s.substr(0, eq));
            if (!key.empty())
                existing[key] = core::ascii::trim(s.substr(eq + 1));
        }
    }

    core::Version from = status.previous.value_or(core::Version{});
    core::ConfigMap migrated = core::Migration::migrateConfig(existing, from, status.current);
    if (migrated == existing)
        return 0; // nothing changed — leave the file untouched

    const std::wstring tmp = paths.configPath + L".tmp";
    {
        std::ofstream out(fs::path(tmp), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            Logger::Instance().Error(L"Config migration: cannot write config.ini.tmp");
            return 0;
        }
        out << "# AncientUyghurKeyboard configuration (migrated)\n";
        for (const auto& [k, v] : migrated)
            out << k << "=" << v << "\n";
        out.flush();
        if (!out.good()) {
            out.close();
            DeleteFileW(tmp.c_str());
            Logger::Instance().Error(L"Config migration: I/O error flushing config.ini.tmp");
            return 0;
        }
    }
    if (!MoveFileExW(tmp.c_str(), paths.configPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        Logger::Instance().Error(L"Config migration: atomic replace failed");
        return 0;
    }

    Logger::Instance().Info(L"Migrated config.ini to current schema");
    return 1;
}

int AutoMigration::Run(const core::InstallationStatus& status, const Paths& paths)
{
    if (status.kind == core::LaunchKind::Downgrade)
        return 0; // downgrades are intentionally left untouched

    int actions = 0;
    actions += EnsureDirectories(paths);
    actions += SeedLayouts(paths);
    if (status.needsMigration())
        actions += MigrateConfigFile(status, paths);
    return actions;
}
