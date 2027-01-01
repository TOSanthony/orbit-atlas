// Orbit Store TV app - Clair: legacy shared view helpers.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Clair's own Accueil (discover.cpp/discover_looks.cpp) no longer needs these,
// but Boutique, Réglages and the game page are still byte-for-byte
// renamespaced copies of Géode's (not yet redesigned for Clair - see the
// project notes), and they call these free helpers, which used to live
// alongside Géode's old DiscoverScreen in discover_looks.cpp. Kept here
// verbatim (copied from the untouched Géode original, renamespaced the same
// way the rest of this theme was) so the theme still links; drop whichever
// of these become unused once Boutique/Réglages/the game page get their own
// Clair-styled rendering.

#include "orbit/themes/clair/appearance.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"
#include "orbit/themes/clair/screens.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

namespace orbit::clair
{



Intent game_primary(const Snapshot &state, const Game &game)
{
    // Its download in Downloads, its copy in Library, or its page, where a
    // new download is set up.
    Intent intent;
    const CollectionState now = game_state(game, state.jobs, state.library_games());
    if (now.job != nullptr)
    {
        intent.kind = Intent::Kind::show_job;
        intent.id = now.job->id;
    }
    else if (now.kind == CollectionState::Kind::library && now.library != nullptr)
    {
        intent.kind = Intent::Kind::show_library;
        intent.id = now.library->title_id;
        intent.detail = now.library->source_key;
    }
    else
    {
        intent.kind = Intent::Kind::open_game;
        intent.id = game.id;
    }
    return intent;
}

// ---------------------------------------------------------------- Cinema

namespace
{
// Genre, year (or release date) and platform.
std::string cinema_kicker(const Game &game, bool dated)
{
    const bool ps4 = !game.releases.empty() && game.releases.front().platform == "ps4";
    std::string kicker;
    if (!game.genre.empty())
        kicker = i18n::genre(game.genre);
    if (dated && !game.release_date.empty())
        kicker += (kicker.empty() ? "" : " \xC2\xB7 ") + tr("Released {date}", {{"date", format_date(game.release_date)}});
    else if (game.release_date.size() >= 4)
        kicker += (kicker.empty() ? "" : " \xC2\xB7 ") + game.release_date.substr(0, 4);
    return kicker + (kicker.empty() ? "" : " \xC2\xB7 ") + std::string(ps4 ? "PS4" : "PS5");
}
} // namespace

cn::Stage cinema_stage(const Game &game, bool dated, float y)
{
    cn::Stage stage;
    stage.kicker = cinema_kicker(game, dated);
    stage.title = game.title;
    stage.tag = game.tagline;
    stage.y = y;
    return stage;
}

void cinema_strip(Context &ctx, hui::gfx::DrawList &out, const std::vector<int> &games, int at, std::string label, const std::vector<Game> *catalogue)
{
    // A window of frames round the focused game, each with its state.
    const Snapshot &state = ctx.store.state();
    std::vector<cn::Still> stills;
    const int first = at < 0 ? 0 : std::max(0, at - 4);
    const int last = std::min(static_cast<int>(games.size()) - 1, (at < 0 ? 0 : at) + 8);
    for (int i = first; i <= last; ++i)
    {
        const Game &g = (catalogue ? *catalogue : state.games)[static_cast<std::size_t>(games[static_cast<std::size_t>(i)])];
        cn::Still still;
        still.game = &g;
        const CollectionState gs = game_state(g, state.jobs, state.library_games());
        if (gs.label != nullptr && gs.label[0] != '\0')
            still.badge = tr(gs.label);
        stills.push_back(std::move(still));
    }
    cn::Strip strip;
    strip.label = !label.empty() || at < 0
                      ? std::move(label)
                      : tr("{n} of {count}", {{"n", i18n::count(at + 1)}, {"count", i18n::count(static_cast<long>(games.size()))}});
    if (at < 0)
    {
        strip.x = 100.0f;
        strip.y = 460.0f;
    }
    cn::draw_strip(ctx, out, stills, at < 0 ? -1 : at - first, strip);
}

namespace
{
int shelf_lines(const CinemaShelf &shelf)
{
    const int n = static_cast<int>(shelf.games->size());
    return shelf.grid ? std::max(1, (n + cn::kRowColumns - 1) / cn::kRowColumns) : 1;
}
float shelf_height(const CinemaShelf &shelf)
{
    const int lines = shelf_lines(shelf);
    return cn::kRowLabel + static_cast<float>(lines) * cn::kRowFrameH + static_cast<float>(lines - 1) * cn::kRowLineGap +
           cn::kRowSpace;
}
cn::Still cinema_still(const Snapshot &state, const Game &game)
{
    cn::Still still;
    still.game = &game;
    const CollectionState gs = game_state(game, state.jobs, state.library_games());
    if (gs.label != nullptr && gs.label[0] != '\0')
        still.badge = tr(gs.label);
    return still;
}
} // namespace

bool cinema_rows_move(std::vector<CinemaShelf> &shelves, int &shelf, Direction direction)
{
    if (shelf < 0 || shelf >= static_cast<int>(shelves.size()))
        return false;
    constexpr int kCols = cn::kRowColumns;
    CinemaShelf &here = shelves[static_cast<std::size_t>(shelf)];
    const int n = static_cast<int>(here.games->size());
    if (direction == Direction::left || direction == Direction::right)
    {
        // Along the line: a strip to its ends, a grid's line to its edges.
        const int step = direction == Direction::right ? 1 : -1;
        const int to = here.at + step;
        if (to < 0 || to >= n || (here.grid && to / kCols != here.at / kCols))
            return false;
        here.at = to;
        if (!here.grid)
            here.start = std::clamp(here.start, std::max(0, to - (kCols - 1)), to);
        return true;
    }
    if (direction != Direction::up && direction != Direction::down)
        return false;
    // Up and down keep the column the frame is in on screen.
    const int column = here.grid ? here.at % kCols : here.at - here.start;
    if (here.grid)
    {
        const int line = here.at / kCols + (direction == Direction::down ? 1 : -1);
        if (line >= 0 && line < shelf_lines(here))
        {
            here.at = std::min(n - 1, line * kCols + column);
            return true;
        }
    }
    const int to = shelf + (direction == Direction::down ? 1 : -1);
    if (to < 0 || to >= static_cast<int>(shelves.size()))
        return false;
    CinemaShelf &next = shelves[static_cast<std::size_t>(to)];
    const int count = static_cast<int>(next.games->size());
    if (next.grid)
        next.at = std::min(count - 1, (direction == Direction::down ? 0 : (shelf_lines(next) - 1) * kCols) + column);
    else
        next.at = std::min(count - 1, next.start + column);
    shelf = to;
    return true;
}

float cinema_rows_offset(const std::vector<CinemaShelf> &shelves, int shelf, float area)
{
    float offset = 0.0f, total = 0.0f;
    for (int i = 0; i < static_cast<int>(shelves.size()); ++i)
    {
        const CinemaShelf &s = shelves[static_cast<std::size_t>(i)];
        if (i < shelf)
            offset += shelf_height(s);
        else if (i == shelf && s.grid && s.at / cn::kRowColumns > 0)
            // A grid's later line at the top, its ring clear of the edge.
            offset += cn::kRowLabel + static_cast<float>(s.at / cn::kRowColumns) * (cn::kRowFrameH + cn::kRowLineGap) - 12.0f;
        total += shelf_height(s);
    }
    return std::clamp(offset, 0.0f, std::max(0.0f, total - area));
}

void draw_cinema_rows(Context &ctx, hui::gfx::DrawList &out, const std::vector<CinemaShelf> &shelves, int shelf, float top,
                      float bottom, float offset, bool page_focused)
{
    const Snapshot &state = ctx.store.state();
    constexpr int kCols = cn::kRowColumns;
    out.push_clip({0.0f, top, 1920.0f, bottom - top});
    float y = top - offset;
    for (int i = 0; i < static_cast<int>(shelves.size()) && y < bottom; ++i)
    {
        const CinemaShelf &s = shelves[static_cast<std::size_t>(i)];
        const float h = shelf_height(s);
        if (y + h < top)
        {
            y += h;
            continue;
        }
        // "NEW ON ORBIT · 3 OF 20" on the focused row, its count on the others.
        const long count = static_cast<long>(s.games->size());
        cn::draw_row_label(ctx, out,
                           s.label + " \xC2\xB7 " +
                               (i == shelf ? tr("{n} of {count}", {{"n", i18n::count(s.at + 1)}, {"count", i18n::count(count)}})
                                           : i18n::count(count)),
                           y);
        const float frames_y = y + cn::kRowLabel;
        const float pitch = cn::kRowFrameH + cn::kRowLineGap;
        const int first = s.grid ? std::max(0, static_cast<int>((top - frames_y) / pitch)) : 0;
        const int last = s.grid ? std::min(shelf_lines(s) - 1, static_cast<int>((bottom - frames_y) / pitch)) : 0;
        for (int line = first; line <= last; ++line)
        {
            // A grid's line, or the strip from its first frame on screen.
            const int from = s.grid ? line * kCols : s.start;
            const int to = s.grid ? std::min<int>(static_cast<int>(count), from + kCols)
                                  : std::min<int>(static_cast<int>(count), from + kCols + 1);
            std::vector<cn::Still> stills;
            for (int g = from; g < to; ++g)
                stills.push_back(cinema_still(state, (s.catalogue ? *s.catalogue : state.games)[static_cast<std::size_t>((*s.games)[static_cast<std::size_t>(g)])]));
            const int focused = page_focused && i == shelf && s.at >= from && s.at < to ? s.at - from : -1;
            cn::draw_row_frames(ctx, out, stills, focused, frames_y + static_cast<float>(line) * pitch);
        }
        y += h;
    }
    out.pop_clip();
}


std::string clock_text()
{
    const std::time_t now = std::time(nullptr) + static_cast<std::time_t>(look::utc_offset()) * 60;
    const std::tm *parts = std::gmtime(&now);
    char text[16] = "--:--";
    if (parts != nullptr)
        std::snprintf(text, sizeof text, "%02d:%02d", parts->tm_hour, parts->tm_min);
    return text;
}

const ui::Color kYellow = ui::Color::rgb(0xf4c542);
const ui::Color kBlue = ui::Color::rgb(0x3d7bff);
const ui::Color kWhite = ui::Color::rgb(0xffffff);
const ui::Color kClear{0, 0, 0, 0};

const ui::Color kVitrineBlue = ui::Color::rgb(0x0072ce); // PlayStation blue


// The PlayStation mark, filled, from three outlines in a 1092 x 840 drawing.
void draw_playstation_mark(hui::gfx::DrawList &list, float left, float cy, float width, ui::Color c)
{
    static const char *const kShapes[3] = {
        "M410 140C500 155 600 185 650 202C780 250 832 320 832 450C832 560 790 605 720 605C690 605 665 595 645 585V335C645 290 630 272 605 270C590 270 578 290 578 315V940L410 885Z",
        "M376 590V688L205 748C175 760 170 775 190 785C220 800 270 795 300 782L376 750V838C300 852 200 855 100 820C40 800 20 770 22 755C25 725 40 715 60 700C90 685 130 672 150 665Z",
        "M610 665C680 640 740 633 800 633C880 633 940 645 985 663C1030 678 1055 700 1057 725C1057 750 1030 790 975 822L610 927V830L880 735C910 722 912 705 880 695C840 685 800 695 785 706L610 767Z"};
    const float s = width / 1092.0f, ox = left, oy = cy - 420.0f * s - 120.0f * s + 120.0f * s;
    for (const char *shape : kShapes)
    {
        std::vector<float> pts;
        float cx = 0.0f, cy2 = 0.0f;
        const char *p = shape;
        char cmd = 0;
        const auto number = [&p]() { char *end = nullptr; const float v = std::strtof(p, &end); p = end; return v; };
        while (*p != '\0')
        {
            if (std::isalpha(static_cast<unsigned char>(*p)))
                cmd = *p++;
            if (cmd == 'Z')
                break;
            if (cmd == 'M' || cmd == 'L')
            {
                cx = number();
                cy2 = number();
            }
            else if (cmd == 'H')
                cx = number();
            else if (cmd == 'V')
                cy2 = number();
            else if (cmd == 'C')
            {
                const float x1 = number(), y1 = number(), x2 = number(), y2 = number(), x3 = number(), y3 = number();
                for (int i = 1; i <= 12; ++i)
                {
                    const float u = static_cast<float>(i) / 12.0f, v = 1.0f - u;
                    const float a = v * v * v, b = 3.0f * v * v * u, d = 3.0f * v * u * u, e = u * u * u;
                    pts.push_back(ox + (a * cx + b * x1 + d * x2 + e * x3) * s);
                    pts.push_back(oy + (a * cy2 + b * y1 + d * y2 + e * y3 - 120.0f) * s);
                }
                cx = x3;
                cy2 = y3;
                continue;
            }
            pts.push_back(ox + cx * s);
            pts.push_back(oy + (cy2 - 120.0f) * s);
        }
        list.polygon(pts.data(), static_cast<int>(pts.size() / 2), c);
    }
}

// A thin white line that fades away at both ends.
void fading_line(hui::gfx::DrawList &list, float x, float top, float height)
{
    const float half = height * 0.5f;
    list.gradient_rect({x, top, 3.0f, half}, 0.0f, ui::Color::rgb(0xffffff, 0.0f), ui::Color::rgb(0xffffff, 0.95f));
    list.gradient_rect({x, top + half, 3.0f, half}, 0.0f, ui::Color::rgb(0xffffff, 0.95f), ui::Color::rgb(0xffffff, 0.0f));
}

// Small tracked upper-case text (Explorer's DÉCOUVRIR / EXPLORER / RECHERCHER tabs),
// the engine's own established style for tracked caps labels. Returns the text's width.
float tabs_text(hui::gfx::DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x, float baseline, float size, ui::Color color)
{
    const std::string up = hui::ui::upper(value);
    return hui::ui::text(list, font, up, x, baseline, size, color, ui::Align::left, size * 0.26f);
}


// The DÉCOUVRIR / EXPLORER / RECHERCHER / SETTINGS tabs, identical on every vitrine
// screen (Home, Explorer, Search, Settings): same position, same tracked-caps style,
// the active one underlined.
// active: 0 Discover, 1 Explore, 2 Search, 3 Settings.
void draw_geode_tabs(hui::gfx::DrawList &list, const ui::Type &type, float x, float baseline, int active)
{
    const ui::Color inactive = ui::Color::rgb(0x6b7399);
    // Mockup's own separator colour between tab labels (Accueil-Vitrine's hero menu).
    const ui::Color pipe = ui::Color::rgb(0x55597a);
    constexpr float kGap = 36.0f, kSize = 18.0f;
    float ux = x, uw = 0.0f;
    float w = tabs_text(list, type.semibold, tr("Discover"), x, baseline, kSize, active == 0 ? kWhite : inactive);
    if (active == 0) { ux = x; uw = w; }
    x += w + kGap * 0.5f;
    ui::text(list, type.semibold, "|", x, baseline, kSize, pipe);
    x += kGap * 0.5f;
    w = tabs_text(list, type.semibold, tr("Explore"), x, baseline, kSize, active == 1 ? kWhite : inactive);
    if (active == 1) { ux = x; uw = w; }
    x += w + kGap * 0.5f;
    ui::text(list, type.semibold, "|", x, baseline, kSize, pipe);
    x += kGap * 0.5f;
    w = tabs_text(list, type.semibold, tr("Search"), x, baseline, kSize, active == 2 ? kWhite : inactive);
    if (active == 2) { ux = x; uw = w; }
    x += w + kGap * 0.5f;
    ui::text(list, type.semibold, "|", x, baseline, kSize, pipe);
    x += kGap * 0.5f;
    w = tabs_text(list, type.semibold, tr("Settings"), x, baseline, kSize, active == 3 ? kWhite : inactive);
    if (active == 3) { ux = x; uw = w; }
    list.rounded_rect({ux, baseline + 12.0f, uw, 3.0f}, 1.5f, kVitrineBlue);
}


namespace
{
// Appends the points of a cubic curve (its first point is the current one).
void bezier(std::vector<float> &pts, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3)
{
    for (int i = 1; i <= 10; ++i)
    {
        const float u = static_cast<float>(i) / 10.0f, v = 1.0f - u;
        pts.push_back(v * v * v * x0 + 3.0f * v * v * u * x1 + 3.0f * v * u * u * x2 + u * u * u * x3);
        pts.push_back(v * v * v * y0 + 3.0f * v * v * u * y1 + 3.0f * v * u * u * y2 + u * u * u * y3);
    }
}

// A rounded line through the points (pairs of x, y).
void stroke_poly(hui::gfx::DrawList &list, const std::vector<float> &pts, float thickness, ui::Color color)
{
    const int n = static_cast<int>(pts.size() / 2);
    for (int i = 0; i < n; ++i)
    {
        list.circle(pts[2 * i], pts[2 * i + 1], thickness * 0.5f, color);
        if (i > 0)
            list.line(pts[2 * i - 2], pts[2 * i - 1], pts[2 * i], pts[2 * i + 1], thickness, color);
    }
}

// The three step icons, drawn like the mockup's 32-unit icons at u pixels a unit.
void draw_step_icon(hui::gfx::DrawList &list, int step, float cx, float cy, float u, ui::Color c)
{
    const float ox = cx - 16.0f * u, oy = cy - 16.0f * u, t = 2.2f * u;
    const auto P = [&](float x, float y) { return std::pair<float, float>{ox + x * u, oy + y * u}; };
    if (step == 0)
    {
        // Power: a stem and an open ring.
        list.line(ox + 16.0f * u, oy + 5.0f * u, ox + 16.0f * u, oy + 15.0f * u, t, c);
        list.circle(ox + 16.0f * u, oy + 5.0f * u, t * 0.5f, c);
        list.circle(ox + 16.0f * u, oy + 15.0f * u, t * 0.5f, c);
        list.arc(ox + 16.0f * u, oy + 16.1f * u, 10.0f * u + t * 0.5f, t, 0.7069f, 4.869f, c, true);
    }
    else if (step == 1)
    {
        // A book: two pages and the fold.
        std::vector<float> pts;
        const auto add = [&](float x, float y) { const auto p = P(x, y); pts.push_back(p.first); pts.push_back(p.second); };
        const auto curve = [&](float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3)
        {
            const auto a = P(x0, y0), b = P(x1, y1), d = P(x2, y2), e = P(x3, y3);
            bezier(pts, a.first, a.second, b.first, b.second, d.first, d.second, e.first, e.second);
        };
        add(5.0f, 6.5f);
        curve(5.0f, 6.5f, 9.0f, 5.0f, 13.0f, 5.5f, 16.0f, 8.0f);
        curve(16.0f, 8.0f, 19.0f, 5.5f, 23.0f, 5.0f, 27.0f, 6.5f);
        add(27.0f, 25.0f);
        curve(27.0f, 25.0f, 23.0f, 23.5f, 19.0f, 24.0f, 16.0f, 26.5f);
        curve(16.0f, 26.5f, 13.0f, 24.0f, 9.0f, 23.5f, 5.0f, 25.0f);
        add(5.0f, 6.5f);
        stroke_poly(list, pts, t, c);
        const auto a = P(16.0f, 8.0f), b = P(16.0f, 25.5f);
        list.line(a.first, a.second, b.first, b.second, t, c);
    }
    else
    {
        // A picture: its frame, a sun and a hill.
        list.bordered_rect({ox + 2.9f * u, oy + 4.9f * u, 26.2f * u, 22.2f * u}, 4.1f * u, kClear, t, c);
        list.ring(ox + 11.5f * u, oy + 13.0f * u, 3.3f * u, t, c);
        std::vector<float> hill;
        for (const auto &xy : {std::pair<float, float>{5.0f, 23.0f}, {12.0f, 17.0f}, {17.0f, 21.0f}, {21.0f, 18.0f}, {27.0f, 23.5f}})
        {
            const auto p = P(xy.first, xy.second);
            hill.push_back(p.first);
            hill.push_back(p.second);
        }
        stroke_poly(list, hill, t, c);
    }
}
} // namespace

void draw_startup_screen(hui::gfx::DrawList &list, const ui::Type &type, int step, float progress, const std::string &note,
                         const std::string &title, const std::string &body, float clock)
{
    if (title.empty())
    {
        (void)note; // the plain boot screen carries no text beside the bar
        (void)step; // nor any per-stage icon
        // The 4 PlayStation face-button glyphs, on one line, centred both ways
        // on a deep black background (app.cpp's own backdrop override) -
        // replaces the old traced Géode mark (owner, 2027-01-01). Same soft
        // breathing halo as before; the bar still fades in a moment later, with
        // a thin rail underneath it and nothing else on screen.
        constexpr float kCx = 960.0f, kCy = 540.0f, kHaloR = 140.0f;
        constexpr float kBarDelay = 0.5f, kBarFade = 0.4f;
        constexpr float kGlyphR = 34.0f;    // each symbol's own ring radius
        constexpr float kGlyphGap = 150.0f; // centre-to-centre spacing between the 4
        constexpr float kRing = 3.0f;       // stroke thickness
        const float pulse = 0.5f + 0.5f * std::sin(clock * 2.1f);
        // A wide, gentle falloff (spread far larger than the radius) so the glow
        // thins out gradually and never reaches the hard cut-off that read as a
        // circle traced on the background; the mark's own light simply dissolves
        // into the page. A second, tighter pass keeps a bit of brightness right
        // at the mark itself, under the wide diffuse one.
        list.glow({kCx - kHaloR, kCy - kHaloR, 2.0f * kHaloR, 2.0f * kHaloR}, kHaloR, kHaloR * 3.4f,
                  ui::Color::rgb(0xffffff, 0.12f + 0.09f * pulse));
        list.glow({kCx - kHaloR * 0.5f, kCy - kHaloR * 0.5f, kHaloR, kHaloR}, kHaloR * 0.5f, kHaloR * 1.1f,
                  ui::Color::rgb(0xffffff, 0.14f + 0.1f * pulse));
        // Triangle, Circle, Cross, Square: the controller's own clockwise
        // reading order, same shapes (and stroke look) as ui.cpp's own face-
        // button hint glyphs, just drawn much larger - and, unlike a static
        // display, each position cycles through a flip-in/hold/flip-out (scale
        // + rotation) then swaps to another, pseudo-randomly chosen symbol, one
        // slot after another (the owner's own Gemini reference code's cadence:
        // a 2s cycle per slot, each slot started 0.05s after the last).
        constexpr float kCycleSeconds = 2.0f;
        constexpr float kSlotDelays[4] = {0.0f, 0.05f, 0.10f, 0.15f};
        constexpr int kInitialKind[4] = {0, 3, 2, 1}; // Triangle, Square, Cross, Circle
        const auto ease_in_cubic = [](float u) { return u * u * u; };
        const auto ease_out_cubic = [](float u)
        {
            const float inv = 1.0f - u;
            return 1.0f - inv * inv * inv;
        };
        // A new symbol each time a slot's cycle wraps, deterministic from the
        // slot and cycle number alone (the draw function keeps no state of its
        // own between frames, so this stands in for the reference code's own
        // small per-slot random-number generator).
        const auto pseudo_random_kind = [](int slot, long long cycle)
        {
            std::uint32_t h = static_cast<std::uint32_t>(slot) * 2654435761u + static_cast<std::uint32_t>(cycle) * 40503u +
                              0x9e3779b9u;
            h ^= h >> 15;
            h *= 0x85ebca6bu;
            h ^= h >> 13;
            h *= 0xc2b2ae35u;
            h ^= h >> 16;
            return static_cast<int>(h % 4u);
        };
        const float start_x = kCx - kGlyphGap * 1.5f;
        const float base_s = kGlyphR * 0.42f; // symbol half-size at full scale, inside its ring
        for (int i = 0; i < 4; ++i)
        {
            const float cx = start_x + kGlyphGap * static_cast<float>(i);
            list.ring(cx, kCy, kGlyphR, kRing, kWhite); // the slot itself: always shown, never animated
            const float local = clock - kSlotDelays[i];
            if (local < 0.0f)
                continue; // this slot hasn't started its first cycle yet
            const long long cycle = static_cast<long long>(local / kCycleSeconds);
            const int kind = cycle == 0 ? kInitialKind[i] : pseudo_random_kind(i, cycle);
            const float t = (local - static_cast<float>(cycle) * kCycleSeconds) / kCycleSeconds;
            float scale, angle_deg;
            if (t < 0.40f)
            {
                const float u = t / 0.40f;
                scale = ease_out_cubic(u);
                angle_deg = -90.0f + 90.0f * ease_in_cubic(u);
            }
            else if (t <= 0.60f)
            {
                scale = 1.0f;
                angle_deg = 0.0f;
            }
            else
            {
                const float u = (t - 0.60f) / 0.40f;
                scale = 1.0f - ease_in_cubic(u);
                angle_deg = 90.0f * u;
            }
            if (scale <= 0.001f)
                continue; // mid-flip: nothing to draw this frame
            const ui::Color color = ui::Color::rgb(0xffffff, 0.6f);
            const float s = base_s * scale;
            const float angle = angle_deg * (3.14159265f / 180.0f);
            const float c = std::cos(angle), sn = std::sin(angle);
            // Rotates a point by (angle_deg) around the slot's own centre; every
            // shape but the circle (rotation-invariant) is built from these.
            const auto rot = [&](float dx, float dy)
            { return std::pair<float, float>{cx + dx * c - dy * sn, kCy + dx * sn + dy * c}; };
            switch (kind)
            {
            case 0: // Triangle
            {
                const auto a = rot(0.0f, -s * 1.15f), b = rot(-s, s * 0.75f), d = rot(s, s * 0.75f);
                list.line(a.first, a.second, b.first, b.second, kRing, color);
                list.line(b.first, b.second, d.first, d.second, kRing, color);
                list.line(d.first, d.second, a.first, a.second, kRing, color);
                break;
            }
            case 1: // Circle
                list.ring(cx, kCy, s, kRing, color);
                break;
            case 2: // Cross
            {
                const auto a = rot(-s, -s), b = rot(s, s), d = rot(-s, s), e = rot(s, -s);
                list.line(a.first, a.second, b.first, b.second, kRing, color);
                list.line(d.first, d.second, e.first, e.second, kRing, color);
                break;
            }
            case 3: // Square
            {
                const auto a = rot(-s, -s), b = rot(s, -s), d = rot(s, s), e = rot(-s, s);
                list.line(a.first, a.second, b.first, b.second, kRing, color);
                list.line(b.first, b.second, d.first, d.second, kRing, color);
                list.line(d.first, d.second, e.first, e.second, kRing, color);
                list.line(e.first, e.second, a.first, a.second, kRing, color);
                break;
            }
            }
        }
        const float bar_in = std::clamp((clock - kBarDelay) / kBarFade, 0.0f, 1.0f);
        if (progress >= 0.0f && bar_in > 0.0f)
        {
            list.push_opacity(bar_in);
            const float p = std::clamp(progress, 0.0f, 1.0f);
            constexpr float bw = 300.0f, by = 900.0f;
            const float bx = kCx - bw * 0.5f;
            list.rounded_rect({bx, by, bw, 4.0f}, 2.0f, ui::Color::rgb(0xffffff, 0.18f));
            if (p > 0.0f)
                list.rounded_rect({bx, by, std::max(4.0f, bw * p), 4.0f}, 2.0f, kWhite);
            list.pop_opacity();
        }
        return;
    }
    (void)clock; // the error layout below has no breathing glow to animate

    // The top line: the mark, the name and the time.
    draw_playstation_mark(list, 101.0f, 77.0f, 62.0f, kWhite);
    ui::text(list, type.regular, "PlayStation", 185.0f, 88.0f, 33.0f, kWhite);
    {
        // The Wi-Fi mark, left of the time.
        const std::string now = clock_text();
        const float w = ui::text(list, type.regular, now, 1822.0f, 88.0f, 33.0f, kWhite, ui::Align::right);
        icons::draw(list, icons::Icon::wifi, 1822.0f - w - 38.0f, 74.5f, 34.0f, kWhite, 2.6f);
    }
    ui::text_fit(list, type.semibold, title + ".", 101.0f, 404.0f, 124.0f, 1500.0f, kWhite);
    ui::paragraph(list, type.light, body, 101.0f, 520.0f, 42.0f, 1500.0f, 56.0f, kWhite, 2);

    // The three steps: the one under way is lit.
    const char *const labels[3] = {tr("Startup"), tr("Catalogue"), tr("Pictures")};
    for (int i = 0; i < 3; ++i)
    {
        const float cx = 101.0f + 75.0f + 190.0f * static_cast<float>(i);
        list.push_opacity(i == step ? 1.0f : 0.4f);
        const ui::Color tint = i == step ? kYellow : kWhite;
        draw_step_icon(list, i, cx, 692.0f, 2.0f, tint);
        ui::text(list, type.regular, labels[i], cx, 757.0f, 21.0f, tint, ui::Align::center);
        list.pop_opacity();
    }
}

void draw_fading_line(hui::gfx::DrawList &list, float x, float top, float height)
{
    fading_line(list, x, top, height);
}

} // namespace orbit::clair
