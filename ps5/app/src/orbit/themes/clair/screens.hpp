// Orbit Store TV app - The storefront's screens and what they share.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Screens are immediate mode, like the kit: update() owns state and
// animation, draw() is const and only records shapes. A screen never talks to
// the network; it reads the Store's snapshot, asks the ArtCache for images
// and returns an Intent when the app should navigate.

#pragma once

#include "orbit/screen.hpp"

#include "orbit/browser_handoff.hpp"
#include "core/input.hpp"
#include "gfx/backdrop_spec.hpp"
#include "gfx/draw_list.hpp"
#include "orbit/art.hpp"
#include "orbit/themes/clair/cn.hpp"
#include "orbit/themes/clair/look.hpp"
#include "orbit/themes/clair/xb.hpp"
#include "orbit/store.hpp"
#include "orbit/trailer.hpp"
#include "orbit/themes/clair/ui.hpp"
#include "orbit/vitrine_art.hpp"
#include "ui/components/keyboard.hpp"
#include "ui/feedback.hpp"
#include "ui/glyphs.hpp"
#include "ui/theme.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace orbit::clair
{

// The sections Crossbar, Cinema and Panorama move between (L1/R1): Search,
// the four tabs, then App settings.
// Géode's start-up screen: the PlayStation mark and clock, a title and three steps (0 start, 1 catalogue,
// 2 pictures). progress >= 0 draws the bar and its percentage under the steps, with note below.
// The thin white line that fades at both ends.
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
// The same platform badge (PS4/PS5) Parcourir and Rechercher's own grids show,
// for a carousel cover of any size (Accueil, Catégorie, fiche jeu): scale is
// the cover's own width over the carousel's selected-cover width, so a side
// thumbnail's badge reads smaller than the selected cover's own (owner, 2026-12-30).
void draw_platform_badge(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r, float scale,
                          float opacity = 1.0f);
// The favourites heart, bottom-right of a carousel cover of any size (same
// scale convention as draw_platform_badge, top-left): an outline while the
// game isn't a favourite, filled pink (ui::color::heart) once it is (owner,
// 2026-12-30). Addons have no favourite of their own and draw nothing.
void draw_favourite_heart(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r, float scale,
                          float opacity = 1.0f);
// The 3 Install/Update/DLC buttons under a game's cover (owner, 2026-12-30:
// Accueil's carousel; 2026-12-31: the same 3, same place, on the game page
// and every Catégorie carousel too, replacing their own decorative badge/
// genre/Start cell): 0 Install, 1 Update, 2 install every DLC.
bool install_button_enabled(Context &ctx, const Game &game, int btn);
// How many of the 3 are ever shown: 1 ("Installer le jeu" alone) when this
// game has neither an update nor any DLC, else 3 (owner, 2027-01-01).
int install_button_count(Context &ctx, const Game &game);
std::string install_button_label(int btn);
void activate_install_button(Context &ctx, const Game &game, int btn, Feedback &feedback);
// Draws the 3 buttons stacked in the row grid's own slot 0 (left/width/top/
// height - the same cell the mockup's #installCard occupies, 12px apart,
// filling the height evenly), same spot/size as the info/summary/media/DLC
// cards next to them (owner, 2026-12-31: was its own band under the cover;
// realigned to the validated mockup's own dimensions).
// btn_focus is the focused button (0..2), or -1 while the column itself
// isn't focused (still drawn, just with no selector ring).
void draw_install_buttons(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, float left,
                          float width, float top, float height, int btn_focus);
// Every DLC release for a game (its own catalogue releases tagged DLC, plus
// any add-on game's own releases) - the Accueil/Catégorie/fiche-jeu DLC row's
// own list, same order as "Install all DLC" queues them.
std::vector<const Release *> dlc_releases(const Snapshot &state, const Game &game);
// Screenshots then video thumbnails this game's media row (2026-12-31) has.
int media_count(const Game &game);
// Page 1 of the mockup's grid (owner, 2026-12-31): the info card (slot 1,
// label/value rows) and the wide summary card (slots 2-3, the game's own
// blurb) that replace the old decorative stat cards there.
void draw_info_card(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, const ui::Rect &r,
                    bool focused);
void draw_summary_card(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game,
                       const ui::Rect &r, bool focused);
// Page 2: the game's screenshots/videos, as a windowed, horizontally
// scrolling strip of rectangular tiles (image above, title below) starting
// at `x` (the caller has already left the row's always-empty first slot).
// `selected` is the focused tile's 0-based index (0..media_count(game)-1).
void draw_media_row(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, float x,
                    float row_y, float cell_w, float row_h, float gap, int visible, int selected, bool row_focused);
// Page 3: the same row, this game's own DLC (dlc_releases) instead of media;
// Confirm on the focused tile downloads that one DLC.
void draw_dlc_row(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, float x,
                  float row_y, float cell_w, float row_h, float gap, int visible, int selected, bool row_focused);
void activate_dlc_tile(Context &ctx, const Game &game, int index, Feedback &feedback);
// How many of the row's own items card_idx_ can reach, for the given page
// (0 install/info/summary, 1 media, 2 DLC) and game - shared by Discover,
// CategoryScreen and GamePage's own Zone::cards clamping. Page 0 has just the
// one focusable item (the info card); a null game has none anywhere.
int grid_row_count(Context &ctx, int row, const Game *game);

// A game's screenshot/trailer opened full-page (owner, 2026-12-31, reusing
// Géode's own popup - discover_looks.cpp - behind the same Confirm): each of
// Discover, CategoryScreen and GamePage owns one of these and routes its own
// input/draw to it while open. index is flat, screenshots then videos, same
// as media_tile_kind's own order.
struct MediaViewer
{
    bool open = false;
    bool full = false; // Triangle: compact (name/counter shown) <-> full screen
    int index = 0;
    ui::Ease fade;
};
// Confirm on a media tile: opens the viewer there (starting the trailer first
// if it's a video).
void open_media_viewer(Context &ctx, MediaViewer &viewer, const Game &game, int index, Feedback &feedback);
// Call only while viewer.open is true, instead of the row's ordinary
// Left/Right/Confirm/Back handling: Left/Right move to another item
// (restarting the trailer if it's a video), Triangle toggles full screen,
// Confirm pauses/resumes a playing trailer, Circle/Back closes it (closing
// any open trailer) one step before leaving the row itself.
void update_media_viewer(Context &ctx, MediaViewer &viewer, const Game &game, const InputFrame &input, Feedback &feedback);
// Keeps the trailer fed and the fade eased - call every frame this screen is
// focused, viewer open or not (closing fades out).
void tick_media_viewer(Context &ctx, MediaViewer &viewer, float dt);
// Draws the viewer over everything else, if its fade is above zero.
void draw_media_viewer(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game,
                       const MediaViewer &viewer);
// Refusal at an edge: quiet, and silent on a held direction.
void refuse(Feedback &feedback, const InputFrame &input);
// Clair's own top nav (L1 [Accueil] [Boutique] [Réglages] R1), shared by every
// Clair screen (not Géode's — this is new for the light theme's mockup).
// active: 0 Accueil, 1 Boutique, 2 Réglages.
void draw_clair_top_nav(hui::gfx::DrawList &list, const ui::Type &type, int active);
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

// Clair's Accueil: a carousel of the newest games (up to kCoverCount, same
// list Géode calls New Releases), a static detail cell for the carousel's
// current game, and 3 pages of 4 decorative stat cards underneath — the
// locked mockup ("c'est parfait"): 5 equal-width cells, left to right.
class DiscoverScreen final : public DiscoverScreenIface
{
  public:
    explicit DiscoverScreen(Context &context);
    void focus() override;
    void retranslate() override
    {
    }
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    // Clair's background is flat (no blurred game art behind the interface).
    std::string backdrop_game() const override
    {
        return {};
    }
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override
    {
        return false; // L1/R1 still change the App's top-level tab
    }
    bool page(int) override
    {
        return false;
    }
    bool glass_hints() const override
    {
        return false;
    }
    void return_to(const std::string &game_id) override;
    void open_search() override
    {
        // Clair has no Search of Discover's own: Rechercher lives under Boutique.
    }

    // discover_looks.cpp's decorative card data is keyed by these two, so they're public.
    static constexpr int kCardCount = 4; // the 4 real stat cards (the detail cell isn't one)
    static constexpr int kCardRows = 3;  // 3 pages of 4 cards, cycled with Up/Down

  private:
    void rebuild(); // (re)computes covers_ from the Store's newest games
    const Game *current_game() const; // covers_[cover_idx_], or null when the catalogue is empty

    enum class Zone
    {
        carousel,
        cards,
    };

    static constexpr int kCoverCount = 8; // the carousel shows up to this many New Releases

    std::vector<int> covers_; // up to kCoverCount indices into the snapshot's games, newest first
    std::uint64_t catalog_serial_ = ~0ull;

    Zone zone_ = Zone::carousel;
    int cover_idx_ = 0;
    int card_row_ = 0; // 0..kCardRows-1
    // -1: the slot-0 install/update/DLC column (install_btn_ picks which of
    // its 3 buttons); 0..kCardCount-1: the real stat cards (owner, 2026-12-30:
    // the detail cell is no longer a static display, so it joins the same
    // left/right axis as the cards instead of sitting outside it).
    int card_idx_ = 0;
    int install_btn_ = 0; // 0..2, only meaningful while card_idx_ == -1

    // Reduced mode (the owner's 2026-12-30 request): by default the carousel
    // and the white background sit lower, hiding the stat-card row below;
    // Cross toggles it either way (Circle does nothing here any more, same
    // request, later that day). reveal_ eases 0 (collapsed) -> 1 (expanded)
    // and drives both the carousel/background's shared offset and the card
    // row's fade, so "the carousel follows the background" as asked rather
    // than the two animating independently.
    bool expanded_ = false;
    ui::Ease reveal_;
    // The screenshot/trailer viewer (Confirm on a page-1 media tile).
    MediaViewer viewer_;
};

// Clair's category browse: opened from an Explorer tile (a Genre, an Éditeur
// or a Collection) - the owner's 2026-12-30 request for "une vue comme
// l'Accueil mais sans menu en haut", its carousel loaded with that category's
// own games instead of the newest releases. Same page as DiscoverScreen in
// every way (category_looks.cpp): hero, carousel, title beside the cover, the
// 5-cell row below (the detail cell, then the same 4 decorative stat cards,
// reusing DiscoverScreen::kCardCount/kCardRows), same carousel/cards zone
// navigation - only the top nav is missing (the owner's 2026-12-31
// confirmation: what's under the carousel is a game's own page, identical
// wherever it's reached from, Accueil included).
class CategoryScreen final : public Screen
{
  public:
    explicit CategoryScreen(Context &context) : Screen(context)
    {
    }
    void focus() override
    {
    }
    void retranslate() override
    {
    }
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::string backdrop_game() const override
    {
        return {};
    }
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override
    {
        return false;
    }
    bool page(int) override
    {
        return false;
    }
    bool glass_hints() const override
    {
        return false;
    }

    // title: already translated, shown where the top nav would be on every
    // other screen. key: an ExplorerCell's own category field (see
    // screens.hpp's BrowseScreen) - matched against the catalogue
    // (category.cpp) to fill the carousel.
    void open(std::string title, std::string key);
    // Comes back from the game page to the carousel's current cover (App::handle_intent).
    void return_to(const std::string &game_id);

  private:
    void rebuild(); // (re)computes covers_ from the Store's snapshot and key_
    const Game *current_game() const; // covers_[cover_idx_], or null when nothing matched

    enum class Zone
    {
        carousel,
        cards,
    };

    std::string title_;
    std::string key_;
    std::vector<int> covers_; // every match, indices into the snapshot's games, newest first
    std::uint64_t catalog_serial_ = ~0ull;

    Zone zone_ = Zone::carousel;
    int cover_idx_ = 0;
    int card_row_ = 0; // 0..DiscoverScreen::kCardRows-1
    // -1: the slot-0 install/update/DLC column (install_btn_ picks which of
    // its 3 buttons, owner 2026-12-31 - same convention as Discover's own);
    // 0..DiscoverScreen::kCardCount-1: the real stat cards.
    int card_idx_ = 0;
    int install_btn_ = 0; // 0..2, only meaningful while card_idx_ == -1

    // Reduced mode, same mechanics as Discover's own (the owner's 2026-12-30
    // request: every Explorer carousel - Genres, Éditeur, Collections - folds
    // and unfolds exactly like Accueil's). Cross toggles it either way now
    // (opening a game is no longer Confirm's job here, Applications excepted).
    bool expanded_ = false;
    ui::Ease reveal_;
    // The screenshot/trailer viewer (Confirm on a page-1 media tile).
    MediaViewer viewer_;
};

// Clair's Boutique: a top row of 4 pills (Explorer/Parcourir/Favoris/Rechercher,
// the locked mockup's own names) over one of four panels. Explorer is the
// Genres/Éditeur/Collections/Applications catalogue, reusing the exact same
// fixed images and data (kFixedGenres & co., moved here from Géode's
// discover_looks.cpp unchanged) that Géode's own Home screen shows, per the
// owner's confirmation that these already come bundled in the pkg. Parcourir
// (the owner's 2026-12-30 request: a 5-column grid the same tile size/spacing
// as Explorer's, the 6th column's width given to a "Filtres et tri" sidebar
// instead of a 6th tile) shows its Plateforme/PEGI/Genre checkboxes and Sort
// button all at once - ported from Géode's own Explorer "Filtres" panel
// (discover_looks.cpp's geode_filter_rows()/draw_checkbox), scaled to fit
// this narrower column without a scrollbar of its own (the owner's follow-up
// 2026-12-30 request). Genre is built from the catalogue's own genres
// (genre_choices(), model.cpp), not a fixed list; filters_ (BrowseFilters)
// still carries the Sort value and every field the sidebar no longer shows
// (Source/Format/Tags/Region/Size/Installed), left at their defaults.
// Favoris (owner, 2026-12-30) is the same grid again, 6 wide and with no
// sidebar, over every favourited game; Cross opens one, Triangle toggles it
// (and does the same on Parcourir's own grid, where it was added at the same
// time).
class BrowseScreen final : public BrowseScreenIface
{
  public:
    explicit BrowseScreen(Context &context, bool addons = false, bool apps = false);
    void focus() override {}
    void retranslate() override {}
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override { return false; }
    bool page(int) override { return false; }
    bool hints_high() const override { return false; }
    void return_to(const std::string &) override {}
    void open_search_section() override
    {
        sub_tab_ = kRechercher;
        zone_ = Zone::content;
        search_grid_ = false;
        keyboard_open_ = true;
        keyboard_.enter();
        keyboard_.set_length(static_cast<int>(query_.size()));
    }
    void set_query(const std::string &query) override
    {
        query_ = query;
        search_grid_ = false;
        search_row_ = 0;
        search_col_ = 0;
        keyboard_.set_length(static_cast<int>(query_.size()));
    }
    const BrowseFilters &filters() const override { return filters_; }

    static constexpr int kExplorer = 0;
    static constexpr int kParcourir = 1;
    static constexpr int kFavoris = 2;
    static constexpr int kRechercher = 3;
    static constexpr int kSubTabCount = 4;
    // Rechercher's own keypad: the shared hui::ui::Keyboard component (the
    // same one Géode and Clair's own notification form use), so it gets
    // Shift, the #+= symbols layout and the Paramètres > Clavier AZERTY/QWERTY
    // choice for free instead of Clair's old hand-rolled AZERTY-only grid
    // (owner, 2027-01-01). Its results grid reuses Explorer's own column
    // count (kCols in browse_looks.cpp) — kept equal by hand.
    static constexpr int kSearchCols = 6;

    // Parcourir's "Filtres et tri" sidebar groups (the owner's 2026-12-30
    // redesign, from Géode's own Explorer "Filtres" panel - discover_looks.cpp's
    // geode_filter_rows()/draw_checkbox): Plateforme, PEGI and Genre are all
    // shown at once as checkboxes, no more one category paged at a time.
    static constexpr int kFilterGroupPlatform = 0;
    static constexpr int kFilterGroupPegi = 1;
    static constexpr int kFilterGroupGenre = 2;
    static constexpr int kParcourirCols = 5;
    // Favoris: a plain grid of every favourited game, same tile as Parcourir's
    // own but 6 wide (the owner's 2026-12-30 request) - no sidebar, so the
    // full row width goes to tiles, like Explorer/Rechercher's own kCols.
    static constexpr int kFavorisCols = 6;

  private:
    enum class Zone
    {
        pills,
        content,
    };
    // Explorer's catalogue rows: each row is a horizontal line of up to 6 cells
    // (a publisher banner counts as 2 cells wide), flattened across all 4
    // sections so up/down can move across the whole screen in one sequence.
    struct ExplorerCell
    {
        const VitrineImage *image = nullptr;
        float width = 1.0f; // in cell widths: 1 (square) or 2 (a publisher banner)
        std::string label;  // shown in a toast on selection, as the mockup's own tiles do (no text on the tile itself)
        // Empty for a tile with nothing wired yet. Otherwise "genre:<label>",
        // "publisher:<phrases, '|'-separated>" or "collection:<phrase>" -
        // CategoryScreen's own match key (category.cpp); or "app:<index>:<match
        // phrase>" for an Applications tile - browse.cpp's confirm handler opens
        // AppPageScreen on <index> (the <match phrase> is kept for parity with
        // the other kinds but no longer read - owner, 2026-12-30).
        std::string category;
    };
    struct ExplorerRow
    {
        std::string section_title; // shown above the row's first line only; empty otherwise
        std::vector<ExplorerCell> cells;
    };
    std::vector<ExplorerRow> explorer_rows() const;
    // Rechercher: the catalogue's own games (Applications left out, PS4 left
    // out if hidden, as elsewhere) whose title contains query_ (case-insensitive).
    // Empty while query_ is itself empty — nothing typed, nothing searched.
    std::vector<const Game *> search_results() const;
    Intent update_search(const InputFrame &input, Feedback &feedback);

    // Parcourir's "Filtres et tri" sidebar: Plateforme (PS5/PS4), PEGI and
    // Genre, every row a checkbox, flattened into one list for navigation and
    // drawing - mirrors Géode's own GeodeFilterRow/geode_filter_rows() exactly
    // (discover_looks.cpp), just against Clair's own state below instead of
    // gh_ps5_/gh_pegi_sel_/gh_genre_sel_.
    struct ParcourirFilterRow
    {
        int group = 0; // kFilterGroupPlatform, kFilterGroupPegi or kFilterGroupGenre
        int index = 0; // position within its group
        std::string label; // already translated, ready to draw
        bool checked = false;
    };
    // The PEGI ratings actually present on the catalogue's games (game.age_rating,
    // "PEGI 3".."PEGI 18"), low to high - same convention as Géode's own
    // geode_pegi_ratings().
    std::vector<std::string> parcourir_pegi_ratings() const;
    std::vector<ParcourirFilterRow> parcourir_filter_rows() const;
    // filters_ (sources/formats/tags/region/size/hide_installed/sort - none of
    // them exposed in the sidebar any more, so always at their defaults) plus
    // the Plateforme/PEGI/Genre checkboxes above and Category::game, applied.
    std::vector<const Game *> parcourir_results() const;
    Intent update_parcourir(const InputFrame &input, Feedback &feedback);

    // Favoris: every favourited game (Applications and PS4-while-hidden left
    // out, same convention as search_results()/parcourir_results()), in no
    // particular order beyond state.favourites' own.
    std::vector<const Game *> favoris_results() const;
    Intent update_favoris(const InputFrame &input, Feedback &feedback);

    Zone zone_ = Zone::pills;
    int sub_tab_ = kExplorer;
    int explorer_row_ = 0;
    int explorer_col_ = 0;
    // Parcourir's filters: sources/formats/tags/region/size/hide_installed
    // stay at their defaults (no sidebar row chooses them any more - the
    // owner's 2026-12-30 redesign keeps only Plateforme/PEGI/Genre/Sort), but
    // filters_.sort still drives the Sort button and browse() (model.cpp)
    // still does the actual sorting/matching, same as before.
    BrowseFilters filters_;
    // Parcourir's own checkboxes (Plateforme and PEGI aren't part of
    // BrowseFilters - Clair never persists filters_, unlike Géode's own
    // Browse, so there's no saved-JSON shape to keep compatible here):
    // Plateforme is on/off per platform rather than filters_.platform's
    // single value, so both or neither can be checked at once; PEGI and
    // Genre are multi-select, any of the checked ones matches. The focused
    // row within the flattened parcourir_filter_rows() (row 0 is the Sort
    // button, drawn above it), whether the focus is in the sidebar at all
    // (else the grid), and the grid's own row/col (kParcourirCols wide).
    bool parcourir_ps5_ = true, parcourir_ps4_ = true;
    std::vector<std::string> parcourir_pegi_sel_;
    std::vector<std::string> parcourir_genre_sel_;
    int parcourir_filter_row_ = 0;
    bool parcourir_in_filters_ = false;
    int parcourir_row_ = 0;
    int parcourir_col_ = 0;
    // Favoris' own grid focus (kFavorisCols wide, no sidebar to step into).
    int favoris_row_ = 0;
    int favoris_col_ = 0;
    // Rechercher's own state: the typed query, the shared keyboard component
    // that types it (open whenever the search bar is active; Done/Back close
    // it back onto the bar, exactly as the bar's own Confirm reopens it — see
    // BrowseScreen::update_search), and whether the focus has moved down past
    // the bar into the results grid (search_row_/search_col_ then apply
    // instead).
    std::string query_;
    hui::ui::Keyboard keyboard_;
    bool keyboard_open_ = false;
    bool search_grid_ = false;
    int search_row_ = 0;
    int search_col_ = 0;
    // The whole #shopScroll block's scroll offset (the pills included, as in the
    // mockup); draw() keeps it just far enough to show whatever has the focus.
    mutable float scroll_ = 0.0f;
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

// Clair's fiche jeu ("la page d'un jeu seul"): the exact same page as
// Accueil/CategoryScreen - hero, carousel, title beside the cover, the same
// 5-cell row below (detail cell + the same 4 decorative stat cards, 3 pages,
// reusing DiscoverScreen::kCardCount/kCardRows), same carousel/cards zone
// navigation - just with no top nav and a single cover in the carousel (no
// side thumbnails: there's nothing else to scroll to). No visible action row
// of its own any more (Favoris/Réglages/Retour): those are decorative
// Square/Triangle hints like Accueil's own, and Cross starts the game instead
// of opening another page, since this already is one (the owner's 2026-12-31
// confirmation). Downloads, sources, storage and "About" (Géode's cinema
// sheets) aren't ported yet — show_about() is a no-op for now.
class GamePage final : public GamePageIface
{
  public:
    explicit GamePage(Context &context) : GamePageIface(context)
    {
    }
    void open(const std::string &game_id)
    {
        game_id_ = game_id;
        is_app_ = false;
        zone_ = Zone::carousel;
        card_row_ = 0;
        card_idx_ = 0;
    }
    // Applications (Netflix, Spotify, ...): the owner's 2026-12-31 request —
    // the same page as a real game's own, just permanently in reduced
    // carousel mode (no detail row, no toggle), fed from the tile's own
    // bundled art instead of a catalogue game. title: already translated.
    // index: 0-based into the 12 fixed app tiles, same order as
    // browse_looks.cpp's explorer_rows() builds them - used to find the
    // matching art (game_page.cpp). Replaces the old, now-retired,
    // AppPageScreen (same visual, this class draws it now).
    void open_app(std::string title, int index)
    {
        game_id_.clear();
        is_app_ = true;
        app_title_ = std::move(title);
        app_index_ = index;
        zone_ = Zone::carousel;
        card_row_ = 0;
        card_idx_ = 0;
    }
    // Not built yet (pending — no "About" layout in the locked mockup yet).
    void show_about()
    {
    }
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
    std::vector<hui::ui::Hint> hints() const override;

  private:
    enum class Zone : std::uint8_t { carousel, cards };
    std::string game_id_;
    int section_ = 1; // section::discover
    Zone zone_ = Zone::carousel;
    int card_row_ = 0; // 0..DiscoverScreen::kCardRows-1
    // -1: the slot-0 install/update/DLC column (install_btn_ picks which of
    // its 3 buttons, owner 2026-12-31 - same convention as Discover's own);
    // 0..DiscoverScreen::kCardCount-1: the real stat cards.
    int card_idx_ = 0;
    int install_btn_ = 0; // 0..2, only meaningful while card_idx_ == -1

    // Applications tile mode (open_app above), instead of a real game.
    bool is_app_ = false;
    std::string app_title_;
    int app_index_ = 0; // 0..11, into the 12 fixed app tiles

    // The screenshot/trailer viewer (Confirm on a page-1 media tile).
    MediaViewer viewer_;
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
    int log_version_ = 0; // bumped each reload_log(), so items()'s cache (diagnostics_view.cpp) knows the log changed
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
// Clair's Réglages: 6 categories (the shared SettingsSection — App's
// open_settings() takes one without knowing which theme is active) in a
// sidebar, each with a handful of rows in a white content panel, ported from
// the locked mockup. The dark theme's source/NAS picker, ntfy notifications,
// drive selection, separate TV-app/service update flow with a restart
// confirmation, motion/interface-theme options and detailed diagnostics
// aren't carried over here — confirmed with the owner (2026-12-30) that none
// of that is used any more.
class SettingsScreen final : public SettingsScreenIface
{
  public:
    using Section = SettingsSection;
    explicit SettingsScreen(Context &context) : SettingsScreenIface(context)
    {
    }
    void open(Section section, bool content = false) override
    {
        section_ = section;
        focus_ = content ? Zone::content : Zone::sidebar;
        row_ = 0;
        diag_open_ = false;
        // Same as Géode's own open()/close(): while Réglages is open, the
        // store reads the TV-app/service update status on every poll instead
        // of about once a minute, so the "Update" button's state (and the
        // real install, once it's ready) isn't working from stale data.
        ctx_.store.want_settings(true);
    }
    void close() override
    {
        ctx_.store.want_settings(false);
    }
    Section section() const
    {
        return section_;
    }
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override
    {
        return diag_open_; // keeps L1/R1 for itself while the log sheet is up
    }
    // Required by SettingsScreenIface; this page has no NAS/ntfy flow of its
    // own any more (see the class comment above), so these are no-ops except
    // for the diagnostics sheet, which this page does still have.
    void open_nas_address(std::string)
    {
    }
    void open_diagnostics()
    {
        diag_open_ = true;
    }
    void open_ntfy(std::string, std::string, bool)
    {
    }

  private:
    enum class Zone : std::uint8_t { sidebar, content };
    bool update_available() const;
    int max_row() const;                                   // the last row index of the current section
    void step(int row, int delta, Intent &intent);          // Left/Right on a row's own value
    void activate(int row, Intent &intent, Feedback &feedback); // Cross on a row (toggles, buttons)
    void draw_diag(Frame &frame) const;

    Section section_ = Section::catalogue;
    Zone focus_ = Zone::sidebar;
    int row_ = 0;
    bool diag_open_ = false;
    // Local-only placeholders: the mockup's Arrière-plan style and glow
    // colour aren't backed by anything yet — clair only renders its one
    // light look — so these just remember what was picked, with a toast
    // noting it has no effect yet (pending, confirmed with the owner
    // 2026-12-30). Same for the VPN toggle: no VPN backend exists.
    int background_ = 0; // Clair/Sombre/Dégradé/Dynamique
    int glow_ = 0;        // one of 6 swatches
    bool vpn_ = false;
};

// The whole app: top bar, tabs, the game page, status screens and dialogs.
class App final : public AppIface
{
  public:
    explicit App(Context &context);
    void update(const InputFrame &input, float dt, Feedback &feedback) override;
    void draw(Frame &frame) const override;
    // Preview and tests: jump straight to a place.
    void show_tab(int tab) override;
    // Preview and tests: the game updates (1) or the DLC (2) over the Library.
    void open_game_updates(int view) override;
    // The tabs the top bar shows, in order, then Search and App settings.
    std::vector<int> top_items() const override;
    // Crossbar, Cinema and Panorama: a section (section:: indices) by itself.
    void show_section(int section) override;
    void open_game(const std::string &game_id) override;
    void open_settings(SettingsSection section = SettingsSection::catalogue, bool content = false) override;
    SettingsScreenIface &settings() override
    {
        return settings_;
    }
    BrowseScreenIface &browse() override
    {
        return browse_;
    }
    int current_tab() const override
    {
        return tab_;
    }
    int current_section() const override { return section(); }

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
    // Opens a category browse over whichever section is current (Intent::Kind::open_category,
    // from an Explorer tile) - title already translated, key an ExplorerCell's own category field.
    void open_category(std::string title, std::string key);
    // An Applications tile that named no catalogue game (Intent::Kind::open_app_page,
    // from an Explorer tile) - title already translated, index its 0-based position
    // among the 12 fixed app tiles.
    void open_app_page(std::string title, int index);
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
    CategoryScreen category_;
    bool category_open_ = false; // the category browse is over whatever section/tab is current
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

// This theme's entry point: the one thing a theme registry (main.cpp, or a
// future settings-driven switch) needs to start Géode's App without naming
// its concrete type.
std::unique_ptr<AppIface> make_app(Context &context);

} // namespace orbit::clair
