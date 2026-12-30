// Orbit Store TV app - The contract every theme's screens implement.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Screens are immediate mode, like the kit: update() owns state and
// animation, draw() is const and only records shapes. A screen never talks to
// the network; it reads the Store's snapshot, asks the ArtCache for images
// and returns an Intent when the app should navigate.
//
// This header holds only what every theme's screens share: Frame, Context,
// Intent and the Screen interface itself. A theme's own concrete screens
// (screens.hpp, under its themes/<name>/ folder) include this header and
// implement Screen; they don't belong here.

#pragma once

#include "orbit/browser_handoff.hpp"
#include "core/input.hpp"
#include "gfx/backdrop_spec.hpp"
#include "gfx/draw_list.hpp"
#include "orbit/art.hpp"
#include "orbit/store.hpp"
#include "orbit/trailer.hpp"
#include "orbit/vitrine_art.hpp"
#include "ui/feedback.hpp"
#include "ui/fonts.hpp"
#include "ui/glyphs.hpp"
#include "ui/theme.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace orbit
{

using hui::Action;
using hui::Direction;
using hui::InputFrame;
using Feedback = hui::ui::Feedback;

// The faces a theme draws text with (SIL Open Font License): the font slots
// every theme must fill in, even though which actual fonts fill them is each
// theme's own choice. (orbit::geode::ui::Type is this same shape, aliased —
// see ui.hpp — so existing "ui::Type" code keeps compiling unchanged.)
struct Type
{
    hui::ui::FontRef light;    // large titles
    hui::ui::FontRef regular;  // body
    hui::ui::FontRef medium;   // tabs, buttons
    hui::ui::FontRef semibold; // headings, labels
    hui::ui::FontRef xlight;
    hui::ui::FontRef tight_light;
    hui::ui::FontRef tight_medium;
    hui::ui::FontRef sora;
    hui::ui::FontRef sora_semibold;
    hui::ui::FontRef cinema;
};

// One frame, back to front: backdrop, scene, [glass capture], overlay.
struct Frame
{
    hui::gfx::BackdropSpec backdrop;
    hui::gfx::DrawList scene;
    hui::gfx::DrawList overlay;
    bool glass = false;
    std::uint32_t glass_texture = 0;

    void reset()
    {
        backdrop = {};
        scene.clear();
        overlay.clear();
        glass = false;
    }
};

// Long-lived services every screen receives.
struct Context
{
    Context(const Type &type_, const hui::ui::Fonts &fonts_, Store &store_, ArtCache &art_)
        : type(type_), fonts(fonts_), store(store_), art(art_)
    {
    }

    const Type &type;
    const hui::ui::Fonts &fonts; // the kit's slots, for glyphs and the keyboard
    Store &store;
    ArtCache &art;
    std::uint32_t mark = 0;        // the planet mark, 128 px
    std::uint32_t loader_mark = 0; // the mark with a faint ring, 256 px
    VitrineArt vitrine;            // Géode Home's Genres/Collections/Éditeur tiles, loaded once at startup
    std::string today;             // YYYY-MM-DD, for Latest releases
    std::string app_version;       // this app's contentVersion
    // Opens the browser version of Orbit; empty where it is not possible.
    std::function<bool()> open_browser;
    // Opens the exact option and destination; the browser still asks to proceed.
    std::function<bool(const BrowserSelection &)> open_download;
    float clock = 0.0f; // seconds since the app opened
    bool sounds_on = true;      // menu sounds; read by the main loop
    int sound_volume = 50;      // menu sound volume, 0-100 percent
    std::size_t appearance = 0; // the chosen background (orbit::appearance preset)
    int system_language = 1;    // the console's language, for the automatic choice
    bool azerty = false;                  // the keyboards use the French letter order (set by the App)
    std::string keyboard_choice = "auto"; // "auto" (AZERTY in French), "qwerty" or "azerty"
    std::string language_choice = "auto"; // what the player chose: "auto" or a catalogue code
    std::string language_dir;   // where the catalogues are
    Trailer *trailer = nullptr; // plays a game's trailer from YouTube in Géode's popup (null in the preview)
};

struct Intent
{
    enum class Kind : std::uint8_t
    {
        none,
        top_bar,      // the focus left the screen upward
        open_game,    // id: a game
        show_job,     // id: a job (Downloads)
        show_tab,     // tab: one of tab::
        open_updates, // tab: 1 the game updates, 2 the DLC (over the Library)
        show_library, // id: a title ID, detail: its Library source key
        close,        // the game page is done
        open_settings, // App settings (Géode's gear tile)
        open_search,   // Géode: L1 from Settings, back to Search
        open_category, // Clair: id the category's display title, detail its match key (see
                       // orbit::clair's CategoryScreen, screens.hpp)
        open_app_page, // Clair: an Applications tile with no catalogue match; id its
                       // display label, detail its 0-based index into the 12 fixed app
                       // tiles (see orbit::clair's AppPageScreen, screens.hpp)
    } kind = Kind::none;
    std::string id;
    std::string detail;
    int tab = 0;
    std::string toast; // a short confirmation the app shows
};

class Screen
{
  public:
    explicit Screen(Context &context) : ctx_(context)
    {
    }
    virtual ~Screen() = default;
    // The focus arrives on the screen (from the top bar, or after a dialog).
    virtual void focus()
    {
    }
    // focused is false while the top bar has the focus: animate only.
    virtual Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) = 0;
    virtual void draw(Frame &frame, bool focused) const = 0;
    // The game whose art fills the background, if any (Discover only, as on the web).
    virtual std::string backdrop_game() const
    {
        return {};
    }
    virtual std::vector<hui::ui::Hint> hints() const
    {
        return {};
    }
    // True while a dialog or keyboard of the screen takes all input.
    virtual bool modal() const
    {
        return false;
    }
    // L1 or R1 (step -1 or 1), offered to the screen first: Cinema's
    // collections. True when the screen used it; else the section changes.
    virtual bool page(int step)
    {
        (void)step;
        return false;
    }
    // Cinema raises the hints above a keyboard sheet.
    virtual bool hints_high() const
    {
        return false;
    }
    // A frosted-glass plate behind the hint row instead of the usual solid
    // black fade (App::draw) — only vitrine Home asks for this so far.
    virtual bool glass_hints() const
    {
        return false;
    }
    // The language changed in App settings: redo any text the screen keeps.
    virtual void retranslate()
    {
    }

  protected:
    Context &ctx_;
};

