// Orbit Store TV app - The storefront's screens and what they share.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Screens are immediate mode, like the kit: update() owns state and
// animation, draw() is const and only records shapes. A screen never talks to
// the network; it reads the Store's snapshot, asks the ArtCache for images
// and returns an Intent when the app should navigate.

#pragma once

#include "orbit/browser_handoff.hpp"
#include "core/input.hpp"
#include "gfx/backdrop_spec.hpp"
#include "gfx/draw_list.hpp"
#include "orbit/art.hpp"
#include "orbit/cn.hpp"
#include "orbit/look.hpp"
#include "orbit/xb.hpp"
#include "orbit/store.hpp"
#include "orbit/trailer.hpp"
#include "orbit/ui.hpp"
#include "orbit/vitrine_art.hpp"
#include "ui/components/keyboard.hpp"
#include "ui/feedback.hpp"
#include "ui/glyphs.hpp"
#include "ui/theme.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace orbit
{

// Developer, publisher, genres, modes and rating of a game, as label/value pairs (game_page.cpp).
std::vector<std::pair<std::string, std::string>> game_info_pairs(const Game &game);

using hui::Action;
using hui::Direction;
using hui::InputFrame;
using Feedback = hui::ui::Feedback;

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
    Context(const ui::Type &type_, const hui::ui::Fonts &fonts_, Store &store_, ArtCache &art_)
        : type(type_), fonts(fonts_), store(store_), art(art_)
    {
    }

    const ui::Type &type;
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

// The sections Crossbar, Cinema and Panorama move between (L1/R1): Search,
// the four tabs, then App settings.
// Géode's start-up screen: the PlayStation mark and clock, a title and three steps (0 start, 1 catalogue,
// 2 pictures). progress >= 0 draws the bar and its percentage under the steps, with note below.
// The Géode sky with its top line, and the thin white line that fades at both ends.
void draw_geode_sky(hui::gfx::DrawList &list, const ui::Type &type);
void draw_fading_line(hui::gfx::DrawList &list, float x, float top, float height);
// The Discover / Explore / Search / Settings tabs shared by every vitrine screen.
// active: 0 Discover, 1 Explore, 2 Search, 3 Settings.
void draw_geode_tabs(hui::gfx::DrawList &list, const ui::Type &type, float x, float baseline, int active);
void draw_startup_screen(hui::gfx::DrawList &list, const ui::Type &type, int step, float progress, const std::string &note,
                         const std::string &title = {}, const std::string &body = {}, float clock = 0.0f);
// How long the plain boot screen's own animation (draw_startup_screen, title.empty() case in
// discover_looks.cpp: the Géode mark tracing in, then its progress bar fading in) takes to
// finish, start to end — kDrawSeconds + kBarDelay's own +0.1f + kBarFade there. app.cpp holds
// the screen on it at least this long even once the app itself is ready, so the animation is
// never cut short mid-way by data that happened to load fast.
constexpr float kStartupAnimSeconds = 1.55f;

namespace section
{
constexpr int search = 0;
constexpr int discover = 1;
constexpr int browse = 2;
constexpr int apps = 3; // the NAS applications
constexpr int addons = 4;
constexpr int library = 5;
constexpr int downloads = 6;
constexpr int updates = 7; // game updates: a section of the looks without the Store top bar
constexpr int settings = 8;
constexpr int count = 9;
} // namespace section
const char *section_title(int section); // untranslated, for tr()

// The tabs, in the browser storefront's order; it opens on Discover.
namespace tab
{
constexpr int discover = 0;
constexpr int browse = 1;
constexpr int addons = 2;
constexpr int library = 3;
constexpr int downloads = 4;
// Only in the Store look's top bar, between Add-ons and Library: they show while an installed game
// has an update waiting, or the NAS has a DLC it lacks. The other looks reach them from the Library.
constexpr int dlc = 5;
constexpr int updates = 6;
constexpr int apps = 7; // the NAS apps; shows while the NAS lists any
constexpr int count = 8;
} // namespace tab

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

// A dropdown's controller state (the browser's Select): Cross opens it, up
// and down move, Cross chooses and Circle closes it unchanged.
struct Picker
{
    bool open = false;
    int active = 0;
    ui::Ease in;

    void show(int selected)
    {
        open = true;
        active = selected < 0 ? 0 : selected;
    }
    // While open: the chosen index once it is chosen, else -1.
    int update(const InputFrame &input, int count, Feedback &feedback);
    void animate(float dt);
};

// ---- shared drawing (views.cpp) ----

// A game's cover, fading in when its art arrives; a placeholder before.
void draw_cover(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r,
                float radius, float opacity = 1.0f);
// A cover tile as the browser's .game-tile: grows and rings when focused;
// current (0..1) outlines the game the hero shows while the focus is elsewhere.
void draw_tile(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r,
               float focus, float current = 0.0f, float opacity = 1.0f);
// Refusal at an edge: quiet, and silent on a held direction.
void refuse(Feedback &feedback, const InputFrame &input);
// The kit theme the on-screen keyboard is drawn in.
hui::ui::Theme keyboard_theme();
// A My NAS notice from the service, translated (a skipped-entries count is part of the sentence).
std::string nas_message(const std::string &error);

void cinema_strip(Context &ctx, hui::gfx::DrawList &out, const std::vector<int> &games, int at, std::string label, const std::vector<Game> *catalogue = nullptr);
// Cinema's stage over rows: the game's kicker, title and tagline.
cn::Stage cinema_stage(const Game &game, bool dated, float y);
// Cinema's rows (Discover's collections, Browse's results): shelves of games,
// each a strip or a grid five across; the focused line sits at the top.
struct CinemaShelf
{
    std::string label;
    const std::vector<int> *games = nullptr;
    const std::vector<Game> *catalogue = nullptr;
    bool grid = false;
    int at = 0;    // the focused game in this shelf (or the last one)
    int start = 0; // a strip's first frame on screen
};
// Moves the focus along a line, or to the line above or below (across
// shelves, in the same column); false at an edge.
bool cinema_rows_move(std::vector<CinemaShelf> &shelves, int &shelf, Direction direction);
// The rows' offset that puts the focused line at the top of an area this tall.
float cinema_rows_offset(const std::vector<CinemaShelf> &shelves, int shelf, float area);
void draw_cinema_rows(Context &ctx, hui::gfx::DrawList &out, const std::vector<CinemaShelf> &shelves, int shelf, float top,
                      float bottom, float offset, bool focused = true);
// A game's first action, as its state has it: its download, its Library copy, or its page.
Intent game_primary(const Snapshot &state, const Game &game);
// Crossbar's menu for a game: the same without View game (its Download opens
// the page too, as Cross on the row does).

// ---- the screens ----

class DiscoverScreen final : public Screen
{
  public:
    explicit DiscoverScreen(Context &context);
    void focus() override;
    void retranslate() override
    {
        catalog_serial_ = ~0ull; // the rails' titles
    }
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::string backdrop_game() const override
    {
        return featured_;
    }
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override
    {
        // A game's actions keep L1 and R1 from changing the section.
        return true; // Géode's interface keeps L1 and R1 for its categories, and has no top bar
    }
    bool page(int step) override;
    bool glass_hints() const override;
    // The game whose page was just closed, so the focus returns to its tile.
    void return_to(const std::string &game_id);
    // Géode: jump straight into the Search category with its keyboard up, as if the
    // person had cycled there with L1/R1 (used to return here from Settings).
    void open_search();

  private:
    struct Rail
    {
        std::string title;
        std::string note;
        std::vector<int> games; // indices into the snapshot's games
        bool grid = false;
    };
    void rebuild();

    std::vector<Rail> rails_;
    std::uint64_t catalog_serial_ = ~0ull;
    int row_ = 0;              // hero, horizontal rails, then the All games grid
    std::vector<int> columns_; // focused column per rail
    std::string featured_;
    ui::Ease scroll_;
    std::vector<ui::Ease> rail_scroll_;
    ui::Ease hero_in_;
    std::vector<std::vector<float>> tile_focus_;

    // Crossbar (discover_looks.cpp): New on Orbit, then Latest releases and
    // All games as folders; All games runs A to Z with a letter strip.
    xb::Menu xb_menu_;
    std::vector<int> all_games_; // All games, largest first (Crossbar, Cinema and Panorama)

    // Cinema (discover_looks.cpp): the focused game on the stage, rows under
    // it: New on Orbit, Latest releases and All games.
    // The rows, and which collection each is (0 New on Orbit, 1 Latest
    // releases, 2 All games); the focused one's place among them.
    int cinema_shelf(const std::vector<int> &ids) const;
    Intent update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused);
    void draw_cinema(Frame &frame) const;
    std::vector<hui::ui::Hint> cinema_hints() const;
    int cn_collection_ = 0;
    int cn_at_[3] = {};
    ui::Ease cn_offset_;
    bool cn_focused_ = true;

    // Géode's interface (discover_looks.cpp): a home with the categories as tiles under a row of
    // covers, a category's screen (the catalogue grid on the left, "Filtres" on the right, the
    // Explorer-Vitrine mockup's own layout), a game's page (its action buttons on the right) and
    // the lists behind Screenshots, Videos, DLC and Updates.
    struct GeodeCategory
    {
        std::string label;
        std::vector<int> games; // indices into the snapshot's games
    };
    void geode_rebuild();
    // The games of the shown category after the platform and genre filters (indices into the
    // snapshot's games).
    std::vector<int> geode_visible() const;
    std::vector<std::string> geode_genres() const; // the category's genres, most common first
    // The category's PEGI ratings actually present (game.age_rating, "PEGI 3".."PEGI 18"),
    // low to high — Explorer's "PEGI" group of the Filtres panel.
    std::vector<std::string> geode_pegi_ratings() const;
    // Explorer's "Filtres" panel, flattened to one list for navigation and drawing: Plateforme,
    // Type de média and Fonctionnalités (decorative — the catalogue carries no such data yet),
    // then PEGI and Genre (both real, and the only groups that actually narrow geode_visible()
    // besides Plateforme).
    struct GeodeFilterRow
    {
        int group = 0; // 0 Plateforme, 1 Type de média, 2 Fonctionnalités, 3 Genre, 4 PEGI
        int index = 0; // position within its group
        std::string label; // already translated, ready to draw
        bool checked = false;
    };
    std::vector<GeodeFilterRow> geode_filter_rows() const;
    // "Voir tout" (gh_screen_==5): every real game, newest first, after the platform filter.
    std::vector<int> geode_new_visible() const;
    const Game *geode_game() const;
    // The hero row's focused game (gh_trend_tile_): the first 8 New Releases
    // games (gh_cats_[0].games), same list as draw_geode_home's hero. Null only
    // when the catalogue is empty.
    const Game *geode_trending_game() const;
    Intent update_geode(const InputFrame &input, float dt, Feedback &feedback, bool focused);
    void draw_geode(Frame &frame) const;
    void draw_geode_search(Frame &frame) const;
    void draw_geode_new(Frame &frame) const; // "Voir tout": the Nouveautés rail, expanded
    void draw_geode_app(Frame &frame) const; // an Applications tile's own page: just its art, full screen
    void geode_search(); // the Search tile's results for gh_query_
    void draw_geode_home(Frame &frame, hui::gfx::DrawList &list, const ui::Type &type) const;
    std::vector<hui::ui::Hint> geode_hints() const;
    std::vector<GeodeCategory> gh_cats_; // PS5, PS4, Applications, Homebrew
    std::uint64_t gh_serial_ = ~0ull;
    int gh_screen_ = 0;  // 0 home, 1 category, 2 game, 3 content, 4 search, 5 "voir tout" (Nouveautés), 6 app page
    int gh_cat_ = 0;     // the tile: 0..3 the categories, 4 App settings
    bool gh_bar_ = true; // home: the focus is on the tiles, not the row of covers
    int gh_tile_ = 0;    // the focused cover (a category's grid, search, or "Voir tout")
    // vitrine Home (gh_cat_==0): 4 static sections, no horizontal scrolling — each
    // shows a fixed grid (6 or 12 tiles) and "Voir tout" (gh_screen_==5) is the only
    // way to see more (Genres/Éditeur/Collections only). -1 New Releases (hero),
    // 0 Genres, 1 Éditeur, 2 Collections, 3 Applications.
    int gh_row_ = -1; // starts on New Releases (the hero), like a fresh Home screen
    ui::Ease gh_vscroll_; // vitrine Home: the page's vertical scroll, following gh_row_ (pixels, see vitrine_home_offset)
    int gh_trend_tile_ = 0;                      // vitrine Home: the focused hero-row card, 0-7 — drives the hero
    int gh_genre_tile_ = 0;                      // vitrine Home: the focused genre tile, 0-11 (kFixedGenres)
    int gh_coll_tile_ = 0;                       // vitrine Home: the focused Collections tile, 0-4
    int gh_pub_tile_ = 0;                        // vitrine Home: the focused Éditeur tile — 0-2 banners, 3-8 the 6 icons
    int gh_app_tile_ = 0;                        // vitrine Home: the focused Applications tile, 0-11 (kFixedApps)
    std::vector<int> gh_new_games_; // "voir tout": every real game, newest added first, no cap
    int gh_new_platform_ = 0;       // "voir tout": 0 all, 1 PS5 only, 2 PS4 only
    int gh_search_platform_ = 0;    // search results: 0 all, 1 PS5 only, 2 PS4 only
    int gh_new_tile_ = 0;           // "voir tout": the focused cover in the filtered list
    ui::Ease gh_new_grid_;          // "voir tout": the grid's first visible line
    bool gh_from_new_ = false;      // the game was opened from "voir tout" (gh_screen_==5)
    std::string gh_new_genre_;      // "voir tout": non-empty to filter by this genre (Home's Genres rail)
    std::string gh_new_publisher_;  // "voir tout": non-empty to filter by this publisher (Home's Éditeur rail)
    std::string gh_new_collection_; // "voir tout": non-empty (a kFixedCollections id) to filter by this collection (Home's Collections rail)
    // geode_new_visible()'s cache: the filtered result is only recomputed when one of the
    // four fields below changes from what it was computed with, or gh_new_visible_valid_
    // is cleared (geode_rebuild() does this when gh_new_games_ itself changes).
    mutable std::vector<int> gh_new_visible_cache_;
    mutable bool gh_new_visible_valid_ = false;
    mutable int gh_new_visible_cache_platform_ = -1;
    mutable std::string gh_new_visible_cache_genre_;
    mutable std::string gh_new_visible_cache_publisher_;
    mutable std::string gh_new_visible_cache_collection_;
    // gh_screen_==1 is shared by Explorer (gh_cat_==1, its "Filtres" panel on the right)
    // and the Search results (gh_cat_==4, the search bar above the grid instead).
    bool gh_filters_ = false; // Explorer: focus is on "Filtres", not the grid. Search: focus is on the bar, not the grid.
    int gh_filter_row_ = 0;   // Explorer: the focused row within geode_filter_rows()
    bool gh_ps5_ = true, gh_ps4_ = true;    // Explorer: the Plateforme checkboxes
    std::vector<std::string> gh_genre_sel_; // Explorer: the checked Genre labels (empty = all)
    std::vector<std::string> gh_pegi_sel_;  // Explorer: the checked PEGI labels (empty = all)
    int gh_sort_ = 0; // Explorer: 0 Title A-Z, 1 Title Z-A, 2 Recently added
    hui::ui::Keyboard gh_kb_;   // Search: the on-screen keyboard
    std::string gh_query_;      // Search: what was typed
    bool gh_from_home_ = false;     // never set true any more (its only source, the old Nouveautés row, is gone); kept for minimal footprint
    bool gh_from_trending_ = false; // the game was opened from the hero row (gh_trend_tile_, not gh_tile_)
    bool gh_from_app_ = false;      // the game was opened from an Applications tile (gh_app_game_, not gh_tile_)
    int gh_app_game_ = -1;          // the game index (into state.games) a tapped Applications tile matched
    int gh_tab_ = 1;     // the media popup: screenshots (1) or videos (2)
    int gh_item_ = 0;    // the media popup: the focused screenshot/video
    bool gh_view_ = false;
    bool gh_full_ = false; // the popup's picture over the whole screen
    bool gh_focused_ = true;
    ui::Ease gh_scroll_;  // the home row's first cover
    ui::Ease gh_grid_;    // the category grid's first line
    ui::Ease gh_shift_;   // the tiles' scroll
    ui::Ease gh_view_in_;
    // Vitrine game page (gh_screen_==2, "Jeu (Vitrine)"): its own vertical scroll and
    // focus row, like vitrine Home's gh_vscroll_/gh_row_ but for this page's 3 rows
    // (0 header/download, 1 inline media carousel, 2 inline Extensions/DLC grid).
    int gh_page_row_ = 0;
    ui::Ease gh_page_scroll_;
    int gh_media_tile_ = 0; // focused item in the inline media carousel (screenshots then videos)
    int gh_dlc_tile_ = 0;   // focused card in the inline Extensions grid
    // The About rectangle + its 3 screenshots below it (gh_page_row_==4), as one small
    // grid: -1 is the About rectangle itself, 0-2 is a screenshot.
    int gh_about_tile_ = -1;
    // The media popup (gh_screen_==3, gh_view_) was reached straight from this page's
    // carousel, not through the old Screenshots/Videos list — so Circle must return here.
    bool gh_media_from_page_ = false;
};

