// Orbit Store TV app - Clair's category browse: drawing (category.cpp owns
// state/input). The same page as discover_looks.cpp in every way - hero,
// carousel, title beside the cover, the 5-cell row below (detail cell + 4
// decorative stat cards) - minus the top nav (the owner's 2026-12-30 request:
// "une vue comme l'Accueil mais sans menu en haut"). The owner's 2026-12-31
// confirmation: what's under the carousel is a game's own page, so this one
// must be identical to Accueil's, stat cards included.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"

#include <algorithm>

namespace orbit::clair
{
namespace
{

using hui::gfx::Align;
using hui::gfx::BackdropMode;
using hui::gfx::Color;
using Rect = ui::Rect;

// Same palette as discover_looks.cpp.
constexpr std::uint32_t kBg = 0xeef0f2;
constexpr std::uint32_t kHeroTop = 0x4c5a78;
constexpr std::uint32_t kHeroBottom = 0x1c2538;
constexpr std::uint32_t kInk = 0x111111;
constexpr std::uint32_t kInk3 = 0x555555;
constexpr std::uint32_t kAccent = 0x4893df;

constexpr float kCarouselGap = 0.9f * 19.2f;
constexpr float kSelLeft = 4.2f * 19.2f;
constexpr float kSelW = 16.0f * 19.2f;
constexpr float kThumbW = 9.0f * 19.2f;

// The locked "5 equal cells" row, same as discover_looks.cpp's own (the
// detail cell, then the 4 real cards) - duplicated here per this codebase's
// per-file convention (not exported from discover_looks.cpp's anonymous
// namespace).
constexpr float kRowLeft = 0.02f * 1920.0f;
constexpr float kRowRight = 0.02f * 1920.0f;
constexpr float kRowBottom = 0.04f * 1080.0f;
constexpr float kRowGap = kCarouselGap;
constexpr int kSlots = 1 + DiscoverScreen::kCardCount;
constexpr float kRowWidth = 1920.0f - kRowLeft - kRowRight;
constexpr float kCellW = (kRowWidth - kRowGap * (kSlots - 1)) / kSlots;

} // namespace

void CategoryScreen::draw(Frame &frame, bool focused) const
{
    const ui::Type &type = ctx_.type;
    hui::gfx::DrawList &list = frame.scene;

    frame.backdrop.mode = BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    const Game *game = current_game();
    const Artwork *hero = game != nullptr ? ctx_.art.get(game->id, api::ArtKind::hero) : nullptr;
    const Artwork *cover = game != nullptr ? ctx_.art.get(game->id, api::ArtKind::cover) : nullptr;
    if (hero != nullptr && hero->width > 0 && hero->height > 0)
        ui::image_cover(list, hero->texture, hero->width, hero->height, {0.0f, 0.0f, 1920.0f, 1080.0f},
                        Color::rgb(0xffffff));
    else if (cover != nullptr && cover->ambient != 0)
        list.image(cover->ambient, {0.0f, 0.0f, 1920.0f, 1080.0f}, hui::gfx::kFullUv, Color::rgb(0xffffff));
    else
        list.gradient_rect({0, 0, 1920, 1080}, 0, Color::rgb(kHeroTop), Color::rgb(kHeroBottom));
    // Reduced mode, same mechanics as Discover's own (the owner's 2026-12-30
    // request): by default the carousel and this hero/white split sit lower,
    // hiding the row below; Cross folds/unfolds it, Circle folds it back.
    constexpr float kHeroHeight = 0.55f * 1080.0f;
    constexpr float kFullCollapseY = ui::kContentBottom;
    const float offset = (1.0f - reveal_.value) * (kFullCollapseY - kHeroHeight);
    const float hero_split = kHeroHeight + offset;
    list.gradient_rect({0, 0, 1920, hero_split}, 0, Color::rgb(kHeroBottom, 0.55f), Color::rgb(kHeroBottom, 0.12f));
    list.rounded_rect({0, hero_split, 1920, 1080 - hero_split}, 0, Color::rgb(kBg));

    // ---- the category's title, where the top nav sits on every other
    // screen (the owner's 2026-12-30 request: no [Accueil][Boutique]
    // [Réglages] bar on this one) ----
    ui::text(list, type.semibold, title_, kSelLeft, 56.0f, 28.0f, Color::rgb(0xffffff));

    constexpr float kCarTop = 0.374f * 1080.0f;
    constexpr float kCarHeight = 0.176f * 1080.0f;
    constexpr float kSelH = kSelW * 1.1f;
    const float kCarMidY = kCarTop + kCarHeight * 0.5f + offset;

    // ---- carousel: the selected cover fixed near the left, thumbs to its right ----
    {
        const Snapshot &state = ctx_.store.state();
        constexpr float kThumbH = kThumbW * 1.1f;
        constexpr float kRightCoverLeft = kSelLeft + kSelW + kCarouselGap;
        for (std::size_t i = 0; i < covers_.size(); ++i)
        {
            const int offset = static_cast<int>(i) - cover_idx_; // -1 prev, 0 selected, 1.. thumbs to the right
            float cx, cw, ch;
            if (offset == 0)
            {
                cx = kSelLeft;
                cw = kSelW;
                ch = kSelH;
            }
            else if (offset == -1)
            {
                cx = kSelLeft - kCarouselGap - kThumbW;
                cw = kThumbW;
                ch = kThumbH;
            }
            else if (offset > 0)
            {
                cx = kRightCoverLeft + static_cast<float>(offset - 1) * (kThumbW + kCarouselGap);
                cw = kThumbW;
                ch = kThumbH;
            }
            else
                continue; // offset < -1: off the carousel's left edge, not drawn
            if (cx + cw < 0.0f || cx > 1920.0f)
                continue;
            // The cover itself is a perfect square (cw) now, not the 1:1.1
            // frame `ch` above - but it keeps that frame's own bottom edge,
            // not its centre, so covers still sit at the same height as
            // before (owner, 2027-01-01).
            const float bottom = kCarMidY + ch * 0.5f;
            const Rect r{cx, bottom - cw, cw, cw};
            if (offset == 0)
                // Same deep relief as Discover's own selected cover.
                list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 4.0f, 30.0f, Color::rgb(0x000000, 0.55f));
            const std::size_t index = static_cast<std::size_t>(covers_[i]);
            if (index < state.games.size())
            {
                const float cover_opacity = offset == 0 ? 1.0f : 0.92f;
                draw_cover(ctx_, list, state.games[index], r, 4.0f, cover_opacity);
                // Same badge as Parcourir's own grid, scaled to this cover's
                // own size (owner, 2026-12-30): bigger on the selected cover
                // than on a side thumbnail.
                draw_platform_badge(ctx_, list, state.games[index], r, cw / kSelW, cover_opacity);
                // Same heart as Parcourir's own grid, scaled like the badge
                // (owner, 2026-12-30): transparent until favourited, then pink.
                draw_favourite_heart(ctx_, list, state.games[index], r, cw / kSelW, cover_opacity);
            }
            // Same as Discover: the white border only while the carousel
            // itself holds the focus, not once the player has moved down to
            // the stat-card grid.
            if (offset == 0 && zone_ == Zone::carousel)
                // Same 6px blue selector as the Store's own grids (owner, 2026-12-30).
                list.bordered_rect(r.inset(-5.0f), 9.0f, {0, 0, 0, 0}, 6.0f, Color::rgb(kAccent, focused ? 1.0f : 0.65f));
        }
    }

