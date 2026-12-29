// Orbit Store TV app - Crossbar: categories across, the list down.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/xb.hpp"

#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"
#include "orbit/themes/clair/screens.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace orbit::clair::xb
{

using ui::Color;

namespace
{

const Color kText2 = Color::rgb(0xffffff, 0.72f);
const Color kText3 = Color::rgb(0xffffff, 0.55f);
const Color kAmber = Color::rgb(0xffd27a);
const Color kGlass = Color::rgb(0x0a0c2c, 0.62f);
const Color kMenu = Color::rgb(0x16163f, 0.96f);

// The design's rows: covers of 96 px at rest and 176 px focused, icon tiles
// of 80 and 128; the next row starts 128 px down after a cover, 106 after a
// tile. Text has a 1.6 line height, so a line's baseline sits 0.33 of its
// size below the middle of its line.

float baseline(float top, float size, float line = 1.6f)
{
    return top + size * line * 0.5f + size * 0.33f;
}
const hui::ui::FontRef &regular(const ui::Type &type, std::string_view text)
{
    return ui::face(type.sora, type.regular, text);
}
// The focused row's text column: its height as laid out, to centre it on
// the picture, and the room the design gives it before the next row.
struct Block
{
    float text = 0.0f;
    float room = 0.0f;
};
} // namespace

// ---------------------------------------------------------------- View

// ---------------------------------------------------------------- the bar

// ---------------------------------------------------------------- the right side

// ---------------------------------------------------------------- the menu

int Menu::update(const hui::InputFrame &input, const std::vector<MenuItem> &items, hui::ui::Feedback &feedback)
{
    if (!open)
        return -1;
    const int count = static_cast<int>(items.size());
    active = std::clamp(active, 0, std::max(0, count - 1));
    if (input.is_pressed(hui::Action::back))
    {
        open = false;
        feedback.play(hui::audio::Cue::back);
        return -2;
    }
    if (input.nav == hui::Direction::up || input.nav == hui::Direction::down)
    {
        const int step = input.nav == hui::Direction::down ? 1 : -1;
        int next = active + step;
        while (next >= 0 && next < count && !items[static_cast<std::size_t>(next)].enabled)
            next += step;
        if (next >= 0 && next < count)
        {
            active = next;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    if (input.is_pressed(hui::Action::confirm) && count > 0)
    {
        if (!items[static_cast<std::size_t>(active)].enabled)
        {
            refuse(feedback, input);
            return -1;
        }
        open = false;
        feedback.play(hui::audio::Cue::select);
        return active;
    }
    return -1;
}

void Menu::animate(float dt)
{
    in.target = open ? 1.0f : 0.0f;
    in.update(dt, 16.0f);
}

void keyboard_look(hui::ui::KeyboardStyle &style, bool crossbar)
{
    const hui::ui::KeyboardStyle store;
    style.theme = keyboard_theme();
    style.panel = crossbar ? false : store.panel;
    style.gap = crossbar ? 10.0f : store.gap;
    style.radius_source = crossbar ? hui::ui::RadiusSource::custom : store.radius_source;
    style.radius = crossbar ? 12.0f : store.radius;
    style.label_size = crossbar ? 24.0f : store.label_size;
    style.wide_label_size = crossbar ? 20.0f : store.wide_label_size;
    style.glyph_size = crossbar ? 21.0f : store.glyph_size;
    style.binding_glyphs = store.binding_glyphs; // Panorama turns them off; switching back restores them
    if (crossbar)
    {
        style.theme.surface_high = Color::rgb(0xffffff, 0.1f);
        style.theme.secondary = Color::rgb(0xffffff, 0.1f);
        style.theme.primary = Color::rgb(0xffffff);
        style.theme.on_primary = Color::rgb(0x161636);
        style.theme.border = 0.0f;
    }
}

float draw_label(Context &ctx, hui::gfx::DrawList &out, float x, float y, std::string_view text)
{
    hui::ui::text(out, ctx.type.semibold, hui::ui::upper(text), x, baseline(y, 15.0f), 15.0f, Color::rgb(0xffffff, 0.6f),
                  ui::Align::left, 2.1f);
    return y + 15.0f * 1.6f;
}

void draw_keyboard(Context &ctx, Frame &frame, const hui::ui::Keyboard &keys, std::string_view label, std::string_view value,
                   bool secret, float in)
{
    if (in <= 0.01f)
        return;
    hui::gfx::DrawList &out = frame.overlay;
    out.push_opacity(in);
    const ui::Rect panel{1000.0f, 410.0f, 820.0f, 510.0f};
    out.shadow({panel.x, panel.y + 30.0f, panel.w, panel.h}, 28.0f, 60.0f, Color::rgb(0x000000, 0.35f));
    out.bordered_rect(panel, 28.0f, kMenu, 1.0f, Color::rgb(0xffffff, 0.14f));
    draw_label(ctx, out, panel.x + 28.0f, panel.y + 26.0f, label);
    const ui::Rect field{1024.0f, 472.0f, 772.0f, 66.0f};
    out.bordered_rect(field, 33.0f, Color::rgb(0xffffff, 0.12f), 1.0f, Color::rgb(0xffffff, 0.2f));
    float tx = field.x + 24.0f;
    if (!secret)
    {
        icons::draw(out, icons::Icon::search, tx + 13.0f, field.cy(), 26.0f, Color::rgb(0xffffff), 1.8f);
        tx += 40.0f;
    }
    // Dots for a secret, one per character.
    std::string shown;
    if (secret)
        for (unsigned char c : value)
            if ((c & 0xc0) != 0x80)
                shown += "\xE2\x80\xA2";
    const std::string_view text = secret ? std::string_view(shown) : value;
    const float typed = ui::text_fit(out, regular(ctx.type, text), text, tx, field.cy() + 26.0f * 0.33f, 26.0f,
                                     field.x + field.w - 30.0f - tx, Color::rgb(0xffffff));
    out.rounded_rect({tx + typed + 4.0f, field.cy() - 16.0f, 2.0f, 32.0f}, 0.0f, Color::rgb(0xffffff));
    hui::ui::Canvas canvas{out, ctx.fonts, frame.glass_texture, ctx.clock};
    keys.draw(canvas);
    out.pop_opacity();
}

// ---------------------------------------------------------------- the band

// ---------------------------------------------------------------- the background

namespace
{
} // namespace

} // namespace orbit::clair::xb
