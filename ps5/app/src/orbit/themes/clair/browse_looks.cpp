// Orbit Store TV app - Clair's Boutique: drawing (browse.cpp owns state/input).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Explorer — the only one of the 4 pills built so far — is Géode's own
// Genres/Éditeur/Collections/Applications catalogue (the owner confirmed
// these already come bundled in the pkg as VitrineArt, and their fixed
// name/image mapping is Géode's kFixedGenres & co.; copied here rather than
// reused directly because Géode's own copies have internal linkage).
// Parcourir (reusing BrowseFilters/filter_options(), confirmed reusable) and
// Favoris (owner, 2026-12-30: the same grid, 6 wide and with no sidebar, over
// every favourited game) are both built now; Rechercher is still its own
// keypad-driven grid below.

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/icons.hpp"

#include <algorithm>
#include <array>

namespace orbit::clair
{
namespace
{

using hui::gfx::Align;
using hui::gfx::BackdropMode;
using hui::gfx::Color;
using Rect = ui::Rect;

constexpr std::uint32_t kBg = 0xeef0f2;
constexpr std::uint32_t kInk = 0x111111;
constexpr std::uint32_t kInk3 = 0x555555;
constexpr std::uint32_t kAccent = 0x4893df;

// Rechercher's keypad: the label shown for one of the shared keyboard
// component's keys - its own draw() has an equivalent internal to it, not
// reusable here since this file hand-draws the keys as Clair's own white
// cards (see the kRechercher block of BrowseScreen::draw()).
std::string keyboard_key_label(const hui::ui::Keyboard &keys, int row, int col, const hui::ui::KeyboardKey &key)
{
    if (!key.label.empty())
        return key.label;
    switch (key.kind)
    {
    case hui::ui::KeyKind::character:
        return keys.shift() != hui::ui::KeyboardShift::off && !key.shifted.empty() ? key.shifted : key.text;
    case hui::ui::KeyKind::space:
        return keys.style.space_label;
    case hui::ui::KeyKind::shift:
    case hui::ui::KeyKind::backspace:
        // Drawn as strokes (draw_keyboard_icon below), not text - the clair
        // font has no glyph for either symbol, which showed as "?" (owner,
        // 2027-01-01).
        return std::string();
    case hui::ui::KeyKind::done:
        return keys.style.done_label;
    case hui::ui::KeyKind::layout:
    {
        // Shows the layout a press would switch to (as real keyboards do:
        // "#+=" while on letters, "abc" while on symbols).
        const std::vector<hui::ui::KeyboardLayout> &layouts = keys.layouts();
        if (layouts.empty())
            return std::string();
        const std::size_t next = (static_cast<std::size_t>(keys.layout()) + 1) % layouts.size();
        return layouts[next].name;
    }
    }
    (void)row;
    (void)col;
    return std::string();
}

// Shift and ⌫, drawn from strokes so every key shows correctly whatever the
// font covers - the same shapes the shared keyboard component's own generic
// draw() uses internally for these two (keyboard.cpp's draw_icon(), private
// to that file, so copied here rather than by reference) (owner, 2027-01-01:
// this is why Géode's own keyboard never showed "?" for them).
void draw_keyboard_icon(hui::gfx::DrawList &list, hui::ui::KeyKind kind, float cx, float cy, float s, Color ink,
                        float armed, float locked)
{
    const float pen = std::max(2.5f, s * 0.11f);
    if (kind == hui::ui::KeyKind::shift)
    {
        const Rect head{cx - s * 0.42f, cy - s * 0.5f, s * 0.84f, s * 0.54f};
        list.triangle(head, ink, pen);
        list.triangle(head, ink.with_alpha(armed));
        list.line(cx, cy + s * 0.08f, cx, cy + s * 0.26f, s * 0.2f, ink.with_alpha(0.4f + 0.6f * armed));
        list.line(cx - s * 0.3f, cy + s * 0.5f, cx + s * 0.3f, cy + s * 0.5f, pen, ink.with_alpha(locked));
    }
    else if (kind == hui::ui::KeyKind::backspace)
    {
        list.line(cx - s * 0.5f, cy, cx + s * 0.5f, cy, pen, ink);
        list.line(cx - s * 0.5f, cy, cx - s * 0.16f, cy - s * 0.32f, pen, ink);
        list.line(cx - s * 0.5f, cy, cx - s * 0.16f, cy + s * 0.32f, pen, ink);
    }
}

// Exact figures from the locked mockup (--sel-left:4.2cqw, #shopScroll top:11.8%/
// bottom:7%, .shop-grid-6 gap:1.15cqw, .shop-section-title 1.85vw/800/margin-bottom
// 1.35cqw, .shop-section margin-bottom:2.8cqw, .genre-tile aspect-ratio:1/1), at
// 19.2 px per cqw/vw (1920x1080).
constexpr float kLeft = 4.2f * 19.2f;
constexpr float kRight = 4.2f * 19.2f;
constexpr float kScrollTop = 0.118f * 1080.0f;
// Stop at the shared bottom margin (owner, 2026-12-30): it used to reach
// 1004.4 (1080 - 7%), well past the margin's own top at 972, so the last
// row's bottom 32px scrolled in only to be covered by the margin band drawn
// over it afterwards (looking cut off, not merely unreachable).
constexpr float kScrollBottom = ui::kContentBottom;
constexpr int kCols = 6;
constexpr float kGap = 1.15f * 19.2f;                      // within-section row/column gap
constexpr float kCellW = (1920.0f - kLeft - kRight - kGap * (kCols - 1)) / kCols; // square tiles
constexpr float kTitleSize = 1.85f * 19.2f;
constexpr float kTitleBlockH = kTitleSize + 1.35f * 19.2f; // line-height:1, then margin-bottom
constexpr float kSectionGap = 2.8f * 19.2f;                // between one section's last row and the next title
// Room below the last row for its own selection shadow (owner, 2026-12-30):
// without it, scrolling stopped with the last row's bottom flush against the
// margin's top, so a focused tile there showed no shadow at all - clipped
// away along with the margin band drawn over it.
constexpr float kBottomShadowPad = 24.0f;

// ---- Rechercher: search bar, AZERTY+digits keypad, results grid ----
// (the results grid reuses kCols/kGap/kCellW above — kCols must equal
// BrowseScreen::kSearchCols, kept equal by hand).
constexpr float kBarH = 56.0f;
constexpr float kBarGap = 28.0f;    // bar -> keypad
constexpr float kKeyGap = 10.0f;
constexpr float kKeyH = 62.0f;
constexpr float kKeypadGap = 32.0f; // keypad -> results header (only shown once query_ isn't empty)
constexpr float kHeaderH = 1.6f * 19.2f + 16.0f;
constexpr float kResultTitleGap = 10.0f;
constexpr float kResultTitleH = 24.0f;

// ---- Parcourir: a 5-wide grid, same tile size/spacing as Explorer/Rechercher's
// own kCellW/kGap - the 6th column's width and position go to the "Filtres"
// sidebar instead of a 6th tile (the owner's 2026-12-30 request, matching their
// own reference screenshot). Each tile's row is as tall as Rechercher's own
// (cover + its title-ID bar), and the grid is introduced by a "Jeux (N)" header
// the same size as Rechercher's "Results for..." one.
constexpr int kParcourirCols = 5;
constexpr float kParcourirSidebarX = kLeft + static_cast<float>(kParcourirCols) * (kCellW + kGap);
constexpr float kParcourirSidebarW = kCellW;
constexpr float kParcourirHeaderH = kHeaderH;
constexpr float kParcourirRowH = kCellW + kResultTitleGap + kResultTitleH;
// The sidebar's own padding/row metrics (owner, 2026-12-30: "Filtres et tri"
// title, a Sort button, then Plateforme/PEGI/Genre checkboxes, all shown at
// once) - not from the mockup's CSS (no locked spec for this panel beyond the
// reference screenshot), chosen to read clearly at this panel's width
// (kParcourirSidebarW, a single grid column). These are the *nominal* sizes:
// the panel always spans kScrollTop..kScrollBottom and never scrolls on its
// own, so draw_clair_boutique scales every one of them down together (never
// up) by whatever factor keeps the whole stack - however many PEGI ratings
// or genres the catalogue happens to have - inside that fixed height.
constexpr float kSidebarPadV = 20.0f;
constexpr float kSidebarPadH = 20.0f;
constexpr float kSidebarTitleSize = 22.0f;
constexpr float kSidebarTitleGap = 16.0f;
constexpr float kSidebarSortH = 40.0f;
constexpr float kSidebarSortGap = 18.0f;
constexpr float kSidebarGroupGap = 14.0f;
constexpr float kSidebarGroupTitleSize = 15.0f;
constexpr float kSidebarGroupTitleH = 22.0f;
constexpr float kSidebarRowH = 32.0f;
constexpr float kSidebarRowGap = 6.0f;
constexpr float kSidebarCheckSize = 20.0f;

// ---- the 4 pills (shop-top-buttons: gap 1.1cqw, margin-bottom 2.4cqw) ----
constexpr float kPillsSize = 0.98f * 19.2f;
constexpr float kPillsPadV = 0.65f * 19.2f;
constexpr float kPillsPadH = 1.85f * 19.2f;
constexpr float kPillsGap = 1.1f * 19.2f;
constexpr float kPillsHeight = kPillsSize * 1.2f + 2.0f * kPillsPadV;
constexpr float kPillsBlockH = kPillsHeight + 2.4f * 19.2f; // + margin-bottom, before the first section

// The 4 pills (Explorer/Parcourir/Favoris/Rechercher — the locked mockup's own names).
struct SubTab
{
    int id;
    const char *label; // tr()'d
};
constexpr std::array<SubTab, BrowseScreen::kSubTabCount> kSubTabs = {{
    {BrowseScreen::kExplorer, "Explorer"},
    {BrowseScreen::kParcourir, "Browse"},
    {BrowseScreen::kFavoris, "Favourites"},
    {BrowseScreen::kRechercher, "Search"},
}};

// Parcourir's "Filtres et tri" checkboxes (owner, 2026-12-30): black outline
// unchecked, filled kAccent blue with a white check mark when on - same idea
// as Géode's own draw_checkbox (discover_looks.cpp), in Clair's own black-
// on-white palette instead.
void draw_checkbox(hui::gfx::DrawList &list, const hui::ui::FontRef &font, const Rect &r, bool on)
{
    if (on)
        list.rounded_rect(r, r.w * 0.22f, Color::rgb(kAccent));
    else
        list.bordered_rect(r, r.w * 0.22f, {0, 0, 0, 0}, std::max(1.2f, r.w * 0.08f), Color::rgb(kInk));
    if (on)
        ui::text(list, font, "\xE2\x9C\x93", r.x + r.w * 0.2f, r.y + r.h * 0.78f, r.h * 0.62f,
                 Color::rgb(0xffffff)); // a checkmark
}

} // namespace

std::vector<BrowseScreen::ExplorerRow> BrowseScreen::explorer_rows() const
{
    std::vector<ExplorerRow> rows;
    const VitrineArt &v = ctx_.vitrine;

    // Genres: the same 12 fixed tiles as Géode's Home, 2 rows of 6.
    const VitrineImage *genres[12] = {&v.action, &v.arcade, &v.driving,    &v.fighting, &v.horror, &v.kids,
                                      &v.party,  &v.platform, &v.rpg,       &v.shooter,  &v.simulation, &v.sports};
    const char *genre_names[12] = {"Action",   "Arcade",   "Driving & Racing", "Fighting", "Horror", "Kids & Family",
                                   "Party, Music & Dance", "Platform", "RPG", "Shooter", "Simulation", "Sports"};
    for (int row = 0; row < 2; ++row)
    {
        ExplorerRow r;
        r.section_title = row == 0 ? tr("Genres") : std::string();
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({genres[row * 6 + i], 1.0f, tr(genre_names[row * 6 + i]),
                               std::string("genre:") + genre_names[row * 6 + i]});
        rows.push_back(std::move(r));
    }

    // Éditeur: 3 wide banners, then a row of 6 icons.
    {
        ExplorerRow r;
        r.section_title = tr("Publisher");
        const VitrineImage *banners[3] = {&v.playstation_studios, &v.capcom, &v.ubisoft};
        const char *names[3] = {"PlayStation Studios", "Capcom", "Ubisoft"};
        // Same match phrases as Géode's own kFixedPublishers (discover_looks.cpp there), against
        // a game's own publisher/publishers fields (category.cpp's category_match()).
        const char *matches[3] = {
            ("sony interactive entertainment|playstation studios|naughty dog|insomniac|sucker punch|guerrilla|"
             "santa monica studio|media molecule|polyphony digital|team asobi|bluepoint"),
            "capcom", "ubisoft"};
        for (int i = 0; i < 3; ++i)
            r.cells.push_back({banners[i], 2.0f, tr(names[i]), std::string("publisher:") + matches[i]});
        rows.push_back(std::move(r));
    }
    {
        // These 6 icons are still plain placeholder art (vitrine_art.hpp), not each
        // publisher's own logo, but they're real, distinct publishers now rather than
        // all generically labelled "Publisher" (owner, 2026-12-30) - same 6 as Géode's
        // own kFixedPublishers, indices 3-8, so Explorer opens the same games Géode's
        // "Voir tout" would for each one.
        ExplorerRow r;
        const char *names[6] = {"Rockstar Games", "EA", "Xbox Game Studios", "Square Enix", "2K",
                                "Bandai Namco Entertainment"};
        const char *matches[6] = {"rockstar", "electronic arts|ea sports",
                                  "xbox game studios|microsoft studios|microsoft game studios|bethesda|mojang",
                                  "square enix", "2k games|2k sports|take-two|2k",
                                  "bandai namco entertainment|bandai namco|namco"};
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({&v.row[i], 1.0f, tr(names[i]), std::string("publisher:") + matches[i]});
        rows.push_back(std::move(r));
    }

    // Collections: like the mockup's own row (1 wide banner + 4 square cards,
    // filling the 6-column grid exactly, as Éditeur's banner row does) — the
    // first franchise card is drawn wide instead of as a 6th plain square.
    {
        ExplorerRow r;
        r.section_title = tr("Collections");
        const VitrineImage *tiles[5] = {&v.nfs, &v.lego, &v.call_of_duty, &v.assassins_creed, &v.resident_evil};
        const char *names[5] = {"Need for Speed", "LEGO", "Call of Duty", "Assassin's Creed", "Resident Evil"};
        // Same apostrophe-free match phrases as Géode's own kFixedCollections (discover_looks.cpp
        // there), looked for in a game's own title (category.cpp's category_match()).
        const char *matches[5] = {"need for speed", "lego", "call of duty", "assassins creed", "resident evil"};
        for (int i = 0; i < 5; ++i)
            r.cells.push_back({tiles[i], i == 0 ? 2.0f : 1.0f, tr(names[i]), std::string("collection:") + matches[i]});
        rows.push_back(std::move(r));
    }

    // Applications: 12 fixed tiles, 2 rows of 6. Confirming one always opens
    // AppPageScreen, this tile's own page - never a catalogue game, even one
    // of the same name (owner, 2026-12-30) - matches Géode's own kFixedApps
    // (discover_looks.cpp there, internal linkage, so not reusable directly).
    const VitrineImage *apps[12] = {&v.app_apple_tv, &v.app_canal_plus, &v.app_crunchyroll, &v.app_disney_plus,
                                    &v.app_hulu,      &v.app_netflix,    &v.app_peacock,      &v.app_plex,
                                    &v.app_prime_video, &v.app_spotify,  &v.app_twitch,       &v.app_youtube};
    const char *app_names[12] = {"Apple TV", "Canal+", "Crunchyroll", "Disney+", "Hulu", "Netflix",
                                 "Peacock",  "Plex",   "Prime Video", "Spotify", "Twitch", "YouTube"};
    // Kept in the cell's own category string below for parity with the other
    // kinds (genre:/publisher:/collection: also carry a matching key), though
    // browse.cpp's confirm handler no longer reads it.
    const char *app_matches[12] = {"apple tv", "canal+", "crunchyroll", "disney+", "hulu", "netflix",
                                   "peacock",  "plex",   "prime video", "spotify", "twitch", "youtube"};
    for (int row = 0; row < 2; ++row)
    {
        ExplorerRow r;
        r.section_title = row == 0 ? tr("Applications") : std::string();
        for (int i = 0; i < 6; ++i)
        {
            const int index = row * 6 + i;
            r.cells.push_back({apps[index], 1.0f, tr(app_names[index]),
                               std::string("app:") + std::to_string(index) + ":" + app_matches[index]});
        }
        rows.push_back(std::move(r));
    }
    return rows;
}

void BrowseScreen::draw(Frame &frame, bool focused) const
{
    const ui::Type &type = ctx_.type;
    hui::gfx::DrawList &list = frame.scene;

    frame.backdrop.mode = BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    draw_clair_top_nav(list, type, 1);

    // ---- the whole content (the 4 pills, then the sections) scrolls as one block,
    // exactly like #shopScroll in the mockup (the pills are its first child, not a
    // fixed header) ----
    float pill_widths[kSubTabs.size()];
    float pills_total = 0.0f;
    for (std::size_t i = 0; i < kSubTabs.size(); ++i)
    {
        pill_widths[i] = type.semibold.measure(tr(kSubTabs[i].label), kPillsSize) + 2.0f * kPillsPadH;
        pills_total += pill_widths[i] + (i > 0 ? kPillsGap : 0.0f);
    }

    const std::vector<ExplorerRow> rows = sub_tab_ == kExplorer ? explorer_rows() : std::vector<ExplorerRow>();
    std::vector<float> title_y(rows.size()), tile_y(rows.size());
    const std::vector<const Game *> results = sub_tab_ == kRechercher ? search_results() : std::vector<const Game *>();
    const int search_rows =
        results.empty() ? 0 : (static_cast<int>(results.size()) + kCols - 1) / kCols;
    // The shared keyboard's own current layout can have a different row count
    // than the old hand-rolled 4-row grid (letters()/letters_azerty()/
    // symbols() all have 5: 4 character rows, then Shift/#+=/Space/⌫/Done).
    const std::vector<hui::ui::KeyboardLayout> &key_layouts = keyboard_.layouts();
    const std::size_t key_rows_n = key_layouts.empty() ? 0 : key_layouts[static_cast<std::size_t>(keyboard_.layout())].rows.size();
    std::vector<float> key_row_y(key_rows_n, 0.0f);
    std::vector<float> search_tile_y(static_cast<std::size_t>(search_rows));
    float bar_y = 0.0f, header_y = 0.0f;

    const std::vector<const Game *> parcourir_games =
        sub_tab_ == kParcourir ? parcourir_results() : std::vector<const Game *>();
    const int parcourir_rows_n =
        parcourir_games.empty() ? 0 : (static_cast<int>(parcourir_games.size()) + kParcourirCols - 1) / kParcourirCols;
    std::vector<float> parcourir_tile_y(static_cast<std::size_t>(parcourir_rows_n));
    float parcourir_header_y = 0.0f;

    // ---- Favoris: the same grid again, kCols (6) wide instead of Parcourir's
    // 5 - no sidebar, so it reuses kCellW/kGap exactly as Explorer/Rechercher's
    // own 6-wide grids do, not a size of its own (owner, 2026-12-30) ----
    const std::vector<const Game *> favoris_games =
        sub_tab_ == kFavoris ? favoris_results() : std::vector<const Game *>();
    const int favoris_rows_n =
        favoris_games.empty() ? 0 : (static_cast<int>(favoris_games.size()) + BrowseScreen::kFavorisCols - 1) /
                                         BrowseScreen::kFavorisCols;
    std::vector<float> favoris_tile_y(static_cast<std::size_t>(favoris_rows_n));
    float favoris_header_y = 0.0f;

    float content_h = kPillsBlockH;
    if (sub_tab_ == kExplorer)
    {
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            if (i > 0)
                content_h += rows[i].section_title.empty() ? kGap : kSectionGap;
            if (!rows[i].section_title.empty())
            {
                title_y[i] = content_h;
                content_h += kTitleBlockH;
            }
            tile_y[i] = content_h;
            content_h += kCellW;
        }
    }
    else if (sub_tab_ == kRechercher)
    {
        bar_y = content_h;
        content_h += kBarH + kBarGap;
        if (keyboard_open_)
        {
            for (std::size_t r = 0; r < key_rows_n; ++r)
            {
                key_row_y[r] = content_h;
                content_h += kKeyH;
                if (r + 1 < key_rows_n)
                    content_h += kKeyGap;
            }
        }
        if (!query_.empty())
        {
            content_h += kKeypadGap;
            header_y = content_h;
            content_h += kHeaderH;
            for (int r = 0; r < search_rows; ++r)
            {
                search_tile_y[static_cast<std::size_t>(r)] = content_h;
                content_h += kCellW + kResultTitleGap + kResultTitleH;
                if (r < search_rows - 1)
                    content_h += kGap;
            }
        }
    }
    else if (sub_tab_ == kParcourir)
    {
        parcourir_header_y = content_h;
        content_h += kParcourirHeaderH;
        for (int r = 0; r < parcourir_rows_n; ++r)
        {
            parcourir_tile_y[static_cast<std::size_t>(r)] = content_h;
            content_h += kParcourirRowH;
            if (r < parcourir_rows_n - 1)
                content_h += kGap;
        }
    }
    else if (sub_tab_ == kFavoris)
    {
        favoris_header_y = content_h;
        content_h += kParcourirHeaderH; // same header style as Parcourir's own "Jeux (N)"
        for (int r = 0; r < favoris_rows_n; ++r)
        {
            favoris_tile_y[static_cast<std::size_t>(r)] = content_h;
            content_h += kParcourirRowH; // same row height: cover + title line below it
            if (r < favoris_rows_n - 1)
                content_h += kGap;
        }
    }
    content_h += kBottomShadowPad;