    // ---- the focused game's title, next to the cover (same spot as Discover) ----
    const float cover_bottom = kCarMidY + kSelH * 0.5f;
    const float center = (hero_split + cover_bottom) * 0.5f;
    if (game != nullptr)
    {
        constexpr float kTitleLeft = kSelLeft + kSelW + kCarouselGap;
        constexpr float kTitleSize = 36.0f;
        ui::text(list, type.semibold, game->title, kTitleLeft, center + kTitleSize * 0.36f, kTitleSize, Color::rgb(kInk));
    }
    else
        ui::text(list, type.regular, tr("No games in this category yet"), kSelLeft, center + 18.0f * 0.36f, 18.0f,
                  Color::rgb(kInk3));

    // ---- bottom row: the detail cell (slot 0), then the same 4 decorative
    // stat cards as Accueil (the owner's 2026-12-31 confirmation) - same as
    // Discover, the 4 cards always draw; only the detail cell itself (slot 0)
    // is conditional on there being a game to show. Hidden in reduced mode,
    // same as Discover's own (the owner's 2026-12-30 request).
    if (reveal_.value > 0.5f)
    {
        // Same centering as Discover's own bottom row (discover_looks.cpp):
        // kRowTop only sizes the row's height - the actual y is centred
        // between the hero/white split and the screen's bottom edge, not
        // pinned to kRowTop itself (a bug fixed here per the owner's
        // 2026-12-31 report: this row was sitting too low).
        constexpr float kRowTop = 0.656f * 1080.0f;
        constexpr float kRowHeightFull = (1080.0f - kRowBottom) - kRowTop;
        const float row_y = hero_split + ((1080.0f - hero_split) - kRowHeightFull) * 0.5f;
        // Slot 0, right under the cover, stays empty on every page - same as
        // the mockup's own #statCards (justify-content:flex-end) and its
        // explicit media/dlc-slot-empty spacers (owner's 2026-12-31 report:
        // everything was sitting one cell too far left, buttons overlapping
        // the cover instead of starting past it).
        const float x = kRowLeft + kCellW + kRowGap;
        // Same mockup grid as Discover/GamePage (owner, 2026-12-31): page 0 is
        // the install buttons (slot 1), info card (slot 2) and wide summary
        // card (slots 3-4); pages 1/2 are the game's own screenshots/videos
        // and DLC, scrolling across the same 4 slots.
        if (game != nullptr)
        {
            const bool cards_focused = focused && zone_ == Zone::cards;
            if (card_row_ == 0)
            {
                const int btn_focus = (focused && zone_ == Zone::cards && card_idx_ == -1) ? install_btn_ : -1;
                draw_install_buttons(ctx_, list, type, *game, x, kCellW, row_y, kRowHeightFull, btn_focus);
                const float info_x = x + kCellW + kRowGap;
                draw_info_card(ctx_, list, type, *game, {info_x, row_y, kCellW, kRowHeightFull},
                               cards_focused && card_idx_ == 0);
                const Rect wide{info_x + kCellW + kRowGap, row_y, 2.0f * kCellW + kRowGap, kRowHeightFull};
                draw_summary_card(ctx_, list, type, *game, wide, false);
            }
            else if (card_row_ == 1)
                draw_media_row(ctx_, list, type, *game, x, row_y, kCellW, kRowHeightFull, kRowGap,
                               DiscoverScreen::kCardCount, card_idx_, cards_focused);
            else
                draw_dlc_row(ctx_, list, type, *game, x, row_y, kCellW, kRowHeightFull, kRowGap,
                            DiscoverScreen::kCardCount, card_idx_, cards_focused);
        }
    }

    // The bottom-right hints are drawn by app.cpp now, from CategoryScreen::hints()
    // (orbit::clair::ui::hints(), the same set as Discover's own carousel),
    // not here any more (owner, 2026-12-30).

    if (game != nullptr)
        draw_media_viewer(ctx_, list, type, *game, viewer_);
}

} // namespace orbit::clair