class BrowseScreen final : public Screen
{
  public:
    // apps: the NAS apps (tagline APPS) instead of the games; Browse itself leaves apps, DLC and update packs out.
    explicit BrowseScreen(Context &context, bool addons = false, bool apps = false);
    // Where the filters of Browse, Apps and Add-ons are kept between launches; empty keeps them in memory.
    static void set_prefs_path(const std::string &path);
    // One game's add-ons open with fresh filters; leaving them brings back the ones the player had.
    void for_base(const std::string &base)
    {
        if (filters_.addon_base.empty())
            before_base_ = filters_;
        filters_ = BrowseFilters{};
        filters_.addon_base = base;
        index_ = 0;
        refilter();
    }
    void leave_base()
    {
        if (filters_.addon_base.empty())
            return;
        const std::string query = filters_.query;
        filters_ = before_base_;
        filters_.query = query;
        filters_.addon_base.clear();
    }
    // The Add-ons tab first lists the games that have add-ons, one tile each; a game's tile opens its add-ons.
    bool grouped() const { return addons_ && filters_.addon_base.empty(); }
    bool open_group(const std::string &id)
    {
        const auto at = std::find_if(groups_.begin(), groups_.end(), [&](const Game &g) { return g.id == id; });
        if (!grouped() || at == groups_.end())
            return false;
        for_base(at->base_game_id);
        return true;
    }
    const std::vector<Game> &catalogue_games() const
    {
        return addons_ ? (grouped() ? groups_ : ctx_.store.state().addons) : ctx_.store.state().games;
    }
    int result_count() const { return static_cast<int>(results_.size()); }
    bool addons_ = false;
    bool apps_ = false;
    void load_prefs();
    void save_prefs();
    bool prefs_loaded_ = false;
    BrowseFilters before_base_;
    std::string prefs_saved_;
    std::vector<Game> groups_; // the games that have add-ons (see grouped())
    void focus() override;
    void retranslate() override;
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override
    {
        return keyboard_open_ || picker_.open || cn_sheet_ || xb_menu_.open || xb_values_.open;
    }
    bool page(int step) override;
    bool hints_high() const override;
    // Opens the keyboard on the search field (the top bar's search button).
    void start_search();
    void return_to(const std::string &game_id);
    // The Search section (Crossbar, Cinema, Panorama): Browse led by the query.
    void open_search_section();
    // Previews and tests: type a search without pressing keys.
    void set_query(const std::string &query);
    const BrowseFilters &filters() const
    {
        return filters_;
    }

