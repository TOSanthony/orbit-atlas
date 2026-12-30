// Orbit Store TV app - Clair's category browse: drawing (category.cpp owns
// state/input). A trimmed copy of discover_looks.cpp - the same hero/
// carousel/white-band mechanics, minus the top nav (the owner's 2026-12-30
// request: "une vue comme l'Accueil mais sans menu en haut") and the
// decorative stat-card row, which has nothing of its own to show here.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"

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
            if (offset == 0)
                list.bordered_rect(r, 4.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(0xffffff, focused ? 1.0f : 0.65f));
        }
    }

    // ---- the focused game's title and detail cell (badge/genre·year/Start),
    // the same layout as Discover's own detail cell - minus the 4 decorative
    // stat cards next to it there, which have nothing to show for a category ----
    const float cover_bottom = kCarMidY + kSelH * 0.5f;
    const float center = (kHeroHeight + cover_bottom) * 0.5f;
    if (game != nullptr)
    {
        constexpr float kTitleLeft = kSelLeft + kSelW + kCarouselGap;
        constexpr float kTitleSize = 36.0f;
        ui::text(list, type.semibold, game->title, kTitleLeft, center + kTitleSize * 0.36f, kTitleSize, Color::rgb(kInk));

        constexpr float kCellH = 160.0f;
        constexpr float kBottomGap = 0.04f * 1080.0f;
        const float row_y = kHeroHeight + ((1080.0f - kBottomGap) - kHeroHeight - kCellH) * 0.5f;
        float y = row_y + kCellH * 0.03f;
        list.rounded_rect({kSelLeft, y, 34.0f, 18.0f}, 3.0f, Color::rgb(kInk));
        ui::text(list, type.semibold, "PS5", kSelLeft + 17.0f, y + 13.0f, 11.0f, Color::rgb(0xffffff), Align::center);
        y += 32.0f;
        std::string meta(tr(game->genre));
        if (!game->release_date.empty())
            meta += (meta.empty() ? "" : " \xC2\xB7 ") + game->release_date.substr(0, 4);
        ui::text(list, type.regular, meta, kSelLeft, y + 12.0f, 16.0f, Color::rgb(kInk3));
        y += 34.0f;
        const Rect start_pill{kSelLeft, y + 20.0f, 150.0f, 40.0f};
        list.rounded_rect(start_pill, 20.0f, Color::rgb(kAccentBg, 0.22f));
        list.circle(start_pill.x + 20.0f, start_pill.cy(), 8.0f, Color::rgb(kAccent));
        ui::text(list, type.semibold, tr("Start"), start_pill.x + 38.0f, start_pill.cy() + 7.0f, 17.0f,
                  Color::rgb(0x222222));
    }
    else
        ui::text(list, type.regular, tr("No games in this category yet"), kSelLeft, center + 18.0f * 0.36f, 18.0f,
                  Color::rgb(kInk3));

    // ---- bottom-right hints: just Back and Select, the only two things this
    // screen actually does (owner, 2026-12-30: unlike Discover's own row, no
    // Square/Triangle entries here for actions this screen has no equivalent of) ----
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

    ui::text(list, type.semibold, title_, kSelLeft, 56.0f, 28.0f, Color::rgb(0xffffff));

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
