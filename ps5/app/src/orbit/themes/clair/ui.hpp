// Orbit Store TV app - The storefront's look: tokens and drawing helpers.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The same design language as the browser storefront (docs/design.md): black
// layers, art that fills the screen, one white focus ring with a soft white
// glow, light large titles, pill buttons. Sizes are virtual 1920 x 1080 px.

#pragma once

#include "core/input.hpp"
#include "gfx/backdrop_spec.hpp"
#include "gfx/draw_list.hpp"
#include "orbit/screen.hpp"
#include "ui/fonts.hpp"
#include "ui/glyphs.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace orbit::clair::ui
{

using hui::gfx::Align;
using hui::gfx::Color;
using hui::gfx::DrawList;
using hui::gfx::Rect;

namespace color
{
// Store's palette. Cinema draws Store's Library, Files and Downloads in its own
// warm one (use_cinema), as the browser's Cinema restyles Store's pages.
inline Color night0 = Color::rgb(0x000000);
inline Color night1 = Color::rgb(0x080808);
inline Color night2 = Color::rgb(0x151515);
inline Color night3 = Color::rgb(0x242424);
inline Color glow = Color::rgb(0x181818);
inline Color text = Color::rgb(0xffffff);
inline Color text2 = Color::rgb(0xd0d0d0);
inline Color text3 = Color::rgb(0xa1a1a1);
inline Color action = Color::rgb(0xffffff);
inline Color action_hi = Color::rgb(0xe0e0e0);
inline Color ok = Color::rgb(0xffffff);
inline Color bad = Color::rgb(0xffffff);
inline Color line = Color::rgb(0xffffff, 0.16f);
// A game saved to favourites: the heart is filled with this.
inline Color heart = Color::rgb(0xe5384f);
// The space ring in the download options: this game fits / does not fit.
inline Color fits = Color::rgb(0x4ade80);
inline Color short_of = Color::rgb(0xff5c5c);
// Fields are tonal surfaces, not outlines (the browser's --field tokens).
inline Color field = Color::rgb(0xffffff, 0.075f);
inline Color field_open = Color::rgb(0xffffff, 0.145f);
inline Color field_edge = Color::rgb(0xffffff, 0.06f);
// Over game art they are dark glass, so text stays readable on bright covers.
inline Color glass = Color::rgb(0x080808, 0.62f);
inline Color glass_on = Color::rgb(0x202020, 0.82f);
// An open list: a frosted panel over the screen.
inline Color popover = Color::rgb(0x141414, 0.9f);
// Small labels and progress bars: white in Store, gold in Cinema.
inline Color accent = Color::rgb(0xffffff);
// The palette for the interface about to be drawn.
void use_cinema(bool cinema, bool atlas = false);
} // namespace color

constexpr float kGutter = 100.0f;     // left and right page margin
constexpr float kArtRadius = 14.0f;   // covers and art
constexpr float kPanelRadius = 22.0f; // dialogs
// The top of every screen's shared 10%-of-height bottom margin (owner,
// 2026-12-30), i.e. Accueil's own white band at its narrowest. Scrollable
// content must not be allowed past this y, or the margin (drawn after, in
// the overlay) visibly clips its bottom edge.
constexpr float kContentBottom = 0.90f * 1080.0f;

// The faces the app draws with (SIL Open Font License). Store uses the four
// Inter faces; the other interfaces add their own, and fall back to Inter
// when a face is missing or lacks a letter (Sora is Latin only).
// The slot shape itself (orbit::Type, screen.hpp) is shared across themes;
// this alias keeps every existing "ui::Type" reference in this theme working.
using Type = orbit::Type;

// face when it can draw every letter of value, else fallback.
const hui::ui::FontRef &face(const hui::ui::FontRef &face, const hui::ui::FontRef &fallback,
                             std::string_view value);

// One line of text; x is the left edge, centre or right edge. Returns its width.
float text(DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x,
           float baseline, float size, Color color, Align align = Align::left);
// The same, shortened with an ellipsis to fit max_width.
float text_fit(DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x,
               float baseline, float size, float max_width, Color color, Align align = Align::left);
// The largest size from `size` down to `smallest` at which value fits max_width.
float fit_size(const hui::ui::FontRef &font, std::string_view value, float size, float smallest,
               float max_width);
// Wrapped text from its first baseline; returns the baseline after the last line.
float paragraph(DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x,
                float baseline, float size, float width, float line_height, Color color,
                int max_lines, Align align = Align::left);

// The focus ring: white, 3 px, outside the shape, with a soft white glow.
// amount (0..1) fades it in and out. Draw it before the shape it surrounds,
// so the glow sits behind it like a box-shadow.
void focus_ring(DrawList &list, const Rect &r, float radius, float amount);

// A soft resting drop shadow under a game-art tile (cover, banner, icon,
// screenshot...), lifting it off whatever sits behind it. Draw it before the
// tile's own fill/image, same spot every call site already draws its focus
// ring from (the tile's own rect and corner radius).
void art_shadow(DrawList &list, const Rect &r, float radius);

enum class ButtonKind : std::uint8_t
{
    primary,   // white action with dark text
    light,     // white storefront action
    secondary, // translucent white
    danger,
};
// The browser's .primary: 0.75 rem padding around a 1 rem label.
constexpr float kButtonHeight = 54.0f;
// A small line icon that can sit left of a button's label.
enum class Glyph
{
    none,
    mount,   // a disc going in
    unmount, // eject
    copy,    // two sheets
    move,    // an arrow to a bar
    trash,   // a bin
};
void glyph(DrawList &list, Glyph which, float cx, float cy, float size, Color ink);
float button_width(const Type &type, std::string_view label, float size = 20.0f,
                   ButtonKind kind = ButtonKind::primary, Glyph with = Glyph::none);
// The one state rule for every pill: resting = faint translucent fill with a
// thin edge; active (chosen, the cursor elsewhere) = a little paler; focus
// (the cursor on it) = solid white. plain_rest draws nothing at rest (text tabs).
// Draws the ring and the fill; state_ink() is the matching text colour.
void state_fill(DrawList &list, const Rect &r, float radius, float focus, bool active = false,
                bool plain_rest = false);
Color state_ink(float focus, bool active = false, bool plain_rest = false);
// A pill button. focus (0..1) draws the ring and grows a primary button.
void button(DrawList &list, const Type &type, const Rect &r, std::string_view label,
            ButtonKind kind, float focus, bool enabled = true, float size = 20.0f,
            bool active = false, Glyph with = Glyph::none);

// A small rounded label ("PS5", a genre, a status). Returns its width.
float chip(DrawList &list, const Type &type, float x, float cy, std::string_view label, Color fill,
           Color ink, float size = 20.0f, Color border = Color{0, 0, 0, 0});

// Draws a texture to fill r, cropping the overflow (CSS object-fit: cover);
// anchor_x/y place the crop as object-position does (0.5 centres it).
void image_cover(DrawList &list, std::uint32_t texture, int width, int height, const Rect &r,
                 Color tint, float radius = 0.0f, float anchor_x = 0.5f, float anchor_y = 0.5f);
// Draws a texture to fill r exactly, edge to edge - no crop, no letterbox
// (CSS object-fit: fill); stretches/squashes the image when its own aspect
// ratio doesn't match r's (owner, 2026-12-30: every game/app cover now uses
// this instead of image_cover above, distortion and all - a deliberate,
// temporary call, pending better-fitted art).
void image_stretch(DrawList &list, std::uint32_t texture, int width, int height, const Rect &r,
                   Color tint, float radius = 0.0f);
// What a cover shows before (or instead of) its art: a dark plate with the title.
void cover_placeholder(DrawList &list, const Type &type, const Rect &r, std::string_view title,
                       float radius);

void progress_bar(DrawList &list, const Rect &r, float fraction, Color fill);

// The browser's .modal: a dark panel with a hairline edge and a deep shadow.
void modal(DrawList &list, const Rect &r);
// A field's surface: the fill, with a hairline of light along its top edge.
void surface(DrawList &list, const Rect &r, float radius, Color fill);

// The browser's Select. A .field label above the trigger, when given.
constexpr float kFieldHeight = 58.0f; // .select-trigger: 2.9 rem
enum class FieldLook : std::uint8_t
{
    box,   // forms and dialogs
    pill,  // filter rows, beside the search pill
    glass, // over game art
};

void icon_check(DrawList &list, float cx, float cy, float size, Color ink, float thickness = 3.0f);
void icon_storage(DrawList &list, float cx, float cy, float size, Color ink);

// A frosted "verre poli" pill: a soft shadow lifting it off the page, the
// blurred scene under a faint tint, a brighter sheen along the top half and a
// hairline catch-light at the top inner edge, then a thin outer border — the
// pill behind the top tabs and the bottom hint row on every vitrine screen.
// Requires frame.glass = true that frame (texture is Frame::glass_texture).
void glass_pill(DrawList &list, std::uint32_t glass_texture, const Rect &r);

// A hint row in the bottom-right corner, drawn as the browser's footer, or
// where and as large as an interface's design puts it (y is the row's middle).
struct HintStyle
{
    float y = 1038.0f;
    float label = 17.0f;
    float glyph = 30.0f;
    float gap = 10.0f; // between a glyph and its label
    Color ink = color::text;
    float inset = 0.0f; // from the right gutter, for a row inside a pill
};
// vitrine supplies the real button-glyph images (owner, 2026-12-30: the same
// ones the Accueil carousel's hint row uses); a face button whose image
// failed to load falls back to the plain drawn ring-and-symbol as before.
void hints(DrawList &list, const Type &type, const std::vector<hui::ui::Hint> &items, const VitrineArt &vitrine,
           const HintStyle &style = {});
// The hint row's own total width, right-aligned at the gutter like hints() itself:
// for sizing a backing shape (a pill, a plate) to fit it without drawing it twice.
float hints_width(const Type &type, const std::vector<hui::ui::Hint> &items, const HintStyle &style = {});
// One hint from its left edge x (style.y its middle); returns its width.
float hint_at(DrawList &list, const Type &type, const hui::ui::Hint &item, const VitrineArt &vitrine, float x,
             const HintStyle &style);
// Every button, once: hints in two columns from (x, y) across width, a row
// every `step` px. Returns the height.
float controls_grid(DrawList *list, const Type &type, const std::vector<hui::ui::Hint> &items, const VitrineArt &vitrine,
                    float x, float y, float width, float step, HintStyle style);

// A value that eases toward a target (focus fades, scrolling, crossfades).
struct Ease
{
    float value = 0.0f;
    float target = 0.0f;
    void snap(float v)
    {
        value = target = v;
    }
    void update(float dt, float rate = 14.0f);
};

} // namespace orbit::clair::ui
