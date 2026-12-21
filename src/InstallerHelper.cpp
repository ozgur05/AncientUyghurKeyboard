#include "InstallerHelper.h"
#include "VersionManager.h"
#include "AutoMigration.h"
#include "Logger.h"
#include "win/WinPaths.h"

#include <windows.h>
#include <filesystem>

namespace fs = std::filesystem;

std::wstring InstallerHelper::ExeDir()
{
    return win::ModuleDir(nullptr);
}

std::wstring InstallerHelper::AppDataDir()
{
    return win::RoamingAppDataDir(false);
}

bool InstallerHelper::PortableMarkerPresent()
{
    return win::IsPortableForModule(nullptr);
}

InstallerHelper::Result InstallerHelper::Startup()
{
    Result r;
    r.portable = PortableMarkerPresent();

    const std::wstring exeDir  = ExeDir();
    const std::wstring appData = AppDataDir();

    // Resolve the writable data root via the portable-aware core rule.
    const std::string rootUtf8 = core::InstallationDetector::chooseDataRoot(
        r.portable, win::WideToUtf8(exeDir), win::WideToUtf8(appData));
    r.dataRoot   = win::Utf8ToWide(rootUtf8);
    r.layoutsDir = r.dataRoot + L"\\layouts";

    const std::wstring markerPath = r.dataRoot + L"\\installed_version.txt";
    const std::wstring configPath = r.dataRoot + L"\\config.ini";

    // Gather facts for detection.
    std::error_code ec;
    // A fresh portable ZIP already contains its data directory and layouts.
    const bool dataDirExisted = fs::exists(fs::path(r.dataRoot), ec) &&
                                (!r.portable || fs::exists(fs::path(markerPath), ec));
    const bool configExisted  = fs::exists(fs::path(configPath), ec);
    const auto stored         = VersionManager::ReadMarker(markerPath);
    const auto current        = VersionManager::Current();

    r.status = core::InstallationDetector::detect(stored, current,
                                                  configExisted, dataDirExisted);

    // Apply migration (creates data root + layouts, seeds layouts, migrates cfg).
    AutoMigration::Paths p;
    p.dataRoot          = r.dataRoot;
    p.userLayoutsDir    = r.layoutsDir;
    p.bundledLayoutsDir = exeDir + L"\\layouts";
    p.configPath        = configPath;
    const int actions = AutoMigration::Run(r.status, p);

    // Stamp the current version unless this is a downgrade (keep higher marker intact).
    if (r.status.kind != core::LaunchKind::Downgrade)
        VersionManager::WriteMarker(markerPath, current);

    (void)actions; // count is informational; Application logs the outcome
    return r;
}
