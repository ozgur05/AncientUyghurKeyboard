#include "TestFramework.hpp"
#include "AutoMigration.h"
#include "Config.h"

#include <windows.h>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace {
struct TestFolder
{
    fs::path root =
        fs::temp_directory_path() / ("auk_files_" + std::to_string(GetCurrentProcessId()));
    TestFolder()
    {
        if (!fs::create_directory(root)) throw std::runtime_error("Cannot create test folder");
    }
    ~TestFolder()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

std::string read(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
} // namespace

TEST(Migration_RequiresBackupAndPreservesBrokenUserLayout)
{
    TestFolder folder;
    const auto user = folder.root / "user";
    const auto bundle = folder.root / "bundle";
    fs::create_directory(user);
    fs::create_directory(bundle);
    const AutoMigration::Paths paths{folder.root.wstring(), user.wstring(), bundle.wstring(), {}};
    const auto dest = user / "keyboard.json";
    const auto backup = user / "keyboard.json.bak";
    const std::string original = R"({"meta":{"version":1},"keys":{"A":"a"}})";
    const std::string current = R"({"meta":{"version":2},"keys":{"B":"b"}})";
    std::ofstream(bundle / "keyboard.json") << current;
    std::ofstream(dest) << "{";
    CHECK_EQ(AutoMigration::SeedLayouts(paths), 0);
    CHECK_EQ(read(dest), std::string("{"));
    const std::string unknown = R"({"meta":{"version":"future"},"keys":{"A":"a"}})";
    std::ofstream(dest) << unknown;
    CHECK_EQ(AutoMigration::SeedLayouts(paths), 0);
    CHECK_EQ(read(dest), unknown);
    std::ofstream(dest) << original;
    fs::create_directory(backup);
    CHECK_EQ(AutoMigration::SeedLayouts(paths), 0);
    CHECK_EQ(read(dest), original);
    fs::remove(backup);
    CHECK_EQ(AutoMigration::SeedLayouts(paths), 1);
    CHECK_EQ(read(backup), original);
    CHECK_EQ(read(dest), current);
    CHECK_EQ(AutoMigration::SeedLayouts(paths), 0);
}

TEST(Config_DowngradeLeavesSettingsUntouched)
{
    TestFolder folder;
    const auto path = folder.root / "config.ini";
    const std::string settings = "enabled=0\nfuture=keep\nlayout=custom\n";
    std::ofstream(path, std::ios::binary) << settings;
    Config config;
    config.SetDataRoot(folder.root.wstring());
    config.Load(true);
    CHECK_FALSE(config.Enabled());
    config.SetEnabled(true);
    config.Save();
    CHECK_EQ(read(path), settings);
    config.Load();
    config.SetEnabled(true);
    config.Save();
    CHECK(read(path).find("enabled=1") != std::string::npos);
    CHECK(read(path).find("future=keep") != std::string::npos);
    std::ofstream(path) << "log_level=warn\n";
    config.Load();
    CHECK_EQ(config.LayoutName(), std::wstring(L"old_uyghur"));
    CHECK(config.Enabled());
}

TEST(Config_HotkeyRequiresOneValidNonModifier)
{
    for (const char* invalid : {"Alt+CapsLock", "Ctrl+0xA1", "Alt+typo+D", "Ctrl+A+B", "Alt++D"})
        CHECK_EQ(HotkeySpec::Parse(invalid).ToString(), std::string("Ctrl+Shift+U"));
    CHECK_EQ(HotkeySpec::Parse("Alt+Shift+E").ToString(), std::string("Alt+Shift+E"));
    CHECK_FALSE(HotkeySpec::Parse("none").enabled);
}
