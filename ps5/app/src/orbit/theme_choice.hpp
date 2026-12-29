// Orbit Store TV app - Which theme's screens main.cpp builds (Géode or Clair).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The owner's pick in Settings > Appearance. Applied the next time the app
// starts (main.cpp reads it once, before building the App), the same way a
// console-wide setting usually is here; nothing re-creates the App mid-run.
#pragma once

#include <string>

namespace orbit::theme_choice
{

// The themes a build can offer. Keep in the order shown in Settings.
struct Entry
{
    const char *id;   // stored on disk, never translated
    const char *name; // English, passed through tr()
};

std::size_t count();
const Entry &entry(std::size_t index);
// Index of an id, 0 ("geode") when unknown.
std::size_t find(const std::string &id);
// The choice currently in effect (what load()/save() last set), for drawing
// code that just needs to show it without re-reading the file every frame.
std::size_t selected();

// Where the choice is kept: $ORBIT_THEME_FILE, else /download0/orbit-store/theme.cfg.
std::string path();
// The saved theme's index (0, "geode", when nothing is saved or the file is unreadable).
std::size_t load();
// Saves a choice; false when the file cannot be written.
bool save(std::size_t index);

} // namespace orbit::theme_choice
