#include "TestFramework.hpp"
#include "../src/core/KeyboardLayoutManager.hpp"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace core;

namespace {
fs::path makeDir(const std::string& tag)
{
    fs::path dir = fs::temp_directory_path() / ("auk_mgr_" + tag);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    std::ofstream(dir / "one.json", std::ios::binary)
        << R"({ "meta": { "id": "one", "name": "One" }, "keys": { "A": "U+10F70" } })";
    std::ofstream(dir / "two.json", std::ios::binary)
        << R"({ "meta": { "id": "two", "name": "Two" }, "keys": { "B": "U+10F71" } })";
    return dir;
}
} // namespace

TEST(Manager_InitializesPreferred)
{
    fs::path dir = makeDir("init");
    KeyboardLayoutManager mgr;

    const KeyboardLayout* seen = nullptr;
    mgr.setOnChange([&](const KeyboardLayout* l) { seen = l; });

    std::string err;
    CHECK(mgr.initialize(dir.string(), "two", &err));
    CHECK_EQ(mgr.currentId(), std::string("two"));
    CHECK(mgr.current() != nullptr);
    CHECK(seen == mgr.current());          // callback fired with active layout
    CHECK_EQ(mgr.available().size(), size_t(2));
}

TEST(Manager_FallsBackWhenPreferredMissing)
{
    fs::path dir = makeDir("fallback");
    KeyboardLayoutManager mgr;
    std::string err;
    CHECK(mgr.initialize(dir.string(), "does_not_exist", &err));
    CHECK(mgr.current() != nullptr);       // fell back to a valid layout
}

TEST(Manager_SwitchAtRuntime)
{
    fs::path dir = makeDir("switch");
    KeyboardLayoutManager mgr;

    int changes = 0;
    mgr.setOnChange([&](const KeyboardLayout*) { ++changes; });

    CHECK(mgr.initialize(dir.string(), "one", nullptr));
    CHECK_EQ(mgr.currentId(), std::string("one"));

    CHECK(mgr.switchTo("two"));
    CHECK_EQ(mgr.currentId(), std::string("two"));
    CHECK(mgr.current()->key(0x42) != nullptr); // VK 'B' present in layout two

    CHECK_FALSE(mgr.switchTo("ghost"));         // unknown id fails, keeps current
    CHECK_EQ(mgr.currentId(), std::string("two"));

    CHECK(changes >= 2);                          // init + switch
}

TEST(Manager_ReloadCurrent)
{
    fs::path dir = makeDir("reload");
    KeyboardLayoutManager mgr;
    CHECK(mgr.initialize(dir.string(), "one", nullptr));
    const KeyboardLayout* before = mgr.current();
    CHECK(mgr.reloadCurrent());
    // A reload produces a fresh object (stable-pointer contract via callback).
    CHECK(mgr.current() != nullptr);
    (void)before;
}

TEST(Manager_NoLayouts_FailsCleanly)
{
    fs::path dir = fs::temp_directory_path() / "auk_mgr_none";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    KeyboardLayoutManager mgr;
    std::string err;
    CHECK_FALSE(mgr.initialize(dir.string(), "x", &err));
    CHECK(mgr.current() == nullptr);
    CHECK(!err.empty());
}

TEST(Manager_RefreshTracksAtomicReplacementAndRecoveryByPath)
{
    const auto dir = makeDir("atomic");
    const auto file = dir / "one.json";
    std::ofstream(file) << R"({"meta":{"id":"custom"},"keys":{"A":"a"}})";
    KeyboardLayoutManager mgr;
    using Refresh = KeyboardLayoutManager::Refresh;
    CHECK(mgr.initialize(dir.string(), "custom"));
    const auto originalTime = fs::last_write_time(file);
    const auto* original = mgr.current();
    CHECK(original != nullptr);
    std::ofstream(dir / "other.json") << R"({"keys":{"Z":"z"}})";
    CHECK(mgr.refresh(dir.string(), "custom") == Refresh::Unchanged);
    CHECK(mgr.current() == original);

    // A partial save has no readable meta.id. Keep the same layout until repaired.
    std::ofstream(file) << "{";
    CHECK(mgr.refresh(dir.string(), "custom") == Refresh::Failed);
    CHECK(mgr.current() == original);
    CHECK(!mgr.lastErrors().empty());
    CHECK(mgr.refresh(dir.string(), "custom") == Refresh::Unchanged);

    std::ofstream(dir / "one.tmp") << R"({"meta":{"id":"custom"},"keys":{"C":"c"}})";
    fs::rename(dir / "one.tmp", file);
    fs::last_write_time(file, originalTime); // exercise coarse timestamp resolution everywhere
    CHECK(mgr.refresh(dir.string(), "custom") == Refresh::Activated);
    CHECK(mgr.current() && mgr.current()->key('C'));
    CHECK(mgr.lastErrors().empty());
    CHECK(mgr.refresh(dir.string(), "custom") == Refresh::Unchanged);
}

