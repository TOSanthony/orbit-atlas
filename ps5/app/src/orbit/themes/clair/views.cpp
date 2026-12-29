// Orbit Store TV app - Drawing shared by the screens: covers, tiles, backdrops.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>

namespace orbit::clair
{

namespace
{

// New art appears at once (0), or fades in over this long.
constexpr float kArtFade = 0.0f;

float art_alpha(const Context &ctx, const Artwork &art)
{
    (void)ctx;
    if (kArtFade <= 0.0f)
        return 1.0f;
    const double age = now_seconds() - art.ready_at;
    return std::clamp(static_cast<float>(age / kArtFade), 0.0f, 1.0f);
}

} // namespace

void draw_cover(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r,
                float radius, float opacity)
{
    const Artwork *art = ctx.art.get(game.id, api::ArtKind::cover);
    const float alpha = art != nullptr ? art_alpha(ctx, *art) : 0.0f;
    if (alpha < 1.0f)
    {
        list.push_opacity(opacity);
        ui::cover_placeholder(list, ctx.type, r, game.title, radius);
        list.pop_opacity();
    }
    if (art != nullptr)
        ui::image_cover(list, art->texture, art->width, art->height, r,
                        ui::Color::rgb(0xffffff, alpha * opacity), radius);
}

void draw_tile(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r,
               float focus, float current, float opacity)
{
    // Fixed-size covers preserve the grid; the ring carries focus.
    const float scale = 1.0f;
    list.push_transform(scale, r.cx(), r.cy(), 0.0f, 0.0f);
    // The ring first: its glow belongs behind the art, as a box-shadow is.
    ui::focus_ring(list, r, ui::kArtRadius, focus * opacity);
    draw_cover(ctx, list, game, r, ui::kArtRadius, opacity);
    if (game.platform == "ps4") {
        const ui::Rect badge{r.x + 10, r.y + 10, 58, 29};
        list.rounded_rect(badge, 7, ui::Color::rgb(0x141414, opacity * 0.9f));
        ui::text(list, ctx.type.medium, "PS4", badge.cx(), badge.y + 20, 16,
                 ui::color::text.with_alpha(opacity), ui::Align::center);
    }
    // The game the hero shows, while the focus is elsewhere.
    const float outline = current * (1.0f - focus) * opacity;
    if (outline > 0.01f)
        list.bordered_rect(r.inset(-2.0f), ui::kArtRadius + 2.0f, ui::Color{0, 0, 0, 0}, 2.0f,
                           ui::Color::rgb(0xffffff, 0.75f * outline));
    list.pop_transform();
}

int Picker::update(const InputFrame &input, int count, Feedback &feedback)
{
    if (!open || count <= 0)
        return -1;
    active = std::clamp(active, 0, count - 1);
    if (input.nav == Direction::up || input.nav == Direction::down)
    {
        const int next = active + (input.nav == Direction::down ? 1 : -1);
        if (next >= 0 && next < count)
        {
            active = next;
            feedback.play(hui::audio::Cue::focus, 1.0f, 0.0f, 0.8f);
        }
        else
        {
            refuse(feedback, input);
        }
    }
    if (input.is_pressed(Action::confirm))
    {
        open = false;
        feedback.play(hui::audio::Cue::select);
        return active;
    }
    if (input.is_pressed(Action::back))
    {
        open = false;
        feedback.play(hui::audio::Cue::modal_close);
    }
    return -1;
}

void Picker::animate(float dt)
{
    in.target = open ? 1.0f : 0.0f;
    in.update(dt, 20.0f);
}

void refuse(Feedback &feedback, const InputFrame &input)
{
    if (!input.nav_repeat)
        feedback.play(hui::audio::Cue::error, 1.0f, 0.0f, 0.45f);
}

hui::ui::Theme keyboard_theme()
{
    hui::ui::Theme theme = hui::ui::themes()[0];
    for (const hui::ui::Theme &candidate : hui::ui::themes())
    {
        if (std::string_view(candidate.id) == "acrylic")
            theme = candidate;
    }
    theme.page = ui::color::night1;
    theme.surface = ui::color::night2.with_alpha(0.82f);
    theme.surface_high = ui::Color::rgb(0xffffff, 0.1f);
    theme.text = ui::color::text;
    theme.text_muted = ui::color::text2;
    theme.primary = ui::color::action;
    theme.on_primary = ui::color::night1;
    theme.secondary = ui::Color::rgb(0xffffff, 0.1f);
    theme.accent = ui::color::action;
    theme.focus = ui::color::text;
    theme.radius = 12.0f;
    theme.radius_card = ui::kPanelRadius;
    // Solid keys: glass keys would pick up the colours of the covers behind.
    theme.style = hui::ui::SurfaceStyle::flat;
    theme.surface_high = ui::color::night3;
    theme.secondary = ui::color::night3;
    return theme;
}

// L1 [Accueil] [Boutique] [Réglages] R1, centred — the mockup's top-nav, shared
// by every Clair screen so it's identical wherever it's drawn (today: just
// Accueil and Boutique; app.cpp's own older top bar still also draws above it
// until app.cpp itself is redesigned for Clair — see the project notes).
void draw_clair_top_nav(hui::gfx::DrawList &list, const ui::Type &type, int active)
{
    using hui::gfx::Color;
    constexpr float kY = 0.022f * 1080.0f + 10.0f;
    constexpr float kGap = 0.016f * 1920.0f;
    constexpr float kPillSize = 17.0f * 4.0f / 3.0f;
    struct Pill
    {
        std::string label;
        bool active;
    };
    const Pill pills[] = {{"L1", false}, {tr("Home"), active == 0}, {tr("Store"), active == 1},
                          {tr("Settings"), active == 2}, {"R1", false}};
    float widths[5];
    float total = 0.0f;
    for (int i = 0; i < 5; ++i)
    {
        widths[i] = type.semibold.measure(pills[i].label, kPillSize) +
                    (i == 0 || i == 4 ? 0.013f * 1920.0f * 2 : 0.024f * 1920.0f * 2);
        total += widths[i] + (i > 0 ? kGap : 0.0f);
    }
    float x = 960.0f - total * 0.5f;
    for (int i = 0; i < 5; ++i)
    {
        const ui::Rect pill{x, kY - 19.0f, widths[i], 38.0f};
        if (i == 0 || i == 4)
            list.rounded_rect(pill, 19.0f, Color::rgb(0xffffff, 0.12f));
        else if (pills[i].active)
            list.rounded_rect(pill, 19.0f, Color::rgb(0x000000, 0.55f));
        ui::text(list, type.semibold, pills[i].label, pill.cx(), kY + 7.0f, kPillSize, Color::rgb(0xffffff),
                  ui::Align::center);
        x += widths[i] + kGap;
    }
}

} // namespace orbit::clair