  private:
    enum class Area : std::uint8_t
    {
        field,
        collection, // All games, Favourites
        filters,    // Source, Format, Region, Download size, Sort by, Platform, Tags, Hide installed, Reset filters, Saved filters
        grid,
    };
    static constexpr int kFilterControls = 10;
    // filter_options()'s Saved filters: Save these filters, then the page's saved
    // filters by name. Choosing one applies it; Square deletes it.
    static constexpr int kSavedFilters = 98;
    std::vector<const SavedFilter *> saved_here() const;
    void apply_saved(const SavedFilter &saved);
    void start_naming();
    // A Saved filters value (1.. the saved ones): delete it. Returns whether it did.
    bool delete_saved(int option, Feedback &feedback);
    bool naming_ = false; // the keyboard names the filters rather than searching
    std::string saved_name_;
    void refilter();
    // Fills source_choices_cache_/format_choices_cache_/tags_cache_ from the current
    // catalogue, unless they are already current for it (choices_cache_serial_).
    void ensure_choices_cache() const;
    // The choices a filter offers and which is current. Source and Format can
    // have several: checked has a flag per choice, and selected is the first.
    std::vector<std::string> filter_options(int filter, int *selected, std::vector<bool> *checked = nullptr) const;
    // Picking one of a multiple-choice filter's options ticks or unticks it.
    void choose(int filter, int option);
    std::string filter_value(int filter) const;
    bool multiple(int filter) const
    {
        return filter == 0 || filter == 7 || (filter == 1 && !addons_);
    }
    // The filters in the design's order (filter_options() indices): Tags when
    // the catalogue has any, and Installed games, only for games.
    std::vector<int> filter_order() const;
    // The Store look's controls after its six dropdowns, left to right in the
    // header: Tags (a dropdown) and Hide installed (a button), for games only.
    std::vector<int> store_header() const;

