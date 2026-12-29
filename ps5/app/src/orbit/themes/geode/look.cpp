// Géode TV app - How the app looks and moves, kept on this console.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/geode/look.hpp"

#include "core/save_file.hpp"
#include "orbit/i18n.hpp"
#include "orbit/json.hpp"

#include <algorithm>
#include <cstdio>

namespace orbit::geode::look
{

namespace
{

struct State
{
    Prefs prefs;
    std::string path;
    int utc_offset = 0; // minutes, for the time of day
};

State &state()
{
    static State instance;
    return instance;
}

void save()
{
    const State &s = state();
    if (s.path.empty())
        return;
    const Prefs &p = s.prefs;
    std::string text = "{\"atlasSeen\":true,\"motion\":";
    text += json::quote(p.reduced_motion ? "reduced" : "full");
    text += ",\"artBehind\":";
    text += p.art_behind ? "true" : "false";
    text += ",\"geodeDark\":";
    text += p.geode_dark ? "true" : "false";
    text += ",\"geodeGlow\":";
    text += p.geode_glow ? "true" : "false";
    text += ",\"geodeGlowTheme\":";
    text += std::to_string(p.geode_glow_theme);
    text += ",\"showHints\":";
    text += p.show_hints ? "true" : "false";
    text += ",\"language\":";
    text += json::quote(p.language);
    text += "}\n";
    // A failed save keeps the choice for this session and leaves a diagnostic.
    const std::size_t slash = s.path.rfind('/');
    if (slash != std::string::npos && slash > 0)
        (void)hui::save::ensure_directory(s.path.substr(0, slash));
    const std::string error = hui::save::write_atomic(s.path, text);
    if (!error.empty())
        std::fprintf(stderr, "[ORBIT] appearance save failed: %s\n", error.c_str());
}

} // namespace

void load(const std::string &path)
{
    State &s = state();
    s.path = path;
    s.prefs = {};
    std::string text;
    if (path.empty() || !hui::save::read_file(path, &text, 16u << 10))
        return;
    json::Value doc;
    if (!json::parse(text, &doc) || !doc.is_object())
        return;
    s.prefs.reduced_motion = doc.text("motion") == "reduced";
    s.prefs.art_behind = doc.flag("artBehind", true);
    s.prefs.geode_dark = doc.flag("geodeDark", false);
    s.prefs.geode_glow = doc.flag("geodeGlow", false);
    s.prefs.geode_glow_theme = std::clamp(static_cast<int>(doc.number("geodeGlowTheme", 0.0)), 0, 5);
    s.prefs.show_hints = doc.flag("showHints", true);
    if (i18n::supported(doc.text("language")))
        s.prefs.language = doc.text("language");
}

const Prefs &prefs()
{
    return state().prefs;
}

void set(const Prefs &next)
{
    state().prefs = next;
    save();
}

void set_utc_offset(int minutes)
{
    state().utc_offset = minutes;
}

int utc_offset()
{
    return state().utc_offset;
}

} // namespace orbit::geode::look
