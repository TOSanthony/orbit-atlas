// Orbit Store TV app - Clair's Accueil: drawing (discover.cpp owns state/input).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ported from the validated HTML/CSS mockup (1920x1080 virtual canvas; every
// cqw/vw value below is that mockup's own value times 19.2, i.e. "percent of
// 1920"). Two mockup details can't be matched exactly by this engine's
// primitives and are approximated, noted where they're drawn: the hero's
// radial gradient (drawn as a plain top-to-bottom gradient) and the covers'
// CSS box-shadow blur (drawn with list.shadow(), which is close but not
// pixel-identical to a browser's). The 4 stat cards under Accueil are
// decorative placeholders; replaced 2026-12-31 by the owner's validated
// mockup - install/info/summary, then the game's own screenshots/videos,
// then its own DLC, same 5-cell grid throughout.

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"

#include <algorithm>
#include <cctype>

namespace orbit::clair
{
namespace
{

using hui::gfx::Align;
using hui::gfx::BackdropMode;
using hui::gfx::Color;
using Rect = ui::Rect;

// ---- palette (the mockup's own hex values, not Géode's dark ui::color::*) ----
constexpr std::uint32_t kBg = 0xeef0f2;
constexpr std::uint32_t kHeroTop = 0x4c5a78;
constexpr std::uint32_t kHeroBottom = 0x1c2538;
constexpr std::uint32_t kInk = 0x111111;
constexpr std::uint32_t kAccent = 0x4893df;

// ---- the mockup's own custom properties, in px at 1920x1080 ----
constexpr float kCarouselGap = 0.9f * 19.2f;  // 17.28
constexpr float kSelLeft = 4.2f * 19.2f;      // 80.64
constexpr float kSelW = 16.0f * 19.2f;        // 307.2
constexpr float kThumbW = 9.0f * 19.2f;       // 172.8

// The locked "5 equal cells" row (replaces the mockup file's own, differently
// proportioned bottomRow — see the owner's 2026-12-29 confirmation).
constexpr float kRowLeft = 0.02f * 1920.0f;  // 38.4
constexpr float kRowRight = 0.02f * 1920.0f; // 38.4, from the right edge
constexpr float kRowTop = 0.656f * 1080.0f;  // 708.48
constexpr float kRowBottom = 0.04f * 1080.0f; // 1036.8 from the top, i.e. 4% up from the bottom edge
constexpr float kRowGap = kCarouselGap;
constexpr int kSlots = 1 + DiscoverScreen::kCardCount; // the detail cell, then the 4 real cards
constexpr float kRowWidth = 1920.0f - kRowLeft - kRowRight;
constexpr float kCellW = (kRowWidth - kRowGap * (kSlots - 1)) / kSlots; // ~354.8
constexpr float kRowHeight = (1080.0f - kRowBottom) - kRowTop;          // ~328.3

} // namespace

void DiscoverScreen::draw(Frame &frame, bool focused) const
{
    const ui::Type &type = ctx_.type;
    hui::gfx::DrawList &list = frame.scene;

    // Flat fallback (shows through while the fanart below hasn't loaded yet, or
    // the selected game has none; Clair has no Appearance presets of its own).
    frame.backdrop.mode = BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    // ---- the selected game's fanart, full screen, with the carousel and the
    // bottom row drawn over it (the owner asked for this in place of the flat
    // gradient the mockup's own CSS used, which this engine can't show anyway) ----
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
    // A dark scrim over the hero area only (so the white title reads), then a
    // hard cut back to the plain kBg background below it — exactly as it was
    // before this change (a flat light plate, no gradient, no picture showing
    // through), just with real art behind the hero band instead of a gradient.
    constexpr float kHeroHeight = 0.55f * 1080.0f;
    // Reduced mode (the owner's 2026-12-30 request, depth corrected against
    // their own reference screenshot the same day): by default the carousel
    // and this hero/white split both sit lower, down near the bottom of the
    // screen — hiding the action row AND the stat-card row beneath it, not
    // just the stat cards — leaving only the carousel over the hero art.
    // Cross brings it back up to today's layout, Circle lets it back down. A
    // single eased offset drives both the split and the carousel, so they
    // move together rather than animating independently.
    // Same y as every other screen's shared bottom margin (ui::kContentBottom).
    constexpr float kFullCollapseY = ui::kContentBottom;
    const float offset = (1.0f - reveal_.value) * (kFullCollapseY - kHeroHeight);
    const float hero_split = kHeroHeight + offset;
    list.gradient_rect({0, 0, 1920, hero_split}, 0, Color::rgb(kHeroBottom, 0.55f), Color::rgb(kHeroBottom, 0.12f));
    list.rounded_rect({0, hero_split, 1920, 1080 - hero_split}, 0, Color::rgb(kBg));

    // ---- top nav (L1 [Accueil] [Boutique] [Réglages] R1) ----
    draw_clair_top_nav(list, type, 0);

    // Shared with the title block below: the selected cover is taller than
    // the carousel's own thumbnail band and overlaps the white background by
    // design (it's centred on the same mid-line, which the title below needs
    // too, to centre itself between the cover's bottom and the white's top).
    constexpr float kCarTop = 0.374f * 1080.0f;
    constexpr float kCarHeight = 0.176f * 1080.0f;
    constexpr float kSelH = kSelW * 1.1f;
    const float kCarMidY = kCarTop + kCarHeight * 0.5f + offset;
    // The selected cover's own bottom edge: the Install/Update/DLC buttons
    // (owner, 2026-12-30) fill the space from here down to the screen's
    // bottom edge, under the cover.
    const float cover_bottom = kCarMidY + kSelH * 0.5f;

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
                // Deeper relief on the selected cover (owner, 2026-12-30): dropped
                // further down and blurred wider/darker than before (was: no
                // offset, 18.0f softness, 0.4f opacity) so it reads as lifted off
                // the hero art, not just outlined.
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
            // The white selection border only makes sense while the carousel
            // itself holds focus (like the fiche jeu's own cover, borderless);
            // once the player moves down to the stat-card grid, the cover sits
            // there quietly, same as on the game page.
            if (offset == 0 && zone_ == Zone::carousel)
                // Same 6px blue selector as the Store's own grids (owner, 2026-12-30).
                list.bordered_rect(r.inset(-5.0f), 9.0f, {0, 0, 0, 0}, 6.0f, Color::rgb(kAccent, focused ? 1.0f : 0.65f));
        }
    }

    // ---- game title, one line (owner, 2026-12-30: replaces the old action
    // row here, and the duplicate title in the detail cell below) ----
    // Follows the carousel/background offset in both modes, unlike the
    // detail cell content below it, which only exists once expanded. Centred
    // between the selected cover's bottom edge and the white background's
    // top edge (the cover overlaps the white by design — see kCarMidY above
    // — so that's a real, if narrow, band rather than a zero-height seam).
    // The title's own baseline, kept past the if so the grid below can use it
    // as "the bottom of the game title" (owner, 2026-12-30); kRowTop when
    // there's no game to title, same as the row's old fixed position.
    float title_bottom = kRowTop;
    if (game != nullptr)
    {
        constexpr float kLeft = kSelLeft + kSelW + kCarouselGap;
        constexpr float kSize = 36.0f;
        const float center = (hero_split + cover_bottom) * 0.5f;
        title_bottom = center + kSize * 0.36f;
        ui::text(list, type.semibold, game->title, kLeft, title_bottom, kSize, Color::rgb(kInk));
    }

    // ---- bottom row: the detail cell (slot 0), then 4 real stat cards ----
    // Hidden in reduced mode, same as the action row above. Centred between
    // the top of the white menu (hero_split, just below the carousel) and
    // the screen's own bottom edge (owner, 2026-12-30: no longer pinned to
    // the fixed kRowTop, and not the game title's bottom either).
    if (reveal_.value > 0.5f)
    {
        const float row_y = hero_split + ((1080.0f - hero_split) - kRowHeight) * 0.5f;
        // Slot 0, right under the cover, stays empty on every page - same as
        // the mockup's own #statCards (justify-content:flex-end) and its
        // explicit media/dlc-slot-empty spacers (owner's 2026-12-31 report:
        // everything was sitting one cell too far left, buttons overlapping
        // the cover instead of starting past it).
        const float x = kRowLeft + kCellW + kRowGap;
        if (game != nullptr)
        {
            const bool cards_focused = focused && zone_ == Zone::cards;
            if (card_row_ == 0)
            {
                // Slot 1: Install/Update/Install-all-DLC. Slot 2: info card.
                // Slots 3-4: the wide summary card (owner's validated mockup,
                // 2026-12-31).
                const int btn_focus = (focused && zone_ == Zone::cards && card_idx_ == -1) ? install_btn_ : -1;
                draw_install_buttons(ctx_, list, type, *game, x, kCellW, row_y, kRowHeight, btn_focus);
                const float info_x = x + kCellW + kRowGap;
                draw_info_card(ctx_, list, type, *game, {info_x, row_y, kCellW, kRowHeight},
                               cards_focused && card_idx_ == 0);
                const Rect wide{info_x + kCellW + kRowGap, row_y, 2.0f * kCellW + kRowGap, kRowHeight};
                draw_summary_card(ctx_, list, type, *game, wide, false); // no button of its own
            }
            else if (card_row_ == 1)
                draw_media_row(ctx_, list, type, *game, x, row_y, kCellW, kRowHeight, kRowGap, kCardCount, card_idx_,
                               cards_focused);
            else
                draw_dlc_row(ctx_, list, type, *game, x, row_y, kCellW, kRowHeight, kRowGap, kCardCount, card_idx_,
                             cards_focused);
        }
    }

    // The bottom-right hints are drawn by app.cpp now, from DiscoverScreen::hints()
    // (orbit::clair::ui::hints(), Store's own L1/R1 pill glyphs), not here any
    // more (owner, 2026-12-30).

    if (game != nullptr)
        draw_media_viewer(ctx_, list, type, *game, viewer_);
}

} // namespace orbit::clair