    Area area_ = Area::field;
    BrowseFilters filters_;
    std::vector<int> results_;
    std::uint64_t catalog_serial_ = ~0ull;
    // Favourites/library-driven refilter() trigger: state.serial changes on any store
    // update (downloads progressing, queue changes, settings...), so comparing it would
    // re-run refilter() (a full rescan + sort) every poll while a favourites/hide-installed
    // filter is active. These two are only touched by an actual favourites or library change.
    std::vector<std::string> favourites_snapshot_;
    double library_updated_at_ = -1.0;
    // Bumped once per refilter() call: in grouped() (Add-ons) mode, groups_ (which
    // catalogue_games() then returns) is rebuilt there from filters_.addon_type, which can
    // change without catalog_serial_ moving — this is the cache key the choices cache
    // below actually needs, not catalog_serial_ alone.
    std::uint64_t refilter_serial_ = 0;
    // source_choices()/format_choices()/catalogue_tags() each scan every game and its
    // releases; filter_options() (called many times a frame: the crossbar row, the
    // values menu, the filter count) reuses these instead of rescanning, as long as the
    // catalogue (refilter_serial_) hasn't changed since they were computed.
    mutable std::vector<std::pair<std::string, std::string>> source_choices_cache_;
    mutable std::vector<std::string> format_choices_cache_;
    mutable std::vector<std::string> tags_cache_;
    mutable std::uint64_t choices_cache_serial_ = ~0ull;
    int index_ = 0;
    bool keyboard_open_ = false;
    hui::ui::Keyboard keyboard_;
    Picker picker_;
    ui::Ease scroll_;
    ui::Ease keyboard_in_;
    std::vector<float> tile_focus_;

