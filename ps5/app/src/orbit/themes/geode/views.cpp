// Orbit Store TV app - Drawing shared by the screens: covers, tiles, backdrops.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/geode/screens.hpp"

#include <algorithm>

namespace orbit::geode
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

} // namespace orbit::geode
