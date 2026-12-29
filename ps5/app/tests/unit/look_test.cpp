// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/save_file.hpp"
#include "orbit/themes/geode/look.hpp"
#include <filesystem>
#include <gtest/gtest.h>
#include <unistd.h>

namespace orbit
{
using namespace geode;
TEST(Appearance, PreferencesSurviveRelaunchInTitleWritableStorage)
{
    char temporary[] = "/tmp/orbit-appearance-XXXXXX";
    ASSERT_NE(mkdtemp(temporary), nullptr);
    const std::filesystem::path directory(temporary);
    const auto preferences = directory / "appearance.json";
    look::load(preferences.string());
    auto prefs = look::prefs();
    prefs.reduced_motion = true;
    prefs.art_behind = true;
    look::set(prefs);
    look::load(preferences.string());
    EXPECT_TRUE(look::prefs().reduced_motion);
    EXPECT_TRUE(look::prefs().art_behind);
    look::load("");
    std::filesystem::remove_all(directory);
}

TEST(Appearance, SavingPreferencesPreservesTheInstalledPackageRecord)
{
    char temporary[] = "/tmp/orbit-appearance-XXXXXX";
    ASSERT_NE(mkdtemp(temporary), nullptr);
    const std::filesystem::path directory(temporary);
    const auto record = directory / "tv-app.json";
    const std::string original = "{\"version\":\"1.2.0\",\"size\":1234,\"sha256\":\"installed\"}";
    ASSERT_TRUE(hui::save::write_atomic(record.string(), original).empty());
    const auto preferences = directory / std::filesystem::path(look::kPrefsPath).filename();
    look::load(preferences.string());
    auto prefs = look::prefs();
    prefs.reduced_motion = true;
    look::set(prefs);
    look::load(preferences.string());
    EXPECT_TRUE(look::prefs().reduced_motion);
    std::string actual;
    ASSERT_TRUE(hui::save::read_file(record.string(), &actual, 4096));
    EXPECT_EQ(actual, original);
    look::load("");
    std::filesystem::remove_all(directory);
}

TEST(Appearance, TheChosenLanguageIsKeptWithTheOtherPreferences)
{
    char temporary[] = "/tmp/orbit-language-XXXXXX";
    ASSERT_NE(mkdtemp(temporary), nullptr);
    const std::filesystem::path directory(temporary);
    const auto preferences = directory / "appearance.json";
    look::load(preferences.string());
    EXPECT_EQ(look::prefs().language, ""); // follows the console
    auto prefs = look::prefs();
    prefs.language = "pt-BR";
    look::set(prefs);
    look::load(preferences.string());
    EXPECT_EQ(look::prefs().language, "pt-BR");
    // A code this build doesn't ship follows the console again.
    ASSERT_TRUE(hui::save::write_atomic(preferences.string(), "{\"language\":\"ja\"}").empty());
    look::load(preferences.string());
    EXPECT_EQ(look::prefs().language, "");
    look::load("");
    std::filesystem::remove_all(directory);
}

} // namespace orbit