    // Crossbar (browse_looks.cpp): Filters and sort, Favourites, then the games.
    bool search_mode_ = false; // the Search section rather than Browse
    std::string crossbar_summary() const;

    // Cinema (browse_looks.cpp): the results as a strip with the focused game
    // on the stage; Browse's filters in a sheet, Search's query over the keys.
    Intent update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused);
    void draw_cinema(Frame &frame) const;
    std::vector<hui::ui::Hint> cinema_hints() const;
    int cn_at_ = 0;
    // Géode's Browse: round filters over a grid of eight squares (the Atlas look, games and apps).
    bool atlas_grid() const;
    void draw_atlas_grid(Frame &frame) const;
    void atlas_chip(int chip, Intent &intent, Feedback &feedback);
    bool atlas_chip_on(int chip) const;
    bool at_chips_ = true; // the focus is on the round filters, not the grid
    int chip_ = 0;
    ui::Ease cn_offset_;     // the results' rows, the focused line at the top
    CinemaShelf cinema_shelf() const;
    bool cn_sheet_ = false;  // Filters and sort
    bool cn_focused_ = true;
    int cn_row_ = 0;         // its focused row
    bool cn_values_ = false; // a filter's values beside the rows
    int cn_value_ = 0;
    ui::Ease cn_sheet_in_;
    std::vector<xb::MenuItem> crossbar_values(int filter) const;
    // What filters keep, in a line: the search, each filter, then the sort.
    std::string saved_summary(const BrowseFilters &filters) const;

    void update_keyboard(const InputFrame &input, Feedback &feedback);
    xb::Menu xb_menu_;   // the actions of a game, or the filters
    xb::Menu xb_values_; // one filter's values
    int open_filter_ = -1;    // the filter whose values are open (Crossbar, Cinema, Panorama), by id
    // The filter list grows or shrinks when a catalogue's tags come or go: keep
    // an open filter's row on it, close its values if it has gone, rows in range.
    void keep_filters_in_range();
};

// Installed games that have a newer patch on Sony's servers (Updates tab).
class GameUpdatesScreen final : public Screen
{
  public:
    // dlc: lists the DLC on the NAS an installed game lacks (the DLC tab) instead of the game updates.
    explicit GameUpdatesScreen(Context &context, bool dlc = false);
    void focus() override;
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::vector<hui::ui::Hint> hints() const override;

  private:
    bool dlc_mode_ = false;
    const GameUpdateJob &job_of(const GameUpdateStatus &status) const
    {
        return dlc_mode_ ? status.dlc_job : status.job;
    }
    std::vector<std::string> open_; // DLC tab: the games whose DLC list is open
    int row_ = 0;
    int button_ = 0; // which of the focused row's buttons has the focus
    int bar_ = -1; // the button above the list that has the focus, -1 when the list has it
    std::uint64_t result_serial_ = 0;
    std::string pick_seen_; // the last state of picking a version that was told to the person
};

class GamePage final : public Screen
{
  public:
    explicit GamePage(Context &context);
    void open(const std::string &game_id);
    // Opens on About this game (from an Actions menu).
    void show_about();
    // The section the game was opened from (Crossbar shows it in the bar).
    void set_section(int section)
    {
        section_ = section;
    }
    const std::string &game_id() const
    {
        return game_id_;
    }
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::string backdrop_game() const override
    {
        return game_id_;
    }
    std::vector<hui::ui::Hint> hints() const override;

    bool modal() const override { return sheet_ != Sheet::none; }

