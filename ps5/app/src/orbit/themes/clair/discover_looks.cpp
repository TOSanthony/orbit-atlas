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
// decorative placeholders (confirmed with the owner, 2026-12-29): no real
// trophy/playtime data is wired up yet.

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
constexpr std::uint32_t kInk2 = 0x333333;
constexpr std::uint32_t kInk3 = 0x555555;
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

struct CardInfo
{
    const char *label;
    const char *value;
    bool value_i18n; // false for a plain token (counts, percentages: not translated)
};

// The 3 pages of 4 decorative stat cards (discover.cpp's card_row_/card_idx_).
const CardInfo *card_row(int row)
{
    static const CardInfo kRows[DiscoverScreen::kCardRows][DiscoverScreen::kCardCount] = {
        {
            {"Last checkpoint", "The ruins", true},
            {"Last trophy", "First steps", true},
            {"Featured trophy", "Grand master", true},
            {"Trophies earned", "3 / 7 / 1 / 0", false},
        },
        {
            {"Play time", "24h 15m", false},
            {"Progress", "68%", false},
            {"Current activity", "Exploring", true},
            {"Cloud save", "Synced", true},
        },
        {
            {"Weekly challenge", "2 / 3", false},
            {"Friends ranking", "3rd place", true},
            {"Add-on", "Northern Echoes", true},
            {"Recent capture", "4K HDR", false},
        },
    };
    return kRows[std::clamp(row, 0, DiscoverScreen::kCardRows - 1)];
}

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
            const Rect r{cx, kCarMidY - ch * 0.5f, cw, ch};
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
        float x = kRowLeft;
        // Slot 0: Install/Update/Install-all-DLC, in the cover's own column
        // (kSelLeft/kSelW, not this slot's kCellW), spaced evenly from the
        // cover's own bottom edge down to the screen's bottom edge (owner,
        // 2026-12-30: replaces the old badge/genre/Start display entirely).
        {
            if (game != nullptr)
            {
                constexpr float kBtnH = 64.0f;
                constexpr int kBtnCount = 3;
                const float avail = 1080.0f - cover_bottom;
                const float gap = (avail - static_cast<float>(kBtnCount) * kBtnH) / static_cast<float>(kBtnCount + 1);
                for (int i = 0; i < kBtnCount; ++i)
                {
                    const Rect r{kSelLeft, cover_bottom + gap * static_cast<float>(i + 1) + kBtnH * static_cast<float>(i),
                                 kSelW, kBtnH};
                    const bool enabled = install_button_enabled(i);
                    const bool btn_focused = focused && zone_ == Zone::cards && card_idx_ == -1 && install_btn_ == i;
                    if (btn_focused)
                        list.shadow({r.x, r.y + 10.0f, r.w, r.h}, 6.0f, 26.0f, Color::rgb(0x000000, 0.5f));
                    list.rounded_rect(r, 6.0f, Color::rgb(0xffffff, enabled ? 1.0f : 0.6f));
                    if (btn_focused)
                        // Same 6px blue selector as the Store's own grids (owner, 2026-12-30).
                        list.bordered_rect(r, 6.0f, {0, 0, 0, 0}, 6.0f, Color::rgb(kAccent));
                    ui::text(list, type.semibold, install_button_label(i), r.cx(), r.cy() + 7.0f, 18.0f,
                              Color::rgb(kInk, enabled ? 1.0f : 0.45f), Align::center);
                }
            }
            x += kCellW + kRowGap;
        }
        // Slots 1-4: the real cards.
        const CardInfo *row = card_row(card_row_);
        for (int i = 0; i < kCardCount; ++i)
        {
            const Rect r{x, row_y, kCellW, kRowHeight};
            const bool card_focused = focused && zone_ == Zone::cards && card_idx_ == i;
            if (card_focused)
                // Same relief as the carousel's selected cover above (owner, 2026-12-30).
                list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 6.0f, 30.0f, Color::rgb(0x000000, 0.55f));
            list.rounded_rect(r, 6.0f, Color::rgb(0xffffff));
            if (card_focused)
                // Same 6px blue selector as the Store's own grids (owner, 2026-12-30).
                list.bordered_rect(r, 6.0f, {0, 0, 0, 0}, 6.0f, Color::rgb(kAccent));
            const float pad = r.w * 0.08f;
            ui::text(list, type.regular, tr(row[i].label), r.x + pad, r.y + r.h * 0.38f, 14.0f, Color::rgb(kInk3));
            const std::string value = row[i].value_i18n ? std::string(tr(row[i].value)) : std::string(row[i].value);
            ui::text(list, type.semibold, value, r.x + pad, r.y + r.h * 0.6f, 22.0f, Color::rgb(kInk));
            x += kCellW + kRowGap;
        }
    }

    // ---- bottom-right hints, as the real button glyphs (owner, 2026-12-30:
    // replaces the plain colour dots, which themselves replaced the usual
    // glyph-based hint row for this screen — DiscoverScreen::hints() returns
    // none, so app.cpp draws nothing there, and this is drawn here instead),
    // fixed in place regardless of reduced/expanded mode. Trimmed the same
    // day to just Move/Cross/Tabs: Circle does nothing here any more, and
    // Square/Triangle (Favoris, now a heart on the cover itself) need no
    // text hint of their own.
    if (focused && look::prefs().show_hints)
    {
        // Centred in the white band as it stands fully reduced (990 to 1080):
        // the row stays put regardless of mode, like the band's own bottom edge.
        constexpr float kCenter = (kFullCollapseY + 1080.0f) * 0.5f;
        constexpr float kGutter = 60.0f;
        constexpr float kIcon = 28.0f;
        constexpr float kIconGap = 4.0f; // between L1 and R1's own glyphs
        constexpr float kLabelSize = 17.0f;
        const std::string cross_label =
            zone_ == Zone::cards ? tr("Select") : (expanded_ ? tr("Collapse") : tr("Expand"));
        const struct
        {
            const VitrineImage *image1;
            const VitrineImage *image2; // a second glyph right after the first, same label (L1+R1)
            std::uint32_t fallback_color; // if an image didn't load
            std::string label;
        } actions[] = {
            {&ctx_.vitrine.btn_dpad, nullptr, 0x999999, tr("Move")},
            {&ctx_.vitrine.btn_cross, nullptr, 0x4893df, cross_label},
            {&ctx_.vitrine.btn_l1, &ctx_.vitrine.btn_r1, 0x999999, tr("Tabs")},
        };
        // Icon and label share kCenter as their vertical centre: the icon box
        // is centred on it directly, and the label's baseline follows the
        // engine's own centring idiom (baseline = centre + size * 0.36).
        const float label_baseline = kCenter + kLabelSize * 0.36f;
        float total = 0.0f;
        for (const auto &action : actions)
        {
            const float icons_w = action.image2 != nullptr ? kIcon * 2.0f + kIconGap : kIcon;
            total += icons_w + 8.0f + type.medium.measure(action.label, kLabelSize) + 0.022f * 1920.0f;
        }
        float x = 1920.0f - kGutter - total;
        for (const auto &action : actions)
        {
            const auto draw_glyph = [&](const VitrineImage &image, float gx)
            {
                if (image.valid())
                    list.image(image.texture, {gx, kCenter - kIcon * 0.5f, kIcon, kIcon}, hui::gfx::kFullUv,
                               Color::rgb(0xffffff));
                else
                    list.circle(gx + kIcon * 0.5f, kCenter, 7.0f, Color::rgb(action.fallback_color));
            };
            draw_glyph(*action.image1, x);
            float icons_w = kIcon;
            if (action.image2 != nullptr)
            {
                draw_glyph(*action.image2, x + kIcon + kIconGap);
                icons_w += kIcon + kIconGap;
            }
            const float w = ui::text(list, type.medium, action.label, x + icons_w + 8.0f, label_baseline, kLabelSize,
                                      Color::rgb(kInk2));
            x += icons_w + 8.0f + w + 0.022f * 1920.0f;
        }
    }
}

} // namespace orbit::clair
