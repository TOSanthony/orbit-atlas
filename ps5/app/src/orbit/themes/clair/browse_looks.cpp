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

constexpr float kLeft = 0.02f * 1920.0f;
constexpr float kRight = 0.02f * 1920.0f;
constexpr float kTop = 0.1f * 1080.0f; // under the top nav
constexpr int kCols = 6;
constexpr float kGap = 0.012f * 1920.0f;
constexpr float kCellW = (1920.0f - kLeft - kRight - kGap * (kCols - 1)) / kCols;
constexpr float kRowStep = kCellW + 60.0f; // the square + room for a section title above the next line
constexpr float kSectionTitleH = 46.0f;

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
    for (int row = 0; row < 2; ++row)
    {
        ExplorerRow r;
        r.section_title = row == 0 ? tr("Genres") : std::string();
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({genres[row * 6 + i], 1.0f});
        rows.push_back(std::move(r));
    }

    // Éditeur: 3 wide banners, then a row of 6 icons.
    {
        ExplorerRow r;
        r.section_title = tr("Publisher");
        const VitrineImage *banners[3] = {&v.playstation_studios, &v.capcom, &v.ubisoft};
        for (const VitrineImage *b : banners)
            r.cells.push_back({b, 2.0f});
        rows.push_back(std::move(r));
    }
    {
        ExplorerRow r;
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({&v.row[i], 1.0f});
        rows.push_back(std::move(r));
    }

    // Collections: the 5 fixed franchise cards, one row.
    {
        ExplorerRow r;
        r.section_title = tr("Collections");
        const VitrineImage *tiles[5] = {&v.nfs, &v.lego, &v.call_of_duty, &v.assassins_creed, &v.resident_evil};
        for (const VitrineImage *t : tiles)
            r.cells.push_back({t, 1.0f});
        rows.push_back(std::move(r));
    }

    // Applications: 12 fixed tiles, 2 rows of 6.
    const VitrineImage *apps[12] = {&v.app_apple_tv, &v.app_canal_plus, &v.app_crunchyroll, &v.app_disney_plus,
                                    &v.app_hulu,      &v.app_netflix,    &v.app_peacock,      &v.app_plex,
                                    &v.app_prime_video, &v.app_spotify,  &v.app_twitch,       &v.app_youtube};
    for (int row = 0; row < 2; ++row)
    {
        ExplorerRow r;
        r.section_title = row == 0 ? tr("Applications") : std::string();
        for (int i = 0; i < 6; ++i)
            r.cells.push_back({apps[row * 6 + i], 1.0f});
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

    // ---- the 4 pills (Explorer / Parcourir / Favoris / Rechercher) ----
    constexpr float kPillY = 0.08f * 1080.0f;
    constexpr float kPillSize = 0.98f * 19.2f;
    constexpr float kPillGap = 1.1f * 19.2f;
    float widths[kSubTabs.size()];
    float total = 0.0f;
    for (std::size_t i = 0; i < kSubTabs.size(); ++i)
    {
        widths[i] = type.semibold.measure(tr(kSubTabs[i].label), kPillSize) + 1.85f * 19.2f * 2.0f;
        total += widths[i] + (i > 0 ? kPillGap : 0.0f);
    }
    float x = 960.0f - total * 0.5f;
    for (std::size_t i = 0; i < kSubTabs.size(); ++i)
    {
        const bool active = sub_tab_ == kSubTabs[i].id;
        const bool on = focused && zone_ == Zone::pills && static_cast<int>(i) == sub_tab_;
        const Rect pill{x, kPillY - 24.0f, widths[i], 48.0f};
        list.rounded_rect(pill, 24.0f, active ? Color::rgb(kInk) : Color::rgb(0x000000, 0.06f));
        if (on)
            list.bordered_rect(pill.inset(-3.0f), 27.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
        ui::text(list, type.semibold, tr(kSubTabs[i].label), pill.cx(), pill.cy() + 7.0f, kPillSize,
                  active ? Color::rgb(0xffffff) : Color::rgb(kInk), Align::center);
        x += widths[i] + kPillGap;
    }

    if (sub_tab_ != kExplorer)
    {
        // Parcourir/Favoris/Rechercher: not built yet (pending — see the project notes).
        const char *note = sub_tab_ == kParcourir
                                ? "Browse, with the full set of filters, is coming next."
                                : sub_tab_ == kFavoris ? "Favourites are coming next."
                                                       : "Search is coming next.";
        ui::text(list, type.regular, tr(note), 960.0f, 540.0f, 28.0f, Color::rgb(kInk3), Align::center);
        return;
    }

    // ---- Explorer: the catalogue rows, scrolled so the focused one stays on screen ----
    const std::vector<ExplorerRow> rows = explorer_rows();
    const auto row_height = [](const ExplorerRow &row)
    { return kRowStep + (row.section_title.empty() ? 0.0f : kSectionTitleH); };
    float scroll = 0.0f;
    for (int i = 0; i < explorer_row_ && i < static_cast<int>(rows.size()); ++i)
        scroll += row_height(rows[static_cast<std::size_t>(i)]);

    list.push_clip({0.0f, kTop + 40.0f, 1920.0f, 1080.0f - (kTop + 40.0f)});
    float y = kTop + 60.0f - scroll;
    for (std::size_t row_i = 0; row_i < rows.size(); ++row_i)
    {
        const ExplorerRow &row = rows[row_i];
        if (!row.section_title.empty())
        {
            if (y + kSectionTitleH > kTop + 40.0f && y < 1080.0f)
                ui::text(list, type.semibold, row.section_title, kLeft, y + 30.0f, 30.0f, Color::rgb(kInk));
            y += kSectionTitleH;
        }
        if (y + kCellW >= kTop + 40.0f && y <= 1080.0f)
        {
            float cx = kLeft;
            for (std::size_t col_i = 0; col_i < row.cells.size(); ++col_i)
            {
                const ExplorerCell &cell = row.cells[col_i];
                const float w = kCellW * cell.width + kGap * (cell.width - 1.0f);
                const Rect tile{cx, y, w, kCellW};
                const bool on = focused && zone_ == Zone::content && static_cast<int>(row_i) == explorer_row_ &&
                                 static_cast<int>(col_i) == explorer_col_;
                ui::art_shadow(list, tile, 14.0f);
                if (cell.image != nullptr && cell.image->valid())
                    ui::image_cover(list, cell.image->texture, cell.image->width, cell.image->height, tile,
                                    Color::rgb(0xffffff), 14.0f);
                else
                    list.rounded_rect(tile, 14.0f, Color::rgb(0xffffff));
                if (on)
                    list.bordered_rect(tile.inset(-4.0f), 18.0f, {0, 0, 0, 0}, 3.0f, Color::rgb(kAccent));
                cx += w + kGap;
            }
        }
        y += kRowStep;
    }
    list.pop_clip();
    (void)kInk3;
}

} // namespace orbit::clair
