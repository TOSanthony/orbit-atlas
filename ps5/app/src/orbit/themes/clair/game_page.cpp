// Orbit Store TV app - Clair's fiche jeu: a static info page (hero fanart,
// one cover, a detail block and 4 decorative stat cards), ported from the
// locked mockup's #gameDetailView. No top nav, no download sheets — see
// screens.hpp's GamePage comment for what's intentionally not built yet.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>

namespace orbit::clair
{
namespace
{

using hui::gfx::Align;
using hui::gfx::BackdropMode;
using hui::gfx::Color;
using Rect = ui::Rect;

// Same palette as Accueil (discover_looks.cpp) — this page is that same
// visual language, just without the top nav and the carousel's thumbnails.
constexpr std::uint32_t kBg = 0xeef0f2;
constexpr std::uint32_t kHeroTop = 0x4c5a78;
constexpr std::uint32_t kHeroBottom = 0x1c2538;
constexpr std::uint32_t kInk = 0x111111;
constexpr std::uint32_t kInk3 = 0x555555;
constexpr std::uint32_t kAccent = 0x4893df;
constexpr std::uint32_t kAccentBg = 0x4285f4;

constexpr float kSelLeft = 4.2f * 19.2f;  // 80.64
constexpr float kSelW = 16.0f * 19.2f;    // 307.2
constexpr float kCarouselGap = 0.9f * 19.2f; // 17.28, reused as the row/column gap throughout

// The 4 decorative stat cards (same placeholder values as Accueil's first
// page — discover_looks.cpp's card_row(0); not wired to real trophy data).
struct CardInfo
{
    const char *label;
    const char *value;
    bool value_i18n;
};
constexpr CardInfo kCards[4] = {
    {"Last checkpoint", "The ruins", true},
    {"Last trophy", "First steps", true},
    {"Featured trophy", "Grand master", true},
    {"Trophies earned", "3 / 7 / 1 / 0", false},
};

} // namespace

Intent GamePage::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    (void)dt;
    if (!focused)
        return {};
    Intent intent;
    if (input.is_pressed(Action::back))
    {
        feedback.play(hui::audio::Cue::back);
        intent.kind = Intent::Kind::close;
        return intent;
    }
    if (zone_ == Zone::actions)
    {
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int to = action_idx_ + (input.nav == Direction::right ? 1 : -1);
            if (to >= 0 && to < 3)
            {
                action_idx_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::down)
        {
            zone_ = Zone::start;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.is_pressed(Action::confirm))
        {
            feedback.play(hui::audio::Cue::select);
            if (action_idx_ == 0)
            {
                // Not wired to a real favourites store yet (pending, like Boutique's
                // Favoris pill) — toggled locally so the pill's own state is visible.
                favourite_ = !favourite_;
                intent.toast = tr(favourite_ ? "Added to favourites" : "Removed from favourites");
            }
            else if (action_idx_ == 1)
                intent.toast = tr("Game settings are coming next.");
            else
                intent.kind = Intent::Kind::close;
        }
    }
    else // Zone::start
    {
        if (input.nav == Direction::up)
        {
            zone_ = Zone::actions;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.is_pressed(Action::confirm))
        {
            feedback.play(hui::audio::Cue::select);
            // Launching/downloading isn't wired up yet (pending — no sheets on this
            // page yet; see screens.hpp's GamePage comment).
            intent.toast = tr("Starting a game is coming next.");
        }
    }
    return intent;
}