  private:
    enum class Sheet : std::uint8_t { none, downloads, source, storage, about };
    enum class Slot : std::uint8_t { primary, favourite, addons, about, source, drive,
                                     choice, again, related, reading, back, close, install_all };
    struct Control
    {
        Slot slot;
        int index;
        ui::Rect rect;
        bool enabled;
        bool fixed = false;
    };
    struct Layout
    {
        std::vector<Control> controls;
        float end = 0.0f;
    };
    struct Offer
    {
        CollectionState collection;
        bool show_download = false;
        const Drive *drive = nullptr;
        SpacePlan plan;
    };
    Offer offer(const Release &release) const;
    bool primary_enabled(const Release &release, const Offer &offer) const;
    Layout compose(hui::gfx::DrawList *list, Sheet sheet, bool focused) const;
    void show_sheet(Sheet sheet, Slot preferred = Slot::primary, int index = 0);
    void back_sheet();
    Intent activate(const Control &control, const Game &game, const Release &release,
                    const Offer &offer, Feedback &feedback);
    const Drive *drive() const;
    // state.game(game_id_) is a linear scan over games then addons; compose(), the cinema_*
    // functions and draw_cinema() each used to do it independently (several scans a frame
    // while this page is open). This reuses the pointer until game_id_ changes or the
    // catalogue is replaced (catalog_serial, which also means any old pointer is stale).
    const Game *current_game(const Snapshot &state) const;
    mutable const Game *game_cache_ = nullptr;
    mutable std::string game_cache_id_;
    mutable std::uint64_t game_cache_catalog_serial_ = ~0ull;
    std::string game_id_;
    int option_ = 0;
    int focus_ = 0;
    Sheet sheet_ = Sheet::none;
    std::string drive_id_;
    // DLC and update packs with several files: the source list offers every file at once.
    bool choosing(const Game &game) const;
    bool all_ = false; // every file of the pack is chosen, not just one
    bool download_again_ = false;
    bool waiting_ = false;
    std::uint64_t action_serial_ = 0;
    std::uint64_t favourite_serial_ = 0;
    std::string error_;
    ui::Ease page_scroll_;
    ui::Ease sheet_scroll_;
    int section_ = 1; // section::discover

    std::vector<std::string> situation(const Release &release, const Offer &now) const;
    bool follow(Intent &intent);
    xb::Menu xb_menu_;

    // Cinema (game_page.cpp): the title over the art, the game's line, a few
    // lines about it and its buttons. Download raises a sheet with the start
    // button and notes on the left, versions and drives as cards on
    // the right (as Store's page raises its options). About, the provider's
    // notes and every version are views of the same sheet.
    enum class CnZone : std::uint8_t
    {
        buttons,
        extras,
        versions,
        drives,
    };
    enum class CnView : std::uint8_t
    {
        main,
        about,
        notes,
    };
    struct CnButton
    {
        Slot slot;
        cn::Button look;
    };
    std::vector<CnButton> cinema_buttons(bool extras) const;
    int cinema_count(CnZone zone) const;
    Intent update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused);
    void draw_cinema(Frame &frame) const;
    std::vector<hui::ui::Hint> cinema_hints() const;
    CnZone cn_zone_ = CnZone::buttons;
    int cn_at_[4] = {};
    CnView cn_view_ = CnView::main;
    bool cn_sheet_ = false;              // the download's sheet is up
    float cn_scroll_ = 0.0f;             // About or the notes, current scroll offset
    mutable float cn_scroll_end_ = 0.0f; // how far they can scroll, as last drawn

    enum class PnView : std::uint8_t
    {
        main,
        about,
        notes,
    };
};

// ntfy notifications (App settings → Storage): the browser's ntfy panel
// (src/NtfySetting.tsx) over the screen. Cross switches a row or types into it
// with the look's keyboard; Save, Send test notification and Close sit under them.
// The password is never shown again once saved, and the form forgets it on closing.
// The download service's diagnostics on screen (src/Diagnostics.tsx): its version and
// health, download errors and recent events. diagnostics_view.cpp.
class DiagnosticsView
{
  public:
    explicit DiagnosticsView(Context &context);
    void open();
    bool active() const
    {
        return open_;
    }
    void update(const InputFrame &input, float dt, Feedback &feedback);
    void draw(Frame &frame) const;
    std::vector<hui::ui::Hint> hints() const;

  private:
    struct Item;
    std::vector<Item> items() const;
    int last_first() const;
    void reload_log();
    Context &ctx_;
    bool open_ = false;
    int first_ = 0; // the first item shown
    // The app's own tvapp.log, read once when the screen opens or the report is refreshed, not on
    // every frame: it is a local file read, not part of the service's diagnostics report.
    std::vector<std::string> log_lines_;
};

class NtfyForm
{
  public:
    explicit NtfyForm(Context &context);
    void open();
    bool active() const
    {
        return open_;
    }
    // Previews and tests: the rows as if typed.
    void fill(std::string server, std::string topic, bool enabled)
    {
        server_ = std::move(server);
        topic_ = std::move(topic);
        enabled_ = enabled;
    }
    void update(const InputFrame &input, float dt, Feedback &feedback);
    void draw(Frame &frame) const;
    std::vector<hui::ui::Hint> hints() const;

  private:
    enum class Row : std::uint8_t
    {
        enabled,
        server,
        topic,
        auth,
        username,
        password,
        buttons,
    };
    std::vector<Row> rows() const;
    std::string *text(Row row);
    bool changed() const;
    void close();
    Context &ctx_;
    bool open_ = false;
    bool enabled_ = false, auth_ = false;
    std::string server_, topic_, username_, password_;
    int row_ = 0;
    int button_ = 0; // Save, Send test notification, Close
    bool typing_ = false;
    Row typing_row_ = Row::server;
    hui::ui::Keyboard keyboard_;
    Setting waiting_ = Setting::none;
    std::uint64_t serial_ = 0;
    std::string error_, message_;
    ui::Ease in_;
};

