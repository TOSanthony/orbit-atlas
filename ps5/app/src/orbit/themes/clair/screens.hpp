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

// Developer, publisher, genres, modes and rating of a game, as label/value pairs (game_page.cpp).
std::vector<std::pair<std::string, std::string>> game_info_pairs(const Game &game);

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
    int card_idx_ = 0; // 0..kCardCount-1
};

// Clair's Boutique: a top row of 4 pills (Explorer/Parcourir/Favoris/Rechercher,
// the locked mockup's own names) over one of four panels. Explorer — the only
// one built so far — is the Genres/Éditeur/Collections/Applications catalogue,
// reusing the exact same fixed images and data (kFixedGenres & co., moved here
// from Géode's discover_looks.cpp unchanged) that Géode's own Home screen
// shows, per the owner's confirmation that these already come bundled in the
// pkg. Parcourir (BrowseFilters, reusing Géode's filter_options()/filter_order()
// logic — confirmed reusable, not yet wired here), Favoris and Rechercher are
// still placeholders: each pill is selectable and shows a short "to come" panel.
class BrowseScreen final : public BrowseScreenIface
{
  public:
    explicit BrowseScreen(Context &context, bool addons = false, bool apps = false)
        : BrowseScreenIface(context)
    {
        (void)addons;
        (void)apps;
    }
    void focus() override {}
    void retranslate() override {}
    Intent update(const InputFrame &input, float dt, Feedback &feedback, bool focused) override;
    void draw(Frame &frame, bool focused) const override;
    std::vector<hui::ui::Hint> hints() const override;
    bool modal() const override { return false; }
    bool page(int) override { return false; }
    bool hints_high() const override { return false; }
    void return_to(const std::string &) override {}
    // Rechercher isn't wired up yet; for now this only switches to its pill.
    void open_search_section() override { sub_tab_ = kRechercher; zone_ = Zone::content; }
    void set_query(const std::string &) override {}
    const BrowseFilters &filters() const override { return filters_; }

    static constexpr int kExplorer = 0;
    static constexpr int kParcourir = 1;
    static constexpr int kFavoris = 2;
    static constexpr int kRechercher = 3;
    static constexpr int kSubTabCount = 4;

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
    };
    struct ExplorerRow
    {
        std::string section_title; // shown above the row's first line only; empty otherwise
        std::vector<ExplorerCell> cells;
    };
    std::vector<ExplorerRow> explorer_rows() const;

    Zone zone_ = Zone::pills;
    int sub_tab_ = kExplorer;
    int explorer_row_ = 0;
    int explorer_col_ = 0;
    BrowseFilters filters_; // not wired up yet; set_prefs_path/filters() keep the interface satisfied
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

class GamePage final : public GamePageIface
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
    enum class Slot : std::uint8_t { primary, favourite, about, source, drive,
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
class SettingsScreen final : public SettingsScreenIface
{
  public:
    // The categories are shared across themes (orbit::SettingsSection,
    // screen.hpp): App's open_settings() takes one without knowing which
    // theme's SettingsScreen is active.
    using Section = SettingsSection;
    explicit SettingsScreen(Context &context);
    // Opens on a section; content puts the focus inside it at once.
    void open(Section section, bool content = false) override;
    void close() override;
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
        interface_theme, // index: orbit::theme_choice entry; applies the next time the app starts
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

// This theme's entry point: the one thing a theme registry (main.cpp, or a
// future settings-driven switch) needs to start Géode's App without naming
// its concrete type.
std::unique_ptr<AppIface> make_app(Context &context);

} // namespace orbit::clair