void GamePage::draw(Frame &frame, bool focused) const
{
    const ui::Type &type = ctx_.type;
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const Game *game = state.game(game_id_);

    // ---- flat fallback + full-screen fanart (same recipe as Accueil) ----
    frame.backdrop.mode = BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    const Artwork *hero = game != nullptr ? ctx_.art.get(game->id, api::ArtKind::hero) : nullptr;
    const Artwork *cover_art = game != nullptr ? ctx_.art.get(game->id, api::ArtKind::cover) : nullptr;
    if (hero != nullptr && hero->width > 0 && hero->height > 0)
        ui::image_cover(list, hero->texture, hero->width, hero->height, {0.0f, 0.0f, 1920.0f, 1080.0f},
                        Color::rgb(0xffffff));
    else if (cover_art != nullptr && cover_art->ambient != 0)
        list.image(cover_art->ambient, {0.0f, 0.0f, 1920.0f, 1080.0f}, hui::gfx::kFullUv, Color::rgb(0xffffff));
    else
        list.gradient_rect({0, 0, 1920, 1080}, 0, Color::rgb(kHeroTop), Color::rgb(kHeroBottom));
    constexpr float kHeroHeight = 0.55f * 1080.0f;
    list.gradient_rect({0, 0, 1920, kHeroHeight}, 0, Color::rgb(kHeroBottom, 0.55f), Color::rgb(kHeroBottom, 0.12f));
    list.rounded_rect({0, kHeroHeight, 1920, 1080 - kHeroHeight}, 0, Color::rgb(kBg));

    // No top nav on this page (the mockup's own .top-nav{display:none} for
    // #gameDetailView): nothing drawn here, unlike Accueil/Boutique/Réglages.

    // ---- the single selected cover (no side thumbnails) ----
    constexpr float kCarTop = 0.374f * 1080.0f;
    constexpr float kCarHeight = 0.176f * 1080.0f;
    constexpr float kCarMidY = kCarTop + kCarHeight * 0.5f;
    constexpr float kSelH = kSelW * 1.1f;
    const Rect cover_rect{kSelLeft, kCarMidY - kSelH * 0.5f, kSelW, kSelH};
    list.shadow(cover_rect, 4.0f, 18.0f, Color::rgb(0x000000, 0.4f));
    if (game != nullptr)
        draw_cover(ctx_, list, *game, cover_rect, 4.0f, 1.0f);
    else
        list.rounded_rect(cover_rect, 4.0f, Color::rgb(0x333333));

    // ---- action row: Favoris / Réglages du jeu / Retour ----
    {
        constexpr float kY = 0.565f * 1080.0f + 20.0f;
        constexpr float kLeft = kSelLeft + kSelW + kCarouselGap;
        const struct
        {
            std::uint32_t color;
            std::string label;
        } actions[] = {
            {0xff69f8, favourite_ ? tr("Added to favourites") : tr("Add to favourites")},
            {0x40c2a0, tr("Game settings")},
            {0xff6666, tr("Back")},
        };
        float x = kLeft;
        for (int i = 0; i < 3; ++i)
        {
            const bool on = focused && zone_ == Zone::actions && action_idx_ == i;
            const float w = ui::text(list, type.medium, actions[i].label, x + 22.0f, kY, 17.0f, Color::rgb(kInk3));
            if (on)
                list.bordered_rect({x - 10.0f, kY - 22.0f, 22.0f + w + 16.0f, 32.0f}, 20.0f, {0, 0, 0, 0}, 2.0f,
                                   Color::rgb(kAccent));
            list.circle(x + 7.0f, kY - 5.0f, 7.0f, Color::rgb(actions[i].color));
            x += 22.0f + w + 0.022f * 1920.0f;
        }
    }

    // ---- detail block: platform badge, meta, title, Démarrer ----
    constexpr float kRowTop = 0.656f * 1080.0f;
    {
        const Rect r{kSelLeft, kRowTop, kSelW, 1080.0f - kRowTop - 0.04f * 1080.0f};
        float y = r.y + r.h * 0.03f;
        if (game != nullptr)
        {
            list.rounded_rect({r.x, y, 34.0f, 18.0f}, 3.0f, Color::rgb(kInk));
            ui::text(list, type.semibold, "PS5", r.x + 17.0f, y + 13.0f, 11.0f, Color::rgb(0xffffff), Align::center);
            y += 32.0f;
            std::string meta(tr(game->genre));
            if (!game->release_date.empty())
                meta += (meta.empty() ? "" : " \xC2\xB7 ") + game->release_date.substr(0, 4);
            ui::text(list, type.regular, meta, r.x, y + 12.0f, 16.0f, Color::rgb(kInk3));
            y += 34.0f;
            y = ui::paragraph(list, type.semibold, game->title, r.x, y + 30.0f, 36.0f, r.w, 48.0f, Color::rgb(kInk), 2);
            const Rect start_pill{r.x, y + 20.0f, 150.0f, 40.0f};
            const bool start_on = focused && zone_ == Zone::start;
            if (start_on)
                list.bordered_rect(start_pill.inset(-3.0f), 23.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
            list.rounded_rect(start_pill, 20.0f, Color::rgb(kAccentBg, 0.22f));
            list.circle(start_pill.x + 20.0f, start_pill.cy(), 8.0f, Color::rgb(kAccent));
            ui::text(list, type.semibold, tr("Start"), start_pill.x + 38.0f, start_pill.cy() + 7.0f, 17.0f,
                      Color::rgb(0x222222));
        }
    }

    // ---- 4 equal stat cards, to the right of the detail block ----
    {
        // Same 5-cell grid as Accueil's bottom row (discover_looks.cpp): cell 0
        // is this page's own detail column (drawn above), cells 1-4 are these
        // 4 cards — same left edge, same cell width and gap, so the grid lines
        // up exactly between the two screens instead of being recomputed from
        // this page's own cover width.
        constexpr float kRowLeft = 0.02f * 1920.0f;  // 38.4
        constexpr float kRowRight = 0.02f * 1920.0f; // 38.4
        constexpr float kGap = kCarouselGap;
        constexpr int kSlots = 5;
        constexpr float kRowWidth = 1920.0f - kRowLeft - kRowRight;
        constexpr float kCellW = (kRowWidth - kGap * (kSlots - 1)) / kSlots; // ~354.8, same as Accueil
        const float row_y = kRowTop;
        const float row_h = 1080.0f - 0.04f * 1080.0f - kRowTop;
        float x = kRowLeft + kCellW + kGap; // slot 1 (slot 0 is the detail column)
        for (const CardInfo &card : kCards)
        {
            const Rect r{x, row_y, kCellW, row_h};
            list.rounded_rect(r, 6.0f, Color::rgb(0xffffff));
            const float pad = r.w * 0.08f;
            ui::text(list, type.regular, tr(card.label), r.x + pad, r.y + r.h * 0.38f, 14.0f, Color::rgb(kInk3));
            const std::string value = card.value_i18n ? std::string(tr(card.value)) : std::string(card.value);
            ui::text(list, type.semibold, value, r.x + pad, r.y + r.h * 0.6f, 22.0f, Color::rgb(kInk));
            x += kCellW + kGap;
        }
    }
}

std::vector<hui::ui::Hint> GamePage::hints() const
{
    using hui::ui::Button;
    return {{Button::cross, tr("Select")}, {Button::circle, tr("Back")}};
}

} // namespace orbit::clair