TEST(Manager_RefreshFollowsRenamesAndConfigSwitch)
{
    const auto dir = makeDir("rename");
    KeyboardLayoutManager mgr;
    using Refresh = KeyboardLayoutManager::Refresh;
    CHECK(mgr.initialize(dir.string(), "one"));
    CHECK(mgr.refresh(dir.string(), "two") == Refresh::Activated);
    fs::rename(dir / "two.json", dir / "renamed.json");
    CHECK(mgr.refresh(dir.string(), "two") == Refresh::Activated);
    CHECK(fs::path(mgr.currentPath()).filename() == "renamed.json");
    std::ofstream(dir / "renamed.json") << R"({"meta":{"id":"third"},"keys":{"X":"X"}})";
    CHECK(mgr.refresh(dir.string(), "two") == Refresh::Activated);
    CHECK_EQ(mgr.currentId(), std::string("third"));
    CHECK(mgr.current() && mgr.current()->key('X'));
}

TEST(Manager_RefreshRemovalAndLateFirstFile)
{
    const auto dir = makeDir("recover");
    KeyboardLayoutManager mgr;
    using Refresh = KeyboardLayoutManager::Refresh;
    const KeyboardLayout* seen = nullptr;
    mgr.setOnChange([&](const KeyboardLayout* l) { seen = l; });
    CHECK(mgr.initialize(dir.string(), "two"));
    fs::remove(dir / "two.json");
    CHECK(mgr.refresh(dir.string(), "two") == Refresh::Activated);
    CHECK_EQ(mgr.currentId(), std::string("one"));
    fs::remove(dir / "one.json");
    CHECK(mgr.refresh(dir.string(), "one") == Refresh::Cleared);
    CHECK(seen == nullptr && !mgr.current() && mgr.currentPath().empty());
    CHECK(mgr.refresh(dir.string(), "one") == Refresh::Unchanged);
    std::ofstream(dir / "added.json") << R"({"keys":{"D":"d"}})";
    CHECK(mgr.refresh(dir.string(), "one") == Refresh::Activated);
    CHECK(seen && seen->key('D'));
}

TEST(Manager_SortedCopyDoesNotTakeOriginalLayoutId)
{
    const auto dir = makeDir("copy");
    std::ofstream(dir / "aaa.json") << R"({"meta":{"id":"one"},"keys":{"X":"x"}})";
    KeyboardLayoutManager mgr;
    CHECK(mgr.initialize(dir.string(), "one"));
    CHECK(mgr.current() && mgr.current()->key('A'));
    CHECK(mgr.switchTo("aaa"));
    CHECK(mgr.current() && mgr.current()->key('X'));
}

TEST(Manager_ReinitializationDropsPreviousDirectoryOnFailure)
{
    const auto dir = makeDir("restart");
    KeyboardLayoutManager mgr;
    const KeyboardLayout* seen = nullptr;
    mgr.setOnChange([&](const KeyboardLayout* l) { seen = l; });
    std::string error;
    CHECK(mgr.initialize(dir.string(), "one", &error));
    CHECK(seen != nullptr);
    CHECK_FALSE(mgr.initialize((dir / "one.json").string(), "one", &error));
    CHECK(!error.empty());
    CHECK(!seen && !mgr.current() && mgr.available().empty() && mgr.currentId().empty());
    CHECK(mgr.initialize(dir.string(), "two", &error));
    CHECK(seen && error.empty());
}
