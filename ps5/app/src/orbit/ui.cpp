// Orbit Store TV app - The storefront's look: tokens and drawing helpers.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/ui.hpp"
#include "orbit/i18n.hpp"

#include "gfx/font.hpp"

#include <algorithm>
#include <cmath>

namespace orbit::ui
{

const hui::ui::FontRef &face(const hui::ui::FontRef &face, const hui::ui::FontRef &fallback,
                             std::string_view value)
{
    if (face.font == nullptr)
        return fallback;
    for (std::size_t i = 0; i < value.size();)
    {
        const std::uint32_t codepoint = hui::gfx::next_codepoint(value, &i);
        if (codepoint > 0x20 && !face.font->has_glyph(codepoint))
            return fallback;
    }
    return face;
}

float text(DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x,
           float baseline, float size, Color color, Align align)
{
    return hui::ui::text(list, font, value, x, baseline, size, color, align);
}

float text_fit(DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x,
               float baseline, float size, float max_width, Color color, Align align)
{
    if (font.measure(value, size) <= max_width)
        return orbit::ui::text(list, font, value, x, baseline, size, color, align);
    const std::string fitted = font.font->fit(value, size, max_width);
    return orbit::ui::text(list, font, fitted, x, baseline, size, color, align);
}

float fit_size(const hui::ui::FontRef &font, std::string_view value, float size, float smallest,
               float max_width)
{
    while (size > smallest && font.measure(value, size) > max_width)
        size -= 2.0f;
    return size;
}

void color::use_cinema(bool cinema, bool atlas)
{
    // Store's values, then Cinema's paper (#f7f3ec), warm blacks and gold;
    // or Atlas's white ink over deep blue-violet glass with a teal accent.
    static int current = 0;
    const int wanted = cinema ? (atlas ? 2 : 1) : 0;
    if (wanted == current)
        return;
    current = wanted;
    const Color paper = atlas ? Color::rgb(0xffffff) : Color::rgb(0xf7f3ec);
    color::night0 = Color::rgb(0x000000);
    color::night1 = cinema ? Color::rgb(0x000000) : Color::rgb(0x080808);
    color::night2 = cinema ? Color::rgb(0x14110e) : Color::rgb(0x151515);
    color::night3 = cinema ? Color::rgb(0x221e19) : Color::rgb(0x242424);
    color::glow = cinema ? Color::rgb(0x18150f) : Color::rgb(0x181818);
    color::text = cinema ? paper : Color::rgb(0xffffff);
    color::text2 = cinema ? paper.with_alpha(0.8f) : Color::rgb(0xd0d0d0);
    color::text3 = cinema ? paper.with_alpha(0.55f) : Color::rgb(0xa1a1a1);
    color::action = cinema ? paper : Color::rgb(0xffffff);
    color::action_hi = cinema ? Color::rgb(0xffffff) : Color::rgb(0xe0e0e0);
    color::ok = cinema ? paper : Color::rgb(0xffffff);
    color::bad = cinema ? paper : Color::rgb(0xffffff);
    color::line = cinema ? paper.with_alpha(0.16f) : Color::rgb(0xffffff, 0.16f);
    color::field = cinema ? paper.with_alpha(0.075f) : Color::rgb(0xffffff, 0.075f);
    color::field_open = cinema ? paper.with_alpha(0.145f) : Color::rgb(0xffffff, 0.145f);
    color::field_edge = cinema ? paper.with_alpha(0.06f) : Color::rgb(0xffffff, 0.06f);
    color::glass = cinema ? Color::rgb(0x0e0c0a, 0.72f) : Color::rgb(0x080808, 0.62f);
    color::glass_on = cinema ? Color::rgb(0x28221c, 0.84f) : Color::rgb(0x202020, 0.82f);
    color::popover = cinema ? Color::rgb(0x120f0c, 0.94f) : Color::rgb(0x141414, 0.9f);
    color::accent = cinema ? Color::rgb(0xdcbc84) : Color::rgb(0xffffff);
    if (atlas)
    {
        color::night1 = Color::rgb(0x05060f);
        color::night2 = Color::rgb(0x0f1030);
        color::night3 = Color::rgb(0x1c1a4a);
        color::glow = Color::rgb(0x17104a);
        color::glass = Color::rgb(0x0a0b2a, 0.55f);
        color::glass_on = Color::rgb(0x2a2a6a, 0.78f);
        color::popover = Color::rgb(0x0f1030, 0.92f);
        color::accent = Color::rgb(0x5eead4);
    }
}

float paragraph(DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x,
                float baseline, float size, float width, float line_height, Color color,
                int max_lines, Align align)
{
    return hui::ui::paragraph(list, font, value, x, baseline, size, width, line_height, color,
                              max_lines, align);
}

void focus_ring(DrawList &list, const Rect &r, float radius, float amount)
{
    if (amount <= 0.01f)
        return;
    // The browser's --ring: 3 px of white hugging the shape, then the glow.
    list.glow(r.inset(-4.0f), radius + 4.0f, 13.0f, Color::rgb(0xffffff, 0.33f * amount));
    list.bordered_rect(r.inset(-3.0f), radius + 3.0f, Color{0, 0, 0, 0}, 3.0f,
                       Color::rgb(0xffffff, amount));
}

void shine_sweep(DrawList &list, const Rect &r, float clock)
{
    constexpr float kPeriod = 7.0f;
    constexpr float kSweepEnd = 0.30f;
    float phase = std::fmod(clock, kPeriod) / kPeriod;
    if (phase < 0.0f)
        phase += 1.0f;

    // Resting (30%..100% of the loop): nothing to draw, so skip the two
    // instances entirely instead of pushing an off-screen clip every frame.
    if (phase >= kSweepEnd)
        return;

    const float t = phase / kSweepEnd; // 0.0 -> 1.0
    const float diag = std::sqrt(r.w * r.w + r.h * r.h) * 1.3f; // long enough to clear every corner, tilted
    const float travel = r.w * 1.6f;                            // enters past one edge, leaves past the other
    const float cx = r.x + r.w - travel * t;
    const float cy = r.cy();
    constexpr float kAngle = 0.7853982f; // 45 degrees, radians (clockwise from 12 o'clock)

    list.push_clip(r); // rectangular only: a sliver in each corner, past the art's own
                       // rounding, isn't masked — not worth a second draw pass for.
    // The reference's one soft band (transparent/white 0.4/transparent) is two
    // hardware-interpolated gradients sitting edge to edge — transparent to
    // white, then white back to transparent — each one rotated about its own
    // centre; two same-size rects rotated the same way about their own
    // (differently translated) centres stay edge to edge after the turn, so
    // the seam between them doesn't show. No banding, unlike stacked flat
    // strips, and no texture upload either.
    const float half_width = r.w * 0.55f; // where the glint has faded to nothing
    const Color peak = Color::rgb(0xffffff, 0.4f);  // same peak alpha as the reference
    const Color clear = Color::rgb(0xffffff, 0.0f);
    list.rotated_gradient_rect({cx - half_width, cy - diag * 0.5f, half_width, diag}, 0.0f, kAngle,
                               clear, peak, true);
    list.rotated_gradient_rect({cx, cy - diag * 0.5f, half_width, diag}, 0.0f, kAngle,
                               peak, clear, true);
    list.pop_clip();
}


namespace
{
// Room a button's icon takes left of its label: the icon and a gap.
float glyph_room(Glyph with, float size)
{
    return with == Glyph::none ? 0.0f : size * 1.1f + 10.0f;
}
} // namespace

float button_width(const Type &type, std::string_view label, float size, ButtonKind kind,
                   Glyph with)
{
    // .primary: 2 rem of padding each side and an 11 rem minimum; other
    // buttons 1.4 rem of padding.
    if (kind == ButtonKind::primary)
        return std::max(220.0f, type.medium.measure(label, size) + glyph_room(with, size) + 2.0f * 40.0f);
    return type.medium.measure(label, size) + glyph_room(with, size) + 2.0f * 28.0f;
}

void state_fill(DrawList &list, const Rect &r, float radius, float focus, bool active,
                bool plain_rest)
{
    const float t = std::clamp(focus, 0.0f, 1.0f);
    const auto mix = [t](float a, float b) { return a + (b - a) * t; };
    focus_ring(list, r, radius, focus); // the glow goes behind the fill
    const float rest_fill = active ? 0.13f : (plain_rest ? 0.0f : 0.05f);
    const float rest_edge = active ? 0.20f : (plain_rest ? 0.0f : 0.14f);
    const Color white = Color::rgb(0xf4f4f4);
    const Color fill{mix(1.0f, white.r), mix(1.0f, white.g), mix(1.0f, white.b),
                     mix(rest_fill, 1.0f)};
    list.bordered_rect(r, radius, fill, 1.0f, Color{1.0f, 1.0f, 1.0f, mix(rest_edge, 0.0f)});
}

Color state_ink(float focus, bool active, bool plain_rest)
{
    const float t = std::clamp(focus, 0.0f, 1.0f);
    const Color rest = (plain_rest && !active) ? color::text2 : color::text;
    const auto mix = [t](float a, float b) { return a + (b - a) * t; };
    return Color{mix(rest.r, 0.031f), mix(rest.g, 0.031f), mix(rest.b, 0.031f), 1.0f};
}

void button(DrawList &list, const Type &type, const Rect &r, std::string_view label,
            ButtonKind kind, float focus, bool enabled, float size, bool active, Glyph with)
{
    // A focused primary button grows a little, as on the web; the ring follows it.
    const float scale = kind == ButtonKind::primary ? 1.0f + 0.04f * focus : 1.0f;
    list.push_transform(scale, r.cx(), r.cy(), 0.0f, 0.0f);
    if (enabled)
    {
        state_fill(list, r, r.h * 0.5f, focus, active);
    }
    else
    {
        focus_ring(list, r, r.h * 0.5f, focus);
        list.bordered_rect(r, r.h * 0.5f, Color::rgb(0xffffff, 0.04f), 1.0f,
                           Color::rgb(0xffffff, 0.08f));
    }
    const Color ink = enabled ? state_ink(focus, active) : color::text.with_alpha(0.4f);
    if (with == Glyph::none)
    {
        text_fit(list, type.medium, label, r.cx(), r.cy() + size * 0.36f, size, r.w - 32.0f, ink,
                 Align::center);
    }
    else
    {
        // The icon and the label sit together, centred as a pair.
        const float room = glyph_room(with, size);
        const float text_w = std::min(type.medium.measure(label, size), r.w - 32.0f - room);
        const float left = r.cx() - (room + text_w) * 0.5f;
        const float icon = size * 1.1f;
        glyph(list, with, left + icon * 0.5f, r.cy(), icon, ink);
        text_fit(list, type.medium, label, left + room, r.cy() + size * 0.36f, size, text_w + 2.0f,
                 ink);
    }
    list.pop_transform();
}

float chip(DrawList &list, const Type &type, float x, float cy, std::string_view label, Color fill,
           Color ink, float size, Color border)
{
    const float width = type.semibold.measure(label, size) + 2.0f * 14.0f;
    const float height = size + 16.0f;
    const Rect r{x, cy - height * 0.5f, width, height};
    if (border.a > 0.0f)
        list.bordered_rect(r, 8.0f, fill, 1.5f, border);
    else
        list.rounded_rect(r, 8.0f, fill);
    orbit::ui::text(list, type.semibold, label, r.cx(), cy + size * 0.36f, size, ink,
                    Align::center);
    return width;
}

void image_cover(DrawList &list, std::uint32_t texture, int width, int height, const Rect &r,
                 Color tint, float radius, float anchor_x, float anchor_y)
{
    if (texture == 0 || width <= 0 || height <= 0 || r.w <= 0.0f || r.h <= 0.0f)
        return;
    const float image_aspect = static_cast<float>(width) / static_cast<float>(height);
    const float box_aspect = r.w / r.h;
    Rect uv = hui::gfx::kFullUv;
    if (image_aspect > box_aspect)
    {
        const float visible = box_aspect / image_aspect;
        uv.x = (1.0f - visible) * anchor_x;
        uv.w = visible;
    }
    else
    {
        const float visible = image_aspect / box_aspect;
        uv.y = (1.0f - visible) * anchor_y;
        uv.h = visible;
    }
    list.image(texture, r, uv, tint, radius);
}

void cover_placeholder(DrawList &list, const Type &type, const Rect &r, std::string_view title,
                       float radius)
{
    list.gradient_rect(r, radius, color::night3, color::night2);
    // The title's initial, large and quiet, until the art arrives.
    std::string initial;
    for (const char c : title)
    {
        if (c != ' ')
        {
            initial.push_back(c);
            break;
        }
    }
    orbit::ui::text(list, type.light, initial, r.cx(), r.cy() + r.h * 0.17f, r.h * 0.46f,
                    Color::rgb(0xffffff, 0.16f), Align::center);
}

void progress_bar(DrawList &list, const Rect &r, float fraction, Color fill)
{
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    list.rounded_rect(r, r.h * 0.5f, Color::rgb(0xffffff, 0.14f));
    if (fraction > 0.0f)
        list.rounded_rect({r.x, r.y, std::max(r.h, r.w * fraction), r.h}, r.h * 0.5f, fill);
}

void modal(DrawList &list, const Rect &r)
{
    list.shadow({r.x, r.y + 30.0f, r.w, r.h}, kPanelRadius, 90.0f, Color::rgb(0x000000, 0.6f));
    list.gradient_rect(r, kPanelRadius, Color::rgb(0x242424), Color::rgb(0x151515));
    list.bordered_rect(r, kPanelRadius, Color{0, 0, 0, 0}, 1.0f, color::line);
}

void surface(DrawList &list, const Rect &r, float radius, Color fill)
{
    list.rounded_rect(r, radius, fill);
    const float inset = std::min(radius, r.w * 0.5f);
    list.rounded_rect({r.x + inset, r.y, r.w - 2.0f * inset, 1.5f}, 0.75f, color::field_edge);
}

void icon_check(DrawList &list, float cx, float cy, float size, Color ink, float thickness)
{
    list.line(cx - size * 0.32f, cy + size * 0.02f, cx - size * 0.08f, cy + size * 0.26f, thickness,
              ink);
    list.line(cx - size * 0.08f, cy + size * 0.26f, cx + size * 0.34f, cy - size * 0.24f, thickness,
              ink);
}

void glyph(DrawList &list, Glyph which, float cx, float cy, float size, Color ink)
{
    const float t = std::max(1.8f, size * 0.09f);
    switch (which)
    {
    case Glyph::none:
        break;
    case Glyph::mount:
    {
        // A disc seen from above, with a small hub.
        list.ring(cx, cy, size * 0.4f, t, ink);
        list.ring(cx, cy, size * 0.1f, t, ink);
        break;
    }
    case Glyph::unmount:
    {
        // Eject: a triangle over a bar.
        const float w = size * 0.36f;
        list.line(cx - w, cy + size * 0.06f, cx + w, cy + size * 0.06f, t, ink);
        list.line(cx - w, cy + size * 0.06f, cx, cy - size * 0.34f, t, ink);
        list.line(cx + w, cy + size * 0.06f, cx, cy - size * 0.34f, t, ink);
        list.line(cx - w, cy + size * 0.36f, cx + w, cy + size * 0.36f, t, ink);
        break;
    }
    case Glyph::copy:
    {
        // Two sheets, the back one peeking out.
        const float s = size * 0.52f;
        const Color none{0, 0, 0, 0};
        list.bordered_rect({cx - size * 0.38f, cy - size * 0.38f, s, s}, 3.0f, none, t, ink);
        list.bordered_rect({cx - size * 0.14f, cy - size * 0.14f, s, s}, 3.0f, none, t, ink);
        break;
    }
    case Glyph::move:
    {
        // An arrow running into a bar.
        const float w = size * 0.4f;
        list.line(cx - w, cy, cx + w * 0.7f, cy, t, ink);
        list.line(cx + w * 0.7f - size * 0.2f, cy - size * 0.2f, cx + w * 0.7f, cy, t, ink);
        list.line(cx + w * 0.7f - size * 0.2f, cy + size * 0.2f, cx + w * 0.7f, cy, t, ink);
        list.line(cx + w + size * 0.02f, cy - size * 0.3f, cx + w + size * 0.02f, cy + size * 0.3f, t,
                  ink);
        break;
    }
    case Glyph::trash:
    {
        // A bin: lid and handle over a body with two slots.
        const Color none{0, 0, 0, 0};
        list.line(cx - size * 0.4f, cy - size * 0.22f, cx + size * 0.4f, cy - size * 0.22f, t, ink);
        list.line(cx - size * 0.14f, cy - size * 0.36f, cx + size * 0.14f, cy - size * 0.36f, t, ink);
        list.bordered_rect({cx - size * 0.3f, cy - size * 0.2f, size * 0.6f, size * 0.58f}, 3.0f, none, t, ink);
        list.line(cx - size * 0.1f, cy - size * 0.02f, cx - size * 0.1f, cy + size * 0.26f, t, ink);
        list.line(cx + size * 0.1f, cy - size * 0.02f, cx + size * 0.1f, cy + size * 0.26f, t, ink);
        break;
    }
    }
}

// The disk used for sizes: a cylinder, as in the "Size on disk" fact of About this game.
void icon_storage(DrawList &list, float cx, float cy, float size, Color ink)
{
    const float k = size / 40.0f;
    const float t = 2.4f * k;
    const auto line = [&](float x1, float y1, float x2, float y2)
    { list.line(cx + x1 * k, cy + y1 * k, cx + x2 * k, cy + y2 * k, t, ink); };
    // An elliptical arc as a polyline, angles in radians from the right, clockwise.
    const auto arc = [&](float y, float from, float to)
    {
        constexpr int kSteps = 20;
        float px = 12.0f * std::cos(from), py = y + 4.5f * std::sin(from);
        for (int i = 1; i <= kSteps; ++i)
        {
            const float a = from + (to - from) * static_cast<float>(i) / kSteps;
            const float nx = 12.0f * std::cos(a), ny = y + 4.5f * std::sin(a);
            line(px, py, nx, ny);
            px = nx;
            py = ny;
        }
    };
    constexpr float kPi = 3.14159265f;
    arc(-8, 0.0f, 2.0f * kPi);
    line(-12, -8, -12, 8);
    line(12, -8, 12, 8);
    arc(8, 0.0f, kPi);
    arc(0, 0.0f, kPi);
}

void glass_pill(DrawList &list, std::uint32_t glass_texture, const Rect &r)
{
    const float radius = r.h * 0.5f;
    // Lifts the pill off whatever is behind it, the way a real pane of glass
    // casts a soft shadow rather than sitting flush with the page.
    list.shadow(r.inset(-6.0f), radius + 6.0f, 16.0f, Color::rgb(0x000000, 0.32f));
    list.glass(glass_texture, r, radius, Color::rgb(0xffffff, 0.16f));
    // A brighter sheen fading from the top: the pill's own rounding (not a
    // clipped square rectangle, which left straight corners showing past the
    // round glass underneath), so every corner stays properly round.
    list.gradient_rect(r, radius, Color::rgb(0xffffff, 0.14f), Color::rgb(0xffffff, 0.0f));
    list.rounded_rect({r.x + radius * 0.5f, r.y + 2.0f, r.w - radius, 1.5f}, 0.75f, Color::rgb(0xffffff, 0.38f));
    list.bordered_rect(r, radius, Color{0, 0, 0, 0}, 1.0f, Color::rgb(0xffffff, 0.24f));
}

namespace
{

constexpr float kHintY = 1038.0f;
constexpr float kHintGlyph = 30.0f;

const char *shoulder_name(hui::ui::Button button)
{
    switch (button)
    {
    case hui::ui::Button::l1:
        return "L1";
    case hui::ui::Button::r1:
        return "R1";
    case hui::ui::Button::l2:
        return "L2";
    case hui::ui::Button::r2:
        return "R2";
    case hui::ui::Button::options:
        return tr("Options");
    default:
        return nullptr;
    }
}

float glyph_width(const Type &type, hui::ui::Button button)
{
    if (const char *name = shoulder_name(button))
        return type.semibold.measure(name, 13.0f) + 18.0f;
    return kHintGlyph;
}

// The browser's hint glyph: the face button's symbol in a 1.5 px outlined
// circle, in the label's colour; shoulder buttons as an outlined pill.
// The DualSense face buttons' own colours, for the symbol inside the ring.
Color symbol_ink(hui::ui::Button button, Color fallback)
{
    switch (button)
    {
    case hui::ui::Button::cross: return Color::rgb(0x7fa7ff);
    case hui::ui::Button::circle: return Color::rgb(0xff6b7d);
    case hui::ui::Button::square: return Color::rgb(0xe98fd8);
    case hui::ui::Button::triangle: return Color::rgb(0x46d6b0);
    default: return fallback;
    }
}

float glyph(DrawList &list, const Type &type, hui::ui::Button button, float x, Color ring_ink)
{
    const Color ink = symbol_ink(button, ring_ink);
    const float width = glyph_width(type, button);
    const float cx = x + width * 0.5f;
    const float cy = kHintY;
    if (const char *name = shoulder_name(button))
    {
        list.bordered_rect({x, cy - 11.0f, width, 22.0f}, 6.0f, Color{0, 0, 0, 0}, 1.5f, ink);
        orbit::ui::text(list, type.semibold, name, cx, cy + 4.7f, 13.0f, ink, Align::center);
        return width;
    }
    list.ring(cx, cy, kHintGlyph * 0.5f - 0.75f, 1.5f, ring_ink);
    const float s = 6.0f;
    switch (button)
    {
    case hui::ui::Button::cross:
        list.line(cx - s, cy - s, cx + s, cy + s, 1.6f, ink);
        list.line(cx - s, cy + s, cx + s, cy - s, 1.6f, ink);
        break;
    case hui::ui::Button::circle:
        list.ring(cx, cy, 7.0f, 1.6f, ink);
        break;
    case hui::ui::Button::square:
        list.bordered_rect({cx - 6.0f, cy - 6.0f, 12.0f, 12.0f}, 1.0f, Color{0, 0, 0, 0}, 1.6f,
                           ink);
        break;
    case hui::ui::Button::triangle:
        list.line(cx, cy - 7.0f, cx - 7.0f, cy + 5.0f, 1.6f, ink);
        list.line(cx - 7.0f, cy + 5.0f, cx + 7.0f, cy + 5.0f, 1.6f, ink);
        list.line(cx + 7.0f, cy + 5.0f, cx, cy - 7.0f, 1.6f, ink);
        break;
    case hui::ui::Button::dpad:
        // A plus of four arms.
        list.rounded_rect({cx - 2.0f, cy - 8.0f, 4.0f, 16.0f}, 1.0f, ink);
        list.rounded_rect({cx - 8.0f, cy - 2.0f, 16.0f, 4.0f}, 1.0f, ink);
        break;
    case hui::ui::Button::left_stick:
    case hui::ui::Button::right_stick:
        list.circle(cx, cy, 5.0f, ink);
        break;
    default:
        break;
    }
    return width;
}

} // namespace

void hints(DrawList &list, const Type &type, const std::vector<hui::ui::Hint> &items, const HintStyle &style)
{
    // Right-aligned at the gutter, 1.6 rem apart, 0.85 rem labels. Glyphs
    // are drawn at the footer's size, then scaled and moved to the style's.
    const float scale = style.glyph / kHintGlyph;
    float x = 1920.0f - kGutter - style.inset;
    for (auto it = items.rbegin(); it != items.rend(); ++it)
    {
        const float label = type.regular.measure(it->label, style.label);
        float glyphs = glyph_width(type, it->button);
        if (it->second != hui::ui::Button::none)
            glyphs += glyph_width(type, it->second) + 6.0f;
        const float width = glyphs * scale + style.gap + label;
        const float at = x - width;
        // The footer's own size draws untransformed, exactly as before the styles.
        const bool moved = scale != 1.0f || style.y != kHintY;
        if (moved)
            list.push_transform(scale, at, kHintY, 0.0f, style.y - kHintY);
        float g = at + glyph(list, type, it->button, at, style.ink);
        if (it->second != hui::ui::Button::none)
            glyph(list, type, it->second, g + 6.0f, style.ink);
        if (moved)
            list.pop_transform();
        orbit::ui::text(list, type.regular, it->label, at + glyphs * scale + style.gap, style.y + style.label * (6.0f / 17.0f),
                        style.label, style.ink);
        x -= width + 32.0f;
    }
}

float hints_width(const Type &type, const std::vector<hui::ui::Hint> &items, const HintStyle &style)
{
    // Same layout as hints() above, with nothing drawn: just the leftmost edge it
    // would reach, so a caller can size a backing shape to fit before drawing it.
    const float scale = style.glyph / kHintGlyph;
    const float right_edge = 1920.0f - kGutter - style.inset;
    float x = right_edge;
    float left_edge = right_edge;
    for (auto it = items.rbegin(); it != items.rend(); ++it)
    {
        const float label = type.regular.measure(it->label, style.label);
        float glyphs = glyph_width(type, it->button);
        if (it->second != hui::ui::Button::none)
            glyphs += glyph_width(type, it->second) + 6.0f;
        const float width = glyphs * scale + style.gap + label;
        left_edge = x - width;
        x = left_edge - 32.0f;
    }
    return right_edge - left_edge;
}

float hint_at(DrawList &list, const Type &type, const hui::ui::Hint &item, float x, const HintStyle &style)
{
    // As hints() draws each item, from the left.
    const float scale = style.glyph / kHintGlyph;
    float glyphs = glyph_width(type, item.button);
    if (item.second != hui::ui::Button::none)
        glyphs += glyph_width(type, item.second) + 6.0f;
    list.push_transform(scale, x, kHintY, 0.0f, style.y - kHintY);
    const float g = x + glyph(list, type, item.button, x, style.ink);
    if (item.second != hui::ui::Button::none)
        glyph(list, type, item.second, g + 6.0f, style.ink);
    list.pop_transform();
    const float label = orbit::ui::text(list, type.regular, item.label, x + glyphs * scale + style.gap,
                                        style.y + style.label * (6.0f / 17.0f), style.label, style.ink);
    return glyphs * scale + style.gap + label;
}

float controls_grid(DrawList *list, const Type &type, const std::vector<hui::ui::Hint> &items, float x, float y, float width,
                    float step, HintStyle style)
{
    const int rows = (static_cast<int>(items.size()) + 1) / 2;
    for (int i = 0; list != nullptr && i < static_cast<int>(items.size()); ++i)
    {
        style.y = y + step * 0.5f + static_cast<float>(i / 2) * step;
        hint_at(*list, type, items[static_cast<std::size_t>(i)], x + static_cast<float>(i % 2) * width * 0.5f, style);
    }
    return static_cast<float>(rows) * step;
}

void Ease::update(float dt, float rate)
{
    const float k = 1.0f - std::exp(-rate * dt);
    value += (target - value) * k;
    if (std::fabs(target - value) < 0.0005f)
        value = target;
}

} // namespace orbit::ui
