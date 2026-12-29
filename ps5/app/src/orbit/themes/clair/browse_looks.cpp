// Orbit Store TV app - Clair's Boutique: drawing (browse.cpp owns state/input).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Explorer — the only one of the 4 pills built so far — is Géode's own
// Genres/Éditeur/Collections/Applications catalogue (the owner confirmed
// these already come bundled in the pkg as VitrineArt, and their fixed
// name/image mapping is Géode's kFixedGenres & co.; copied here rather than
// reused directly because Géode's own copies have internal linkage).
// Parcourir (reusing BrowseFilters/filter_options(), confirmed reusable),
// Favoris and Rechercher are still placeholders — each pill is selectable
// but its panel just says so for now.

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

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

// Exact figures from the locked mockup (--sel-left:4.2cqw, #shopScroll top:11.8%/
// bottom:7%, .shop-grid-6 gap:1.15cqw, .shop-section-title 1.85vw/800/margin-bottom
// 1.35cqw, .shop-section margin-bottom:2.8cqw, .genre-tile aspect-ratio:1/1), at
// 19.2 px per cqw/vw (1920x1080).
constexpr float kLeft = 4.2f * 19.2f;
constexpr float kRight = 4.2f * 19.2f;
constexpr float kScrollTop = 0.118f * 1080.0f;
constexpr float kScrollBottom = 1080.0f - 0.07f * 1080.0f;
constexpr int kCols = 6;
constexpr float kGap = 1.15f * 19.2f;                      // within-section row/column gap
constexpr float kCellW = (1920.0f - kLeft - kRight - kGap * (kCols - 1)) / kCols; // square tiles
constexpr float kTitleSize = 1.85f * 19.2f;
constexpr float kTitleBlockH = kTitleSize + 1.35f * 19.2f; // line-height:1, then margin-bottom
constexpr float kSectionGap = 2.8f * 19.2f;                // between one section's last row and the next title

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
            r.cells.push_back({genres[row * 6 + i], 1.0f, tr(genre_names[row * 6 + i])});
        rows.push_back(std::move(r));
    }

    // Éditeur: 3 wide banners, then a row of 6 icons.
    {
        ExplorerRow r;
        r.section_title = tr("Publisher");
        const VitrineImage *banners[3] = {&v.playstation_studios, &v.capcom, &v.ubisoft};
        const char *names[3] = {"PlayStation Studios", "Capcom", "Ubisoft"};
        for (int i = 0; i < 3; ++i)
            r.cells.push_back({banners[i], 2.0f, tr(names[i])});
        rows.push_back(std::move(r));
    }
    {
        ExplorerRow r;
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({&v.row[i], 1.0f, tr("Publisher")});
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
        for (int i = 0; i < 5; ++i)
            r.cells.push_back({tiles[i], i == 0 ? 2.0f : 1.0f, tr(names[i])});
        rows.push_back(std::move(r));
    }

    // Applications: 12 fixed tiles, 2 rows of 6.
    const VitrineImage *apps[12] = {&v.app_apple_tv, &v.app_canal_plus, &v.app_crunchyroll, &v.app_disney_plus,
                                    &v.app_hulu,      &v.app_netflix,    &v.app_peacock,      &v.app_plex,
                                    &v.app_prime_video, &v.app_spotify,  &v.app_twitch,       &v.app_youtube};
    const char *app_names[12] = {"Apple TV", "Canal+", "Crunchyroll", "Disney+", "Hulu", "Netflix",
                                 "Peacock",  "Plex",   "Prime Video", "Spotify", "Twitch", "YouTube"};
    for (int row = 0; row < 2; ++row)
    {
        ExplorerRow r;
        r.section_title = row == 0 ? tr("Applications") : std::string();
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({apps[row * 6 + i], 1.0f, tr(app_names[row * 6 + i])});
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
    float content_h = kPillsBlockH;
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

    // Scroll just enough to keep the focused pill or row inside the viewport, with
    // a little headroom above it (as the mockup's own scrollIntoView("nearest")).
    constexpr float kViewportH = kScrollBottom - kScrollTop;
    constexpr float kMargin = 24.0f;
    float focus_top = zone_ == Zone::pills || rows.empty()
                           ? 0.0f
                           : tile_y[static_cast<std::size_t>(std::clamp(explorer_row_, 0, static_cast<int>(rows.size()) - 1))];
    float focus_bottom = zone_ == Zone::pills ? kPillsHeight : focus_top + kCellW;
    float scroll = std::clamp(scroll_, 0.0f, std::max(0.0f, content_h - kViewportH));
    if (focus_top - kMargin < scroll)
        scroll = std::max(0.0f, focus_top - kMargin);
    else if (focus_bottom + kMargin > scroll + kViewportH)
        scroll = focus_bottom + kMargin - kViewportH;
    scroll = std::clamp(scroll, 0.0f, std::max(0.0f, content_h - kViewportH));
    scroll_ = scroll;

    list.push_clip({0.0f, kScrollTop, 1920.0f, kViewportH});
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
            list.bordered_rect(pill.inset(-3.0f), kPillsHeight * 0.5f + 3.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
        ui::text(list, type.semibold, tr(kSubTabs[i].label), pill.cx(), pill.cy() + kPillsSize * 0.35f, kPillsSize,
                  active ? Color::rgb(0xffffff) : Color::rgb(kInk), Align::center);
        x += pill_widths[i] + kPillsGap;
    }

    if (sub_tab_ != kExplorer)
    {
        // Parcourir/Favoris/Rechercher: not built yet (pending — see the project notes).
        const char *note = sub_tab_ == kParcourir
                                ? "Browse, with the full set of filters, is coming next."
                                : sub_tab_ == kFavoris ? "Favourites are coming next."
                                                       : "Search is coming next.";
        ui::text(list, type.regular, tr(note), 960.0f, base + kPillsHeight + 60.0f, 28.0f, Color::rgb(kInk3),
                  Align::center);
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
                ui::art_shadow(list, tile, 6.0f);
            if (cell.image != nullptr && cell.image->valid())
                ui::image_cover(list, cell.image->texture, cell.image->width, cell.image->height, tile,
                                Color::rgb(0xffffff), 6.0f);
            else
                list.rounded_rect(tile, 6.0f, Color::rgb(0xffffff));
            if (on)
                list.bordered_rect(tile.inset(-2.0f), 8.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
            cx += w + kGap;
        }
    }
    list.pop_clip();
}

} // namespace orbit::clair