// Settings' categories (SettingsScreenIface::open): common across themes,
// since they're what the settings hold, not how a theme draws them.
enum class SettingsSection : std::uint8_t
{
    catalogue,
    appearance,
    language,
    sound,
    updates,
    more,
    count,
};

// Role interfaces: beyond the plain Screen contract, App (and the tests and
// preview tool that poke a specific screen's own behaviour) need a few more
// calls on Discover, Browse, the game page and Settings. Each theme's
// concrete screen implements its role's interface so App can hold it without
// knowing which theme is active.

class DiscoverScreenIface : public Screen
{
  public:
    using Screen::Screen;
    // Comes back from the game page to the tile it was opened from.
    virtual void return_to(const std::string &game_id) = 0;
    // The Search section (Crossbar, Cinema, Panorama), led by Discover.
    virtual void open_search() = 0;
};

class BrowseScreenIface : public Screen
{
  public:
    using Screen::Screen;
    virtual void return_to(const std::string &game_id) = 0;
    // The Search section (Crossbar, Cinema, Panorama): Browse led by the query.
    virtual void open_search_section() = 0;
    // Previews and tests: type a search without pressing keys.
    virtual void set_query(const std::string &query) = 0;
    virtual const BrowseFilters &filters() const = 0;
};

class GamePageIface : public Screen
{
  public:
    using Screen::Screen;
    virtual void open(const std::string &game_id) = 0;
    // Opens on About this game (from an Actions menu).
    virtual void show_about() = 0;
    // The section the game was opened from (Crossbar shows it in the bar).
    virtual void set_section(int section) = 0;
    virtual const std::string &game_id() const = 0;
};

class SettingsScreenIface : public Screen
{
  public:
    using Screen::Screen;
    // Opens on a section; content puts the focus inside it at once.
    virtual void open(SettingsSection section, bool content = false) = 0;
    virtual void close() = 0;
    // The My NAS address popup, for the previews.
    virtual void open_nas_address(std::string address) = 0;
    virtual void open_diagnostics() = 0;
    virtual void open_ntfy(std::string server, std::string topic, bool enabled) = 0;
};

// The whole app, one theme's worth: top bar, tabs, the game page, status and
// dialogs. A theme's own App (its themes/<name>/ folder) implements this so
// main.cpp, the tests and the preview tool can drive whichever theme is
// active without naming its concrete type.
class AppIface
{
  public:
    virtual ~AppIface() = default;
    virtual void update(const InputFrame &input, float dt, Feedback &feedback) = 0;
    virtual void draw(Frame &frame) const = 0;
    // Preview and tests: jump straight to a place.
    virtual void show_tab(int tab) = 0;
    // Preview and tests: the game updates (1) or the DLC (2) over the Library.
    virtual void open_game_updates(int view) = 0;
    // The tabs the top bar shows, in order, then Search and App settings.
    virtual std::vector<int> top_items() const = 0;
    // Crossbar, Cinema and Panorama: a section (section:: indices) by itself.
    virtual void show_section(int section) = 0;
    virtual void open_game(const std::string &game_id) = 0;
    virtual void open_settings(SettingsSection section = SettingsSection::catalogue, bool content = false) = 0;
    virtual SettingsScreenIface &settings() = 0;
    virtual BrowseScreenIface &browse() = 0;
    virtual int current_tab() const = 0;
    virtual int current_section() const = 0;
};

} // namespace orbit