    // Scroll just enough to keep the focused pill/row/key/result inside the
    // viewport, with a little headroom above it (as the mockup's own
    // scrollIntoView("nearest")).
    constexpr float kViewportH = kScrollBottom - kScrollTop;
    constexpr float kMargin = 24.0f;
    float focus_top = 0.0f;
    float focus_bottom = kPillsHeight;
    if (zone_ != Zone::pills)
    {
        if (sub_tab_ == kExplorer && !rows.empty())
        {
            const std::size_t row = static_cast<std::size_t>(std::clamp(explorer_row_, 0, static_cast<int>(rows.size()) - 1));
            // When this row carries its own section title (Genres, Applications,
            // ...), scroll it - not just the tile row below it - into view: the
            // title sits above tile_y, so stopping at the tile's own margin left
            // the title above the clip, cut off (owner, 2026-12-30).
            focus_top = rows[row].section_title.empty() ? tile_y[row] : title_y[row];
            focus_bottom = tile_y[row] + kCellW;
        }
        else if (sub_tab_ == kRechercher)
        {
            if (!search_grid_ && !keyboard_open_)
            {
                // Focus sits on the (closed) search bar itself.
                focus_top = bar_y;
                focus_bottom = bar_y + kBarH;
            }
            else if (!search_grid_)
            {
                const int row = std::clamp(keyboard_.focus_row(), 0, static_cast<int>(key_rows_n) - 1);
                focus_top = key_row_y[static_cast<std::size_t>(row)];
                focus_bottom = focus_top + kKeyH;
            }
            else if (search_rows > 0)
            {
                focus_top = search_tile_y[static_cast<std::size_t>(std::clamp(search_row_, 0, search_rows - 1))];
                focus_bottom = focus_top + kCellW + kResultTitleGap + kResultTitleH;
            }
        }
        else if (sub_tab_ == kParcourir)
        {
            // The sidebar (parcourir_in_filters_) sits beside the grid, not
            // below it, so its own focus keeps whichever grid row the user
            // last left - same idea as Explorer leaving a row's scroll alone
            // while its tile carries no focus ring.
            if (parcourir_rows_n > 0)
            {
                const int row = std::clamp(parcourir_row_, 0, parcourir_rows_n - 1);
                focus_top = parcourir_tile_y[static_cast<std::size_t>(row)];
                focus_bottom = focus_top + kParcourirRowH;
            }
        }
        else if (sub_tab_ == kFavoris)
        {
            if (favoris_rows_n > 0)
            {
                const int row = std::clamp(favoris_row_, 0, favoris_rows_n - 1);
                focus_top = favoris_tile_y[static_cast<std::size_t>(row)];
                focus_bottom = focus_top + kParcourirRowH;
            }
        }
    }
    float scroll = std::clamp(scroll_, 0.0f, std::max(0.0f, content_h - kViewportH));
    if (focus_top - kMargin < scroll)
        scroll = std::max(0.0f, focus_top - kMargin);
    else if (focus_bottom + kMargin > scroll + kViewportH)
        scroll = focus_bottom + kMargin - kViewportH;
    scroll = std::clamp(scroll, 0.0f, std::max(0.0f, content_h - kViewportH));
    scroll_ = scroll;