// App settings (the browser's Sources, Pairing, Storage, Game catalogue,
// Update / reinstall and TV app panels) as one page: sections on the left,
// the chosen one on the right. Updates keep the two programs apart: this TV
// app, and the download service (Orbit, which keeps running after it closes).
class SettingsScreen final : public Screen
{
  public:
    enum class Section : std::uint8_t
    {
        catalogue,
        appearance,
        language,
        sound,
        updates,
        more,
        count,
    };
    explicit SettingsScreen(Context &context);
    // Opens on a section; content puts the focus inside it at once.
    void open(Section section, bool content = false);
    void close();
    Section section() const
    {
        return section_;
    }
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::vector<hui::ui::Hint> hints() const override;
    // The My NAS address popup, for the previews.
    void open_nas_address(std::string address)
    {
        nas_url_ = std::move(address);
        nas_edit_ = true;
        nas_keyboard_.enter();
        nas_keyboard_.set_length(static_cast<int>(nas_url_.size()));
    }
    void open_diagnostics()
    {
        diagnostics_view_.open();
    }
    void open_ntfy(std::string server, std::string topic, bool enabled)
    {
        ntfy_form_.open();
        ntfy_form_.fill(std::move(server), std::move(topic), enabled);
    }

  private:
    enum class Kind : std::uint8_t
    {
        source,      // index into the source options
        acknowledge, // the download notice
        save_sources,
        drive, // 0 chooses automatically; then one per drive
        refresh_catalogue,
        tv_check,
        tv_install,
        service_check,
        service_install,
        service_restart,
        update_all, // the TV app and the download service in one press
        restart_confirm,
        restart_cancel,
        restart_retry,
        open_browser,
        notifications_toggle,
        notification_event, // index: one of kNotificationEvents
        packages_toggle,
        auto_install_toggle,
        ntfy_open,
        save_diagnostics,
        view_diagnostics,
        // Appearance (kept on this console only)
        motion,
        language, // index: 0 follows the console, then i18n::languages()
        art_behind,
        geode_bg, // index: Géode's own flat background — black, grey, or the ambient glow effect
        geode_glow_theme, // index: one of the glow's 6 reference colour themes (RaysTheme)
        show_hints_toggle, // the controller button hints, bottom-right on every page
        own_dns_toggle, // turns Orbit Store's own DNS for Sony's servers on or off
        sounds_toggle,
        ps4_toggle,
        nas_url, // the My NAS index address field
        nas_detect, // looks for a Géode server on the local network
        keyboard,   // 0 automatic, 1 QWERTY, 2 AZERTY
    };
    struct Control
    {
        Kind kind;
        int index = 0;
        int row = 0;
        ui::Rect rect;
        bool enabled = true;
    };
    void activate(const Control &control, Intent &intent, Feedback &feedback);
    void load_draft();
    bool update_available() const;
    // "Update Orbit": both parts in one press, shown while either has a release to install.
    struct UpdateOrbit
    {
        bool show = false, offer = false, enabled = false;
        std::string summary, status;
    };
    UpdateOrbit update_orbit() const;
    void save_diagnostics() const;
    // Language: Automatic (the console's), then each language by its own name.
    std::vector<std::string> language_options() const;
    int language_index() const;
    void choose_language(int index) const;

    // Crossbar (settings_looks.cpp): the sections as folders with their
    // values; inside, a row per setting and a menu for its values.
    struct XbEntry
    {
        char kind;
        int index;
    };
    std::vector<XbEntry> section_entries() const;
    void keep_row_focus(bool after);
    XbEntry focus_row_{0, 0}; // the setting the focus was on after the last frame
    std::string crossbar_value(Section section) const;
    xb::List rows_of(const std::vector<XbEntry> &entries) const;
    std::vector<xb::MenuItem> crossbar_menu(xb::MenuFoot *foot = nullptr) const;
    std::string crossbar_menu_title() const;
    bool crossbar_can_check() const;
    bool app_update_ready() const;
    xb::Band crossbar_band() const;
    bool crossbar_band_open() const;
    void act(Kind kind, int index, Intent &intent, Feedback &feedback);
    void band_input(const InputFrame &input, Intent &intent, Feedback &feedback);
    void menu_choose(int chosen, Intent &intent, Feedback &feedback);
    void press(const std::string &key, bool off, const InputFrame &input, Intent &intent, Feedback &feedback);
    void open_section(Section section);
    xb::Menu xb_menu_;
    float menu_t_ = 0.0f; // 0..1: the choices column opening (together) or closing (line first, then the list)
    int xb_menu_kind_ = 0; // Default drive, limit, TV app, service, Interface, Ribbons, Motion, Accent, Art behind, Archive.org sign-out; 10-13 download settings, 14 connections, 15 language
    int xb_band_ = 0;
    ui::Ease xb_band_in_;

    // Cinema (settings_looks.cpp): the sections as a table of contents on
    // the left, the section's rows in a panel; values in a sheet of cards.
    Intent update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused);
    void draw_cinema(Frame &frame) const;
    std::vector<hui::ui::Hint> cinema_hints() const;
    bool cn_rows_ = false; // the focus in the panel's rows, not the contents
    int cn_row_ = 0;


  public:
    bool modal() const override
    {
        // A setting's values, a question or the sign-in keep L1 and R1 for themselves.
        return xb_menu_.open || crossbar_band_open() || ntfy_form_.active() ||
               diagnostics_view_.active() || nas_edit_;
    }
    bool page(int step) override;

  private:

    // My NAS address being typed (empty: keep the saved one) and its keyboard.
    std::string nas_url_;
    bool nas_edit_ = false;
    hui::ui::Keyboard nas_keyboard_;
    ui::Ease nas_keyboard_in_;
    void close_nas_editor();
    void save_nas_now();

    Section section_ = Section::catalogue;
    // Sources: the choice being made, until it is saved.
    std::vector<std::string> draft_;
    bool draft_acknowledged_ = false;
    bool first_setup_ = false; // saving finishes setting up Orbit
    // Updates: the confirmation step.
    bool confirm_restart_ = false;
    std::uint64_t setting_serial_ = 0;
    std::string error_;
    Setting error_setting_ = Setting::none;
    // Storage: the ntfy notifications form.
    NtfyForm ntfy_form_;
    DiagnosticsView diagnostics_view_;
    void draw_look(Frame &frame, bool focused) const;
    float age_ = 0.0f;
    ui::Ease scroll_;
};

