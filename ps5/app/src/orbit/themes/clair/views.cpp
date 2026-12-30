// Orbit Store TV app - Drawing shared by the screens: covers, tiles, backdrops.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>

namespace orbit::clair
{

namespace
{

// New art appears at once (0), or fades in over this long.
constexpr float kArtFade = 0.0f;

// Same blue as Explorer's own tile selector (owner, 2026-12-30: Parcourir and
// Rechercher's grids now share that exact selector instead of the white
// focus_ring every other focused control gets).
constexpr std::uint32_t kAccent = 0x4893df;

float art_alpha(const Context &ctx, const Artwork &art)
{
    (void)ctx;
    if (kArtFade <= 0.0f)
        return 1.0f;
    const double age = now_seconds() - art.ready_at;
    return std::clamp(static_cast<float>(age / kArtFade), 0.0f, 1.0f);
}

// ---- the 3 Install/Update/DLC buttons' own release lookups (moved here from
// Discover's own discover.cpp, 2026-12-31, now that the game page and every
// Catégorie carousel call install_button_enabled/activate_install_button too) ----

// Same convention as Géode's own pack_list()/tagged() (its discover_looks.cpp):
// the server tags a release by repurposing its tagline as one of a few fixed
// words, trimmed and upper-cased.
bool release_tagged(const Release &r, const char *tag)
{
    std::string t;
    for (const char c : r.tagline)
        if (c != ' ' && c != '\t')
            t.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return t == tag;
}

// The game's own installable file: the first release that isn't a DLC, an
// update pack or an Application (same rule as Géode's own game_file()).
const Release *primary_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (!release_tagged(r, "DLC") && !release_tagged(r, "UPDATES") && !release_tagged(r, "APPS"))
            return &r;
    return game.releases.empty() ? nullptr : &game.releases.front();
}

// A catalogue file that is this game's own patch, if the server has one
// (tagged UPDATES) - distinct from a Sony system patch, which has no
// release/id of its own and goes through Store::game_update_job() instead.
const Release *update_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (release_tagged(r, "UPDATES"))
            return &r;
    return nullptr;
}

// Every DLC file for this game: its own catalogue releases tagged DLC, plus
// any add-on game's own releases (same games Géode's "Install all" lists,
// trimmed to just the release ids "Installer les DLC" needs to queue).
std::vector<const Release *> dlc_releases(const Snapshot &state, const Game &game)
{
    std::vector<const Release *> out;
    for (const Release &r : game.releases)
        if (release_tagged(r, "DLC"))
            out.push_back(&r);
    for (const Game &addon : state.addons)
        if (addon.base_game_id == game.id)
            for (const Release &r : addon.releases)
                out.push_back(&r);
    return out;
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
        // Edge to edge, no crop (owner, 2026-12-30): a cover shows whole and
        // stretched to this frame's own aspect, distortion and all, rather
        // than cropped to it.
        ui::image_stretch(list, art->texture, art->width, art->height, r,
                          ui::Color::rgb(0xffffff, alpha * opacity), radius);
}

void draw_platform_badge(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r, float scale,
                          float opacity)
{
    // Same badge Parcourir/Rechercher's own grids draw (draw_tile above, and
    // their own PS5 badge in browse_looks.cpp): black pill, platform name,
    // top-left of the cover - just scaled to this cover's own size so the
    // carousel's selected cover gets a bigger badge than a side thumbnail's
    // (owner, 2026-12-30).
    const char *label = game.platform == "ps4" ? "PS4" : "PS5";
    constexpr float kBaseMargin = 10.0f, kBaseW = 58.0f, kBaseH = 29.0f, kBaseRadius = 7.0f, kBaseFont = 16.0f;
    const ui::Rect badge{r.x + kBaseMargin * scale, r.y + kBaseMargin * scale, kBaseW * scale, kBaseH * scale};
    list.rounded_rect(badge, kBaseRadius * scale, ui::Color::rgb(0x141414, opacity * 0.9f));
    ui::text(list, ctx.type.medium, label, badge.cx(), badge.y + badge.h * 0.69f, kBaseFont * scale,
             ui::color::text.with_alpha(opacity), ui::Align::center);
}

void draw_favourite_heart(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r, float scale,
                          float opacity)
{
    if (!game.addon_id.empty())
        return; // an add-on has no favourite of its own
    constexpr float kBaseMargin = 10.0f, kBaseSize = 29.0f; // same footprint as the platform badge
    const float size = kBaseSize * scale;
    const float cx = r.x + r.w - kBaseMargin * scale - size * 0.5f;
    const float cy = r.y + r.h - kBaseMargin * scale - size * 0.5f;
    const bool fav = ctx.store.state().favourite(game.id);
    icons::draw(list, fav ? icons::Icon::heart_fill : icons::Icon::heart, cx, cy, size,
                fav ? ui::color::heart.with_alpha(opacity) : ui::Color::rgb(0xffffff, opacity * 0.85f));
}

