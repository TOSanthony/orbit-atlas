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
constexpr std::uint32_t kInk2 = 0x333333;
constexpr std::uint32_t kInk3 = 0x555555;
constexpr std::uint32_t kAccent = 0x4893df;
constexpr std::uint32_t kAccentBg = 0x4285f4;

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

struct CardInfo
{
    const char *label;
    const char *value;
    bool value_i18n;
};

// Same 3 pages of 4 decorative stat cards as Accueil (discover_looks.cpp's
// own card_row()) - duplicated, not shared, per this codebase's convention.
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
    // Always at Discover's "expanded" height: there's no stat-card row to
    // hide here, so this screen has no reduced/expanded toggle at all.
    constexpr float kHeroHeight = 0.55f * 1080.0f;
    list.gradient_rect({0, 0, 1920, kHeroHeight}, 0, Color::rgb(kHeroBottom, 0.55f), Color::rgb(kHeroBottom, 0.12f));
    list.rounded_rect({0, kHeroHeight, 1920, 1080 - kHeroHeight}, 0, Color::rgb(kBg));

    // ---- the category's title, where the top nav sits on every other
    // screen (the owner's 2026-12-30 request: no [Accueil][Boutique]
    // [Réglages] bar on this one) ----
    ui::text(list, type.semibold, title_, kSelLeft, 56.0f, 28.0f, Color::rgb(0xffffff));

    constexpr float kCarTop = 0.374f * 1080.0f;
    constexpr float kCarHeight = 0.176f * 1080.0f;
    constexpr float kSelH = kSelW * 1.1f;
    constexpr float kCarMidY = kCarTop + kCarHeight * 0.5f;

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
                // Same deep relief as Discover's own selected cover.
                list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 4.0f, 30.0f, Color::rgb(0x000000, 0.55f));
            const std::size_t index = static_cast<std::size_t>(covers_[i]);
            if (index < state.games.size())
                draw_cover(ctx_, list, state.games[index], r, 4.0f, offset == 0 ? 1.0f : 0.92f);
            // Same as Discover: the white border only while the carousel
            // itself holds the focus, not once the player has moved down to
            // the stat-card grid.
            if (offset == 0 && zone_ == Zone::carousel)
                list.bordered_rect(r, 4.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(0xffffff, focused ? 1.0f : 0.65f));
        }
    }

    // ---- the focused game's title, next to the cover (same spot as Discover) ----
    const float cover_bottom = kCarMidY + kSelH * 0.5f;
    const float center = (kHeroHeight + cover_bottom) * 0.5f;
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
    // is conditional on there being a game to show.
    {
        // Same centering as Discover's own bottom row (discover_looks.cpp):
        // kRowTop only sizes the row's height - the actual y is centred
        // between the hero/white split and the screen's bottom edge, not
        // pinned to kRowTop itself (a bug fixed here per the owner's
        // 2026-12-31 report: this row was sitting too low).
        constexpr float kRowTop = 0.656f * 1080.0f;
        constexpr float kRowHeightFull = (1080.0f - kRowBottom) - kRowTop;
        const float row_y = kHeroHeight + ((1080.0f - kHeroHeight) - kRowHeightFull) * 0.5f;
        float x = kRowLeft;
        if (game != nullptr)
        {
            const Rect r{x, row_y, kCellW, kRowHeightFull};
            // Same as Discover: the badge/genre/Start text aligns on kSelLeft
            // (the cover's own left edge above), not this cell's own left
            // edge (kRowLeft) - a bug fixed here per the owner's 2026-12-31
            // report: this text was sitting too close to the screen's edge.
            const float tx = kSelLeft;
            float y = r.y + r.h * 0.03f;
            list.rounded_rect({tx, y, 34.0f, 18.0f}, 3.0f, Color::rgb(kInk));
            ui::text(list, type.semibold, "PS5", tx + 17.0f, y + 13.0f, 11.0f, Color::rgb(0xffffff), Align::center);
            y += 32.0f;
            std::string meta(tr(game->genre));
            if (!game->release_date.empty())
                meta += (meta.empty() ? "" : " \xC2\xB7 ") + game->release_date.substr(0, 4);
            ui::text(list, type.regular, meta, tx, y + 12.0f, 16.0f, Color::rgb(kInk3));
            y += 34.0f;
            const Rect start_pill{tx, y + 20.0f, 150.0f, 40.0f};
            list.rounded_rect(start_pill, 20.0f, Color::rgb(kAccentBg, 0.22f));
            list.circle(start_pill.x + 20.0f, start_pill.cy(), 8.0f, Color::rgb(kAccent));
            ui::text(list, type.semibold, tr("Start"), start_pill.x + 38.0f, start_pill.cy() + 7.0f, 17.0f,
                      Color::rgb(0x222222));
        }
        x += kCellW + kRowGap;
        const CardInfo *row = card_row(card_row_);
        for (int i = 0; i < DiscoverScreen::kCardCount; ++i)
        {
            const Rect r{x, row_y, kCellW, kRowHeightFull};
            const bool card_focused = focused && zone_ == Zone::cards && card_idx_ == i;
            if (card_focused)
                list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 6.0f, 30.0f, Color::rgb(0x000000, 0.55f));
            list.rounded_rect(r, 6.0f, Color::rgb(0xffffff));
            if (card_focused)
                list.bordered_rect(r, 6.0f, {0, 0, 0, 0}, 3.0f, Color::rgb(kAccent));
            const float pad = r.w * 0.08f;
            ui::text(list, type.regular, tr(row[i].label), r.x + pad, r.y + r.h * 0.38f, 14.0f, Color::rgb(kInk3));
            const std::string value = row[i].value_i18n ? std::string(tr(row[i].value)) : std::string(row[i].value);
            ui::text(list, type.semibold, value, r.x + pad, r.y + r.h * 0.6f, 22.0f, Color::rgb(kInk));
            x += kCellW + kRowGap;
        }
    }

    // ---- bottom-right hints: the same 4 as Accueil (owner, 2026-12-31:
    // Square/Triangle are the same decorative placeholders, unwired here too) ----
    if (focused && look::prefs().show_hints)
    {
        constexpr float kCenter = (ui::kContentBottom + 1080.0f) * 0.5f;
        constexpr float kGutter = 60.0f;
        constexpr float kIcon = 28.0f;
        constexpr float kLabelSize = 17.0f;
        const struct
        {
            const VitrineImage &image;
            std::uint32_t fallback_color;
            std::string label;
        } actions[] = {
            {ctx_.vitrine.btn_square, 0xff69f8, tr("Full details")},
            {ctx_.vitrine.btn_triangle, 0x40e2a0, tr("Game settings")},
            {ctx_.vitrine.btn_circle, 0xff6666, tr("Back")},
            {ctx_.vitrine.btn_cross, 0x4893df, tr("Select")},
        };
        const float label_baseline = kCenter + kLabelSize * 0.36f;
        float total = 0.0f;
        for (const auto &action : actions)
            total += kIcon + 8.0f + type.medium.measure(action.label, kLabelSize) + 0.022f * 1920.0f;
        float x = 1920.0f - kGutter - total;
        for (const auto &action : actions)
        {
            if (action.image.valid())
                list.image(action.image.texture, {x, kCenter - kIcon * 0.5f, kIcon, kIcon}, hui::gfx::kFullUv,
                           Color::rgb(0xffffff));
            else
                list.circle(x + kIcon * 0.5f, kCenter, 7.0f, Color::rgb(action.fallback_color));
            const float w = ui::text(list, type.medium, action.label, x + kIcon + 8.0f, label_baseline, kLabelSize,
                                      Color::rgb(kInk2));
            x += kIcon + 8.0f + w + 0.022f * 1920.0f;
        }
    }
}

