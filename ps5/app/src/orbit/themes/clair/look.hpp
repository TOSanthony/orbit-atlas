// Géode TV app - How the app looks and moves, kept on this console.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Géode has one look. What can be chosen is the motion, the art behind the menus and the
// language. The choice is saved on this console only (a small file in the title's writable
// storage); it never reaches the service.

#pragma once

#include <string>

namespace orbit::clair::look
{
// Native titles cannot write the service's /data directory. /download0 is
// the title's persistent writable mount, also used by its runtime logs.
inline constexpr const char *kPrefsPath = "/download0/orbit-store/appearance.json";
inline constexpr const char *kBrowsePrefsPath = "/download0/orbit-store/browse-filters.json";

struct Prefs
{
    bool reduced_motion = false;
    bool art_behind = true; // the last game's art behind menus
    // Géode's own flat background (Home/Explorer/Search/a game's page, not the
    // older screens' sky): the usual dark grey, or a deeper black — the hero's
    // fade-to-background follows it too.
    bool geode_dark = false;
    // The ambient glow background (volumetric light + drifting golden bokeh) instead of
    // the flat geode_dark/grey colour; geode_dark still remembers which flat colour to
    // fall back to if the owner switches the glow back off.
    bool geode_glow = false;
    // Which of the glow's 6 reference colour themes is active (RaysTheme in
    // backdrop_spec.hpp: 0 Ardoise, 1 Noir sombre, 2 Bleu nuit, 3 Émeraude,
    // 4 Violet, 5 Bordeaux); meaningless while geode_glow is false.
    int geode_glow_theme = 0;
    bool show_hints = true; // the controller button hints, bottom-right on every page
    std::string language;   // a code from i18n::languages(), or empty to follow the console
};

// Reads the saved choice; an empty path keeps everything in memory (previews, tests).
void load(const std::string &path);
const Prefs &prefs();
// Changes a setting and saves it.
void set(const Prefs &next);

// The console's time zone and summer time, in minutes from UTC (the C library has no localtime_r).
void set_utc_offset(int minutes);

int utc_offset();

} // namespace orbit::clair::look