bool install_button_enabled(Context &ctx, const Game &game, int btn)
{
    const Snapshot &state = ctx.store.state();
    const CollectionState owned = game_state(game, state.jobs, state.library_games());
    const bool installed = owned.kind == CollectionState::Kind::library;
    if (btn == 0) // Install
        return !installed && primary_release(game) != nullptr;
    if (btn == 1) // Update
    {
        if (!installed)
            return false;
        if (update_release(game) != nullptr)
            return true;
        const std::string title_id = game.releases.empty() ? game.id : game.releases.front().title_id;
        for (const GameUpdateItem &item : state.game_update_status.games)
            if (item.title_id == title_id)
                return true;
        return false;
    }
    return !dlc_releases(state, game).empty(); // Install every DLC
}

std::string install_button_label(int btn)
{
    switch (btn)
    {
    case 0:
        return tr("Install the game");
    case 1:
        return tr("Update the game");
    default:
        return tr("Install all DLC");
    }
}

void activate_install_button(Context &ctx, const Game &game, int btn, Feedback &feedback)
{
    if (!install_button_enabled(ctx, game, btn))
    {
        refuse(feedback, {});
        return;
    }
    const Snapshot &state = ctx.store.state();
    const int drive_at = default_drive(state.drives, state.system.preferred_storage);
    if (drive_at < 0)
    {
        refuse(feedback, {});
        return;
    }
    const std::string &drive_id = state.drives[static_cast<std::size_t>(drive_at)].id;
    if (btn == 0)
    {
        if (const Release *release = primary_release(game))
            ctx.store.download(release->id, drive_id);
    }
    else if (btn == 1)
    {
        if (const Release *release = update_release(game))
            ctx.store.download(release->id, drive_id);
        else
        {
            const std::string title_id = game.releases.empty() ? game.id : game.releases.front().title_id;
            for (const GameUpdateItem &item : state.game_update_status.games)
                if (item.title_id == title_id)
                {
                    ctx.store.game_update_job("download", item.title_id);
                    break;
                }
        }
    }
    else
    {
        for (const Release *release : dlc_releases(state, game))
            if (!release->id.empty())
                ctx.store.download(release->id, drive_id);
    }
    feedback.play(hui::audio::Cue::select);
}

void draw_install_buttons(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, float left,
                          float width, float cover_bottom, int btn_focus)
{
    constexpr float kBtnH = 64.0f;
    constexpr int kBtnCount = 3;
    const float avail = 1080.0f - cover_bottom;
    const float gap = (avail - static_cast<float>(kBtnCount) * kBtnH) / static_cast<float>(kBtnCount + 1);
    for (int i = 0; i < kBtnCount; ++i)
    {
        const ui::Rect r{left, cover_bottom + gap * static_cast<float>(i + 1) + kBtnH * static_cast<float>(i), width,
                         kBtnH};
        const bool enabled = install_button_enabled(ctx, game, i);
        const bool btn_focused = btn_focus == i;
        if (btn_focused)
            list.shadow({r.x, r.y + 10.0f, r.w, r.h}, 6.0f, 26.0f, ui::Color::rgb(0x000000, 0.5f));
        list.rounded_rect(r, 6.0f, ui::Color::rgb(0xffffff, enabled ? 1.0f : 0.6f));
        if (btn_focused)
            // Same 6px blue selector as the Store's own grids (owner, 2026-12-30).
            list.bordered_rect(r, 6.0f, {0, 0, 0, 0}, 6.0f, ui::Color::rgb(kAccent));
        ui::text(list, type.semibold, install_button_label(i), r.cx(), r.cy() + 7.0f, 18.0f,
                  ui::Color::rgb(0x111111, enabled ? 1.0f : 0.45f), ui::Align::center);
    }
}