void AppPageScreen::draw(Frame &frame, bool focused) const
{
    const ui::Type &type = ctx_.type;
    hui::gfx::DrawList &list = frame.scene;

    frame.backdrop.mode = BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    // Same 12 fixed tiles, same order, as browse_looks.cpp's own apps[]/
    // app_names[] (kept in step by hand, like that file's own genre/publisher/
    // collection tables) - this page has nothing of its own to look the art
    // up by except the index browse.cpp passed through the intent.
    const VitrineImage *const images[12] = {
        &ctx_.vitrine.app_apple_tv, &ctx_.vitrine.app_canal_plus, &ctx_.vitrine.app_crunchyroll,
        &ctx_.vitrine.app_disney_plus, &ctx_.vitrine.app_hulu, &ctx_.vitrine.app_netflix,
        &ctx_.vitrine.app_peacock, &ctx_.vitrine.app_plex, &ctx_.vitrine.app_prime_video,
        &ctx_.vitrine.app_spotify, &ctx_.vitrine.app_twitch, &ctx_.vitrine.app_youtube,
    };
    list.gradient_rect({0, 0, 1920, 1080}, 0, Color::rgb(kHeroTop), Color::rgb(kHeroBottom));

    // The tile's own bundled art, same full page (hero + logo band) it already
    // shows on the Explorer grid - contained, not cropped, since there's
    // nothing else of its own to show for an app with no catalogue match
    // (Géode's own draw_geode_app, discover_looks.cpp there, has the same note).
    const VitrineImage &img = *images[std::clamp(index_, 0, 11)];
    if (img.valid())
    {
        constexpr float kAvailH = 900.0f;
        const float scale = kAvailH / static_cast<float>(img.height);
        const float w = static_cast<float>(img.width) * scale;
        const Rect box{(1920.0f - w) * 0.5f, 160.0f, w, kAvailH};
        ui::image_cover(list, img.texture, img.width, img.height, box, Color::rgb(0xffffff), 16.0f);
    }

    // ---- the carousel, pinned near the bottom over the art, same spot as
    // Discover's own fully-reduced state (the owner's 2026-12-30 request:
    // "le carrousel en bas comme sur l'accueil réduite") - a scrim for the
    // title to read over, then a thin white band below it, exactly like
    // Discover draws at reveal_.value == 0 (hero_split == kFullCollapseY).
    constexpr float kFullCollapseY = ui::kContentBottom;
    list.gradient_rect({0, 0, 1920, kFullCollapseY}, 0, Color::rgb(kHeroBottom, 0.55f), Color::rgb(kHeroBottom, 0.12f));
    list.rounded_rect({0, kFullCollapseY, 1920, 1080 - kFullCollapseY}, 0, Color::rgb(kBg));

    ui::text(list, type.semibold, title_, kSelLeft, 56.0f, 28.0f, Color::rgb(0xffffff));

    {
        constexpr float kCarTop = 0.374f * 1080.0f;
        constexpr float kCarHeight = 0.176f * 1080.0f;
        constexpr float kHeroHeight = 0.55f * 1080.0f;
        constexpr float kSelH = kSelW * 1.1f;
        constexpr float kThumbH = kThumbW * 1.1f;
        // Discover's own offset, at reveal_.value == 0 (fully reduced).
        constexpr float kCarMidY = kCarTop + kCarHeight * 0.5f + (kFullCollapseY - kHeroHeight);
        constexpr float kRightCoverLeft = kSelLeft + kSelW + kCarouselGap;
        for (int i = 0; i < 12; ++i)
        {
            const int offset = i - index_; // -1 prev, 0 selected, 1.. thumbs to the right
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
                // Same deep relief as Discover's/CategoryScreen's own selected cover.
                list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 4.0f, 30.0f, Color::rgb(0x000000, 0.55f));
            const VitrineImage &tile_img = *images[static_cast<std::size_t>(i)];
            if (tile_img.valid())
                ui::image_cover(list, tile_img.texture, tile_img.width, tile_img.height, r, Color::rgb(0xffffff), 4.0f);
            else
                list.rounded_rect(r, 4.0f, Color::rgb(0xffffff));
            if (offset == 0)
                list.bordered_rect(r, 4.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(0xffffff, focused ? 1.0f : 0.65f));
        }
    }

    // ---- bottom-right hint: just Back, the only thing this page does
    // (Géode's own fallback app page is Circle-only too) ----
    if (focused && look::prefs().show_hints)
    {
        constexpr float kCenter = (ui::kContentBottom + 1080.0f) * 0.5f;
        constexpr float kGutter = 60.0f;
        constexpr float kIcon = 28.0f;
        constexpr float kLabelSize = 17.0f;
        const std::string label = tr("Back");
        const float label_baseline = kCenter + kLabelSize * 0.36f;
        const float total = kIcon + 8.0f + type.medium.measure(label, kLabelSize);
        const float x = 1920.0f - kGutter - total;
        if (ctx_.vitrine.btn_circle.valid())
            list.image(ctx_.vitrine.btn_circle.texture, {x, kCenter - kIcon * 0.5f, kIcon, kIcon}, hui::gfx::kFullUv,
                       Color::rgb(0xffffff));
        else
            list.circle(x + kIcon * 0.5f, kCenter, 7.0f, Color::rgb(0xff6666));
        ui::text(list, type.medium, label, x + kIcon + 8.0f, label_baseline, kLabelSize, Color::rgb(kInk2));
    }
}

} // namespace orbit::clair