    // A little headroom above the content's own top (owner, 2026-12-30): the
    // focused pill's selector ring bleeds outward past the pill itself (see
    // below), and with no slack here the clip cut straight across its top
    // edge whenever the pills sit unscrolled at kScrollTop (their usual spot).
    constexpr float kClipPad = 6.0f;
    list.push_clip({0.0f, kScrollTop - kClipPad, 1920.0f, kViewportH + kClipPad});
    const float base = kScrollTop - scroll;

    // The 4 pills.
    float x = 960.0f - pills_total * 0.5f;
    for (std::size_t i = 0; i < kSubTabs.size(); ++i)
    {
        const bool active = sub_tab_ == kSubTabs[i].id;
        const bool on = focused && zone_ == Zone::pills && static_cast<int>(i) == sub_tab_;
        const Rect pill{x, base, pill_widths[i], kPillsHeight};
        list.rounded_rect(pill, kPillsHeight * 0.5f, active ? Color::rgb(kInk) : Color::rgb(0x000000, 0.06f));
        if (on)
            // Same 6px selector as the grids (owner, 2026-12-30).
            list.bordered_rect(pill.inset(-5.0f), kPillsHeight * 0.5f + 5.0f, {0, 0, 0, 0}, 6.0f, Color::rgb(kAccent));
        ui::text(list, type.semibold, tr(kSubTabs[i].label), pill.cx(), pill.cy() + kPillsSize * 0.35f, kPillsSize,
                  active ? Color::rgb(0xffffff) : Color::rgb(kInk), Align::center);
        x += pill_widths[i] + kPillsGap;
    }