void draw_tile(Context &ctx, hui::gfx::DrawList &list, const Game &game, const ui::Rect &r,
               float focus, float current, float opacity)
{
    // Fixed-size covers preserve the grid; the ring carries focus.
    const float scale = 1.0f;
    list.push_transform(scale, r.cx(), r.cy(), 0.0f, 0.0f);
    // Same selector as Explorer's own grid (owner, 2026-12-30): a deep-relief
    // shadow plus a thick blue ring, not the white focus_ring every other
    // focused control gets.
    const float amount = focus * opacity;
    if (amount > 0.01f)
        list.shadow({r.x, r.y + 12.0f, r.w, r.h}, ui::kArtRadius, 30.0f, ui::Color::rgb(0x000000, 0.55f * amount));
    draw_cover(ctx, list, game, r, ui::kArtRadius, opacity);
    if (game.platform == "ps4") {
        const ui::Rect badge{r.x + 10, r.y + 10, 58, 29};
        list.rounded_rect(badge, 7, ui::Color::rgb(0x141414, opacity * 0.9f));
        ui::text(list, ctx.type.medium, "PS4", badge.cx(), badge.y + 20, 16,
                 ui::color::text.with_alpha(opacity), ui::Align::center);
    }
    if (amount > 0.01f)
        list.bordered_rect(r.inset(-5.0f), ui::kArtRadius + 5.0f, ui::Color{0, 0, 0, 0}, 6.0f,
                           ui::Color::rgb(kAccent, amount));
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
    // Exact figures from the locked mockup's .top-nav/.nav-tab/.nav-pill, at
    // 19.2 px per cqw/vw (1920x1080): top:2.2%, gap:1.6%, nav-tab 1.05vw/padding
    // .6%x2.4%, nav-pill (L1/R1) 0.95vw/padding .5%x1.3%. Boutique and Réglages
    // sit on the light background, so they use #stage.is-light-nav's dark-on-light
    // palette instead of the default light-on-dark one (Accueil).
    const bool light = active != 0;
    constexpr float kTopY = 0.022f * 1080.0f;
    constexpr float kGap = 0.016f * 1920.0f;
    constexpr float kTabSize = 1.05f * 19.2f;
    constexpr float kTabPadV = 0.006f * 1080.0f;
    constexpr float kTabPadH = 0.024f * 1920.0f;
    constexpr float kPillSize = 0.95f * 19.2f;
    constexpr float kPillPadV = 0.005f * 1080.0f;
    constexpr float kPillPadH = 0.013f * 1920.0f;
    constexpr float kTabHeight = kTabSize * 1.2f + 2.0f * kTabPadV;
    constexpr float kPillHeight = kPillSize * 1.2f + 2.0f * kPillPadV;
    constexpr float kCenterY = kTopY + kTabHeight * 0.5f;
    const Color tab_ink = light ? Color::rgb(0x555555) : Color::rgb(0xdddddd);
    const Color active_bg = light ? Color::rgb(0x111111) : Color::rgb(0x000000, 0.55f);
    const Color pill_bg = light ? Color::rgb(0x000000, 0.07f) : Color::rgb(0xffffff, 0.12f);
    const Color pill_ink = light ? Color::rgb(0x222222) : Color::rgb(0xffffff);
    struct Pill
    {
        std::string label;
        bool active;
        bool side; // L1/R1, the smaller pill style
    };
    const Pill pills[] = {{"L1", false, true}, {tr("Home"), active == 0, false}, {tr("Store"), active == 1, false},
                          {tr("Settings"), active == 2, false}, {"R1", false, true}};
    float widths[5];
    float total = 0.0f;
    for (int i = 0; i < 5; ++i)
    {
        const float size = pills[i].side ? kPillSize : kTabSize;
        const float pad = pills[i].side ? kPillPadH : kTabPadH;
        widths[i] = type.semibold.measure(pills[i].label, size) + 2.0f * pad;
        total += widths[i] + (i > 0 ? kGap : 0.0f);
    }
    float x = 960.0f - total * 0.5f;
    for (int i = 0; i < 5; ++i)
    {
        const float height = pills[i].side ? kPillHeight : kTabHeight;
        const float size = pills[i].side ? kPillSize : kTabSize;
        const ui::Rect pill{x, kCenterY - height * 0.5f, widths[i], height};
        if (pills[i].side)
            list.rounded_rect(pill, height * 0.5f, pill_bg);
        else if (pills[i].active)
            list.rounded_rect(pill, height * 0.5f, active_bg);
        const Color ink = pills[i].side ? pill_ink : (pills[i].active ? Color::rgb(0xffffff) : tab_ink);
        ui::text(list, type.semibold, pills[i].label, pill.cx(), kCenterY + size * 0.35f, size, ink,
                  ui::Align::center);
        x += widths[i] + kGap;
    }

    // The clock, at the top right (owner, 2026-12-30: cn::atlas_bar's own
    // copy, same spot/size/palette, isn't drawn for Réglages — app.cpp skips
    // cn::chapters() there to avoid a second full top bar on top of this one
    // — so Réglages went without a clock at all; this is everyone's one copy
    // now, wherever this function is the screen's own top nav).
    {
        const long long local = static_cast<long long>(std::time(nullptr)) + look::utc_offset() * 60LL;
        const int minutes = static_cast<int>(((local / 60) % 1440 + 1440) % 1440);
        char clock[8];
        std::snprintf(clock, sizeof clock, "%02d:%02d", minutes / 60, minutes % 60);
        constexpr float kRight = 1920.0f - 0.05f * 1920.0f;
        constexpr float kClockSize = 21.12f;
        ui::text(list, type.semibold, clock, kRight, kCenterY + kClockSize * 0.35f, kClockSize,
                  light ? Color::rgb(0x111111) : Color::rgb(0xffffff), ui::Align::right);
    }
}

} // namespace orbit::clair