// The whole app: top bar, tabs, the game page, status screens and dialogs.
class App
{
  public:
    explicit App(Context &context);
    void update(const InputFrame &input, float dt, Feedback &feedback);
    void draw(Frame &frame) const;
    // Preview and tests: jump straight to a place.
    void show_tab(int tab);
    // Preview and tests: the game updates (1) or the DLC (2) over the Library.
    void open_game_updates(int view);
    // The tabs the top bar shows, in order, then Search and App settings.
    std::vector<int> top_items() const;
    // Crossbar, Cinema and Panorama: a section (section:: indices) by itself.
    void show_section(int section);
    void open_game(const std::string &game_id);
    void open_settings(SettingsScreen::Section section = SettingsScreen::Section::catalogue,
                       bool content = false);
    SettingsScreen &settings()
    {
        return settings_;
    }
    BrowseScreen &browse()
    {
        return browse_;
    }
    int current_tab() const
    {
        return tab_;
    }
    int current_section() const { return section(); }

  private:
    enum class Area : std::uint8_t
    {
        top,
        content,
    };
    Screen &screen();
    const Screen &screen() const;
    bool status_offline(const Snapshot &state) const;
    bool art_waiting(const Snapshot &state) const;
    // The single readiness test both update() and draw() must share: if they ever compute it
    // separately again, draw() can show the main screens a frame before update() has run its own
    // one-time setup for them (focus, preload, ...), which only runs once this is true.
    bool fully_ready(const Snapshot &state) const;
    void draw_status(Frame &frame) const;
    bool update_badge() const;    // an update for the TV app or the download service
    bool content_blocked() const; // setup or an empty catalogue on Discover/Browse
    void draw_blocked(hui::gfx::DrawList &list) const;
    void handle_intent(const Intent &intent, Feedback &feedback);
    // Crossbar, Cinema and Panorama: sections instead of the top bar.
    int section() const;
    int adjacent_section(int step) const;
    bool update_section_nav(const InputFrame &input, float dt, Feedback &feedback);
    bool update_sections(const InputFrame &input, Feedback &feedback);
    void draw_backdrop_look(Frame &frame) const;
    // The hints the screen shows now; and Controls, every button once, which
    // Options raises in the other interfaces when nothing there uses it.
    std::vector<hui::ui::Hint> current_hints() const;
    void draw_controls(Frame &frame) const;
    void draw_notice(hui::gfx::DrawList &list) const;

    Context &ctx_;
    DiscoverScreen discover_;
    BrowseScreen browse_;
    GameUpdatesScreen dlc_;
    GameUpdatesScreen updates_;
    GamePage game_;
    SettingsScreen settings_;
    int tab_ = tab::discover;
    Area area_ = Area::content;
    bool gear_focus_ = false; // the Settings wheel has the focus on the top bar
    int top_index_ = 0; // the tabs, then search and settings
    bool game_open_ = false;
    bool settings_open_ = false;
    int before_settings_ = 1; // the section Settings was opened from (L1/R1 and Circle go back to it)
    bool update_told_ = false; // the update toast shows once per launch
    void show_toast(std::string text, float seconds = 2.8f, bool update = false);
    std::string toast_;
    float toast_time_ = 0.0f;
    float toast_length_ = 2.8f;
    bool toast_update_ = false; // an update notice, not a confirmation
    bool toast_favourite_ = false; // a favourite added or removed (the other interfaces)
    std::uint64_t favourite_serial_ = 0;
    std::size_t favourite_count_ = 0;
    bool favourite_waiting_ = false; // a favourite request is out; favourite_count_ is from before it
    std::string backdrop_;
    std::string previous_backdrop_;
    std::string settling_; // the art Discover wants, while the focus rests
    float settled_for_ = 0.0f;
    ui::Ease backdrop_in_;
    ui::Ease game_in_;
    std::vector<ui::Ease> top_focus_;
    float status_age_ = 0.0f;
    bool art_skipped_ = false; // the pictures are in: the splash never comes back
    bool art_bar_shown_ = false;    // the pictures' own progress bar was drawn at least once
    float art_full_since_ = -1.0f;  // ctx_.clock when it finished, so it can be held at 100% briefly
    bool search_open_ = false; // the Search section (Browse with its keyboard)
    bool controls_open_ = false;
    ui::Ease controls_in_;
    std::uint64_t language_ = 0; // i18n::revision() the screens' text is in
    bool keyboard_synced_ = false;   // the service's saved keyboard was read once
    bool app_version_synced_ = false; // ctx_.app_version fallback from the service, retried until it succeeds
    std::size_t art_preload_ = 0;   // games whose pictures were asked for ahead of time
    std::string open_request_seen_; // the last widget/companion open-game request acted on
};

} // namespace orbit