    if (sub_tab_ == kFavoris)
    {
        // The same grid as Parcourir's own, kFavorisCols (6) wide instead of
        // 5 and with no "Filtres" sidebar to make room for (owner, 2026-12-30):
        // every favourited game, Cross opens it, Triangle un-favourites it.
        ui::text(list, type.semibold, tr("Games ({count})", {{"count", std::to_string(favoris_games.size())}}),
                  kLeft, base + favoris_header_y + kTitleSize * 0.75f, kTitleSize, Color::rgb(kInk));
        for (std::size_t i = 0; i < favoris_games.size(); ++i)
        {
            const int r = static_cast<int>(i) / BrowseScreen::kFavorisCols;
            const int c = static_cast<int>(i) % BrowseScreen::kFavorisCols;
            const float y = base + favoris_tile_y[static_cast<std::size_t>(r)];
            if (y + kCellW < kScrollTop || y > kScrollBottom)
                continue;
            const Rect tile{kLeft + static_cast<float>(c) * (kCellW + kGap), y, kCellW, kCellW};
            const bool on = focused && zone_ == Zone::content && r == favoris_row_ && c == favoris_col_;
            draw_tile(ctx_, list, *favoris_games[i], tile, on ? 1.0f : 0.0f, 0.0f, 1.0f);
            if (favoris_games[i]->platform != "ps4")
            {
                const Rect badge{tile.x + 10, tile.y + 10, 58, 29};
                list.rounded_rect(badge, 7, Color::rgb(0x141414));
                ui::text(list, type.medium, "PS5", badge.cx(), badge.y + 20, 16, Color::rgb(0xffffff), Align::center);
            }
            draw_favourite_heart(ctx_, list, *favoris_games[i], tile, 1.0f, 1.0f);
            ui::text_fit(list, type.regular, favoris_games[i]->title, tile.x,
                         tile.y + kCellW + kResultTitleGap + 14.0f, 14.0f, kCellW, Color::rgb(kInk3));
        }
        list.pop_clip();
        return;
    }

    if (sub_tab_ == kParcourir)
    {
        ui::text(list, type.semibold, tr("Games ({count})", {{"count", std::to_string(parcourir_games.size())}}),
                  kLeft, base + parcourir_header_y + kTitleSize * 0.75f, kTitleSize, Color::rgb(kInk));
        for (std::size_t i = 0; i < parcourir_games.size(); ++i)
        {
            const int r = static_cast<int>(i) / kParcourirCols;
            const int c = static_cast<int>(i) % kParcourirCols;
            const float y = base + parcourir_tile_y[static_cast<std::size_t>(r)];
            if (y + kCellW < kScrollTop || y > kScrollBottom)
                continue;
            const Rect tile{kLeft + static_cast<float>(c) * (kCellW + kGap), y, kCellW, kCellW};
            const bool on = focused && zone_ == Zone::content && !parcourir_in_filters_ && r == parcourir_row_ &&
                             c == parcourir_col_;
            draw_tile(ctx_, list, *parcourir_games[i], tile, on ? 1.0f : 0.0f, 0.0f, 1.0f);
            // Same convention as Rechercher's own grid: badge every tile with
            // its platform, and show its name underneath (the owner's
            // 2026-12-30 request: the title, not its PPSA/CUSA code).
            if (parcourir_games[i]->platform != "ps4")
            {
                const Rect badge{tile.x + 10, tile.y + 10, 58, 29};
                list.rounded_rect(badge, 7, Color::rgb(0x141414));
                ui::text(list, type.medium, "PS5", badge.cx(), badge.y + 20, 16, Color::rgb(0xffffff), Align::center);
            }
            // Same heart as Favoris' own grid (owner, 2026-12-30): Triangle
            // toggles it on whichever cover has the focus here.
            draw_favourite_heart(ctx_, list, *parcourir_games[i], tile, 1.0f, 1.0f);
            ui::text_fit(list, type.regular, parcourir_games[i]->title, tile.x,
                         tile.y + kCellW + kResultTitleGap + 14.0f, 14.0f, kCellW, Color::rgb(kInk3));
        }

        // ---- the "Filtres et tri" sidebar (owner, 2026-12-30: ported from
        // Géode's own Explorer "Filtres" panel - discover_looks.cpp's
        // geode_filter_rows()/draw_checkbox - Plateforme/PEGI/Genre checkboxes
        // and a Sort button, all shown at once instead of one category paged
        // at a time), in the 6th column's own place - fixed in place while the
        // grid scrolls under it, not following `base` (which the grid's own
        // scroll offsets). The panel spans the whole visible height
        // (kScrollTop..kScrollBottom, never its own scroll) so its content can
        // sit vertically centred in it; every size below is shrunk together
        // (never grown) by `scale` so the full stack - however many PEGI
        // ratings or genres the catalogue has - always fits without needing a
        // scrollbar of its own (the owner's follow-up 2026-12-30 request). ----
        const std::vector<ParcourirFilterRow> rows = parcourir_filter_rows();
        const Rect panel{kParcourirSidebarX, kScrollTop, kParcourirSidebarW, kScrollBottom - kScrollTop};
        // Same background colour as the rest of the screen, not a plain
        // white card (owner, 2027-01-01: the white panel stood out against
        // kBg everywhere else).
        list.rounded_rect(panel, 18.0f, Color::rgb(kBg));

        float natural_h =
            kSidebarPadV * 2.0f + kSidebarTitleSize + kSidebarTitleGap + kSidebarSortH + kSidebarSortGap;
        int last_group = -1;
        for (const ParcourirFilterRow &row : rows)
        {
            if (row.group != last_group)
            {
                natural_h += kSidebarGroupGap + kSidebarGroupTitleH;
                last_group = row.group;
            }
            natural_h += kSidebarRowH + kSidebarRowGap;
        }
        const float scale = std::min(1.0f, panel.h / std::max(1.0f, natural_h));
        const float title_size = kSidebarTitleSize * scale;
        const float sort_h = kSidebarSortH * scale;
        const float group_title_size = kSidebarGroupTitleSize * scale;
        const float group_title_h = kSidebarGroupTitleH * scale;
        const float row_h = kSidebarRowH * scale;
        const float row_gap = kSidebarRowGap * scale;
        const float check_size = kSidebarCheckSize * scale;
        const float pad_h = kSidebarPadH * scale;

        float py = panel.y + (panel.h - natural_h * scale) * 0.5f;
        ui::text(list, type.semibold, tr("Filters and sort"), panel.x + pad_h, py + title_size * 0.8f, title_size,
                  Color::rgb(kInk));
        py += title_size + kSidebarTitleGap * scale;

        // The Sort button: row 0 of the sidebar's own navigation, toggling
        // Titre A-Z / Titre Z-A (the owner's 2026-12-30 request).
        {
            const bool on_focus =
                focused && zone_ == Zone::content && parcourir_in_filters_ && parcourir_filter_row_ == 0;
            const Rect r{panel.x + pad_h, py, panel.w - 2.0f * pad_h, sort_h};
            if (on_focus)
                list.rounded_rect(r.inset(-3.0f), r.h * 0.5f + 3.0f, Color::rgb(kAccent, 0.12f));
            list.bordered_rect(r, r.h * 0.5f, {0, 0, 0, 0}, 1.5f, Color::rgb(kInk, on_focus ? 0.8f : 0.3f));
            const std::string sort_text = sort_label(filters_.sort == Sort::title_desc ? Sort::title_desc : Sort::title);
            const float fs = std::max(11.0f, 15.0f * scale);
            const float tw = type.medium.measure(sort_text, fs);
            ui::text(list, type.medium, sort_text, r.cx() - 6.0f * scale, r.cy() + fs * 0.33f, fs, Color::rgb(kInk),
                      Align::center);
            icons::draw(list, icons::Icon::chev_down, r.cx() + tw * 0.5f + 10.0f * scale, r.cy(),
                       std::max(8.0f, 12.0f * scale), Color::rgb(kInk), 2.0f);
        }
        py += sort_h + kSidebarSortGap * scale;

        last_group = -1;
        const float row_w = panel.w - 2.0f * pad_h;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const ParcourirFilterRow &row = rows[i];
            if (row.group != last_group)
            {
                py += kSidebarGroupGap * scale;
                const char *group_label =
                    row.group == BrowseScreen::kFilterGroupPlatform
                        ? "Platform"
                        : row.group == BrowseScreen::kFilterGroupPegi ? "PEGI" : "Genre";
                ui::text(list, type.semibold, tr(group_label), panel.x + pad_h, py + group_title_size * 0.85f,
                          group_title_size, Color::rgb(kInk3));
                py += group_title_h;
                last_group = row.group;
            }
            const Rect r{panel.x + pad_h, py, row_w, row_h};
            const bool is_focus = focused && zone_ == Zone::content && parcourir_in_filters_ &&
                                   parcourir_filter_row_ == static_cast<int>(i) + 1;
            if (is_focus)
                list.rounded_rect(r.inset(-3.0f), 8.0f, Color::rgb(kAccent, 0.12f));
            const Rect box{r.x, r.cy() - check_size * 0.5f, check_size, check_size};
            draw_checkbox(list, type.semibold, box, row.checked);
            const float label_size = std::max(10.0f, 15.0f * scale);
            ui::text_fit(list, type.regular, row.label, box.x + box.w + 10.0f * scale, r.cy() + label_size * 0.33f,
                         label_size, row_w - box.w - 10.0f * scale, Color::rgb(kInk));
            py += row_h + row_gap;
        }
        list.pop_clip();
        return;
    }

    if (sub_tab_ == kRechercher)
    {
        // The search bar + keypad sit in a centered 62%-wide column (the
        // locked mockup's .search-center-wrap: max-width:62%, margin:0 auto),
        // narrower than the full content width the results grid below uses —
        // confirmed against the user's own reference screenshot, where this
        // block measures ~62% of the content width, centered on the canvas.
        const float full_w = 1920.0f - kLeft - kRight;
        const float block_w = 0.62f * full_w;
        const float block_x = (1920.0f - block_w) / 2.0f;

        // ---- search bar ----
        const bool bar_focused = focused && zone_ == Zone::content && !search_grid_ && !keyboard_open_;
        const Rect bar{block_x, base + bar_y, block_w, kBarH};
        list.rounded_rect(bar, 14.0f, Color::rgb(0xf5f6f8));
        list.bordered_rect(bar, 14.0f, {0, 0, 0, 0}, bar_focused ? 2.5f : 2.0f, Color::rgb(bar_focused ? kAccent : 0xd5dbe3));
        // A plain magnifying glass (ring + handle), as elsewhere in clair (no
        // icon atlas is used by this theme's own screens — see game_page.cpp's
        // action dots) rather than pulling in icons.hpp just for this one glyph.
        list.ring(bar.x + 28.0f, bar.cy() - 3.0f, 8.0f, 2.2f, Color::rgb(kInk3));
        list.line(bar.x + 34.0f, bar.cy() + 3.0f, bar.x + 40.0f, bar.cy() + 9.0f, 2.2f, Color::rgb(kInk3));
        const float text_x = bar.x + 56.0f;
        if (query_.empty())
            ui::text(list, type.regular, tr("Search for a game\xE2\x80\xA6"), text_x, bar.cy() + 7.0f, 20.0f,
                      Color::rgb(0x8a8f98));
        else
        {
            const float w = ui::text(list, type.regular, query_, text_x, bar.cy() + 7.0f, 20.0f, Color::rgb(0x333333));
            if (focused && zone_ == Zone::content && !search_grid_ && keyboard_open_)
                list.rounded_rect({text_x + w + 2.0f, bar.cy() - 11.0f, 2.0f, 22.0f}, 1.0f, Color::rgb(kInk));
        }
        const std::string clear = tr("Clear");
        const float clear_w = type.semibold.measure(clear, 15.0f) + 2.0f * 18.0f;
        const Rect clear_btn{bar.x + bar.w - 16.0f - clear_w, bar.cy() - 18.0f, clear_w, 36.0f};
        list.rounded_rect(clear_btn, 18.0f, Color::rgb(kInk));
        ui::text(list, type.semibold, clear, clear_btn.cx(), clear_btn.cy() + 5.0f, 15.0f, Color::rgb(0xffffff),
                  Align::center);

        // ---- keypad: whichever of the shared keyboard's own layouts is
        // current (letters/AZERTY, or #+= after Layout) - Clair's own white
        // key cards, its rows/spans and focus/shift state (owner, 2027-01-01:
        // the same component and functions as Géode's own Search). ----
        if (keyboard_open_ && !key_layouts.empty())
        {
            const hui::ui::KeyboardLayout &layout = key_layouts[static_cast<std::size_t>(keyboard_.layout())];
            for (std::size_t r = 0; r < layout.rows.size(); ++r)
            {
                const float y = base + key_row_y[r];
                if (y + kKeyH < kScrollTop || y > kScrollBottom)
                    continue;
                const std::vector<hui::ui::KeyboardKey> &row = layout.rows[r];
                for (std::size_t c = 0; c < row.size(); ++c)
                {
                    const hui::ui::KeyboardKey &k = row[c];
                    const Rect cell = keyboard_.key_rect(static_cast<int>(r), static_cast<int>(c));
                    const Rect key{cell.x, y, cell.w, kKeyH};
                    const bool on = focused && zone_ == Zone::content && !search_grid_ &&
                                     static_cast<int>(r) == keyboard_.focus_row() && static_cast<int>(c) == keyboard_.focus_key();
                    const bool wide = k.kind != hui::ui::KeyKind::character;
                    list.rounded_rect(key, 6.0f, Color::rgb(0xffffff));
                    list.bordered_rect(key, 6.0f, {0, 0, 0, 0}, on ? 2.0f : 1.0f, Color::rgb(on ? kAccent : 0xe2e4e7));
                    if (k.kind == hui::ui::KeyKind::shift || k.kind == hui::ui::KeyKind::backspace)
                    {
                        const float armed = keyboard_.shift() != hui::ui::KeyboardShift::off ? 1.0f : 0.0f;
                        const float locked = keyboard_.shift() == hui::ui::KeyboardShift::lock ? 1.0f : 0.0f;
                        draw_keyboard_icon(list, k.kind, key.cx(), key.cy(), 24.0f, Color::rgb(kInk), armed, locked);
                    }
                    else
                        ui::text(list, type.semibold, keyboard_key_label(keyboard_, static_cast<int>(r), static_cast<int>(c), k),
                                  key.cx(), key.cy() + 7.0f, wide ? 17.0f : 19.0f, Color::rgb(kInk), Align::center);
                }
            }
        }

        // ---- results: only once something has been typed (as the locked mockup has it) ----
        if (!query_.empty())
        {
            ui::text(list, type.semibold,
                      tr("Results for \xC2\xAB{query}\xC2\xBB ({count})",
                         {{"query", query_}, {"count", std::to_string(results.size())}}),
                      kLeft, base + header_y + kTitleSize * 0.75f, kTitleSize, Color::rgb(kInk));
            for (std::size_t i = 0; i < results.size(); ++i)
            {
                const int r = static_cast<int>(i) / kCols;
                const int c = static_cast<int>(i) % kCols;
                const float y = base + search_tile_y[static_cast<std::size_t>(r)];
                if (y + kCellW < kScrollTop || y > kScrollBottom)
                    continue;
                const Rect tile{kLeft + static_cast<float>(c) * (kCellW + kGap), y, kCellW, kCellW};
                const bool on = focused && zone_ == Zone::content && search_grid_ && r == search_row_ && c == search_col_;
                draw_tile(ctx_, list, *results[i], tile, on ? 1.0f : 0.0f, 0.0f, 1.0f);
                // draw_tile only badges PS4 (the one exception elsewhere); the
                // reference screenshot badges every tile with its own platform,
                // so add the PS5 one here rather than changing that shared helper.
                if (results[i]->platform != "ps4")
                {
                    const Rect badge{tile.x + 10, tile.y + 10, 58, 29};
                    list.rounded_rect(badge, 7, Color::rgb(0x141414));
                    ui::text(list, type.medium, "PS5", badge.cx(), badge.y + 20, 16, Color::rgb(0xffffff),
                              Align::center);
                }
                // The owner's 2026-12-30 request: the game's name under the
                // cover, not its PPSA/CUSA title ID.
                ui::text_fit(list, type.regular, results[i]->title, tile.x, tile.y + kCellW + kResultTitleGap + 14.0f,
                             14.0f, kCellW, Color::rgb(kInk3));
            }
        }
        list.pop_clip();
        return;
    }

    // ---- Explorer: Genres / Éditeur / Collections / Applications, square tiles,
    // no text on the tile itself (the mockup's own tiles are plain colour/art; the
    // name only shows in a toast — see BrowseScreen::update) ----
    for (std::size_t row_i = 0; row_i < rows.size(); ++row_i)
    {
        const ExplorerRow &row = rows[row_i];
        const float y = base + tile_y[row_i];
        if (!row.section_title.empty())
            ui::text(list, type.semibold, row.section_title, kLeft, base + title_y[row_i] + kTitleSize * 0.9f, kTitleSize,
                      Color::rgb(kInk));
        if (y + kCellW < kScrollTop || y > kScrollBottom)
            continue;
        float cx = kLeft;
        for (std::size_t col_i = 0; col_i < row.cells.size(); ++col_i)
        {
            const ExplorerCell &cell = row.cells[col_i];
            const float w = kCellW * cell.width + kGap * (cell.width - 1.0f);
            const Rect tile{cx, y, w, kCellW};
            const bool on = focused && zone_ == Zone::content && static_cast<int>(row_i) == explorer_row_ &&
                             static_cast<int>(col_i) == explorer_col_;
            if (on)
                // Same deep relief as every other grid's selected tile
                // (owner, 2026-12-30): this used art_shadow, the plain
                // unconditional shadow every tile gets elsewhere (cn.cpp's
                // content stills), not the deeper one focus_ring gives a
                // selection.
                list.shadow({tile.x, tile.y + 12.0f, tile.w, tile.h}, 6.0f, 30.0f, Color::rgb(0x000000, 0.55f));
            if (cell.image != nullptr && cell.image->valid())
                ui::image_cover(list, cell.image->texture, cell.image->width, cell.image->height, tile,
                                Color::rgb(0xffffff), 6.0f);
            else
                list.rounded_rect(tile, 6.0f, Color::rgb(0xffffff));
            if (on)
                // 6px (owner, 2026-12-30) - this is now also the selector
                // Parcourir and Rechercher's own grids use (draw_tile,
                // views.cpp), and the Explorer/Browse/Favourites/Search pills
                // (browse_looks.cpp's own pill-row code).
                list.bordered_rect(tile.inset(-5.0f), 11.0f, {0, 0, 0, 0}, 6.0f, Color::rgb(kAccent));
            cx += w + kGap;
        }
    }
    list.pop_clip();
}

} // namespace orbit::clair
