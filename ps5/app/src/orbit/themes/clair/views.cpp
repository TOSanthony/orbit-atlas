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

} // namespace

// Every DLC file for this game: its own catalogue releases tagged DLC, plus
// any add-on game's own releases (same games Géode's "Install all" lists,
// trimmed to just the release ids "Installer les DLC" needs to queue). Shared
// (not file-local) since the Accueil/Catégorie/fiche-jeu DLC row (2026-12-31)
// needs the list too, not just activate_install_button's "Install all".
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

// The release that carries a game's screenshots/trailers: same rule as
// Géode's own media_release() (discover_looks.cpp) - a Géode-server release
// that actually has shots/videos, falling back to the game's main release.
const Release *media_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (!release_tagged(r, "DLC") && !release_tagged(r, "UPDATES") && !release_tagged(r, "APPS") &&
            (r.screenshots > 0 || !r.videos.empty()))
            return &r;
    return primary_release(game);
}

// Screenshots then video thumbnails, in that order - how many tiles the
// media row (Accueil/Catégorie/fiche jeu, 2026-12-31) has for this game.
int media_count(const Game &game)
{
    const Release *media = media_release(game);
    if (media == nullptr)
        return 0;
    const int shots = std::clamp(media->screenshots, 0, api::kMaxMedia);
    const int videos = std::clamp(static_cast<int>(media->videos.size()), 0, api::kMaxMedia);
    return shots + videos;
}

// Which art kind the media row's tile `index` (0-based, screenshots then
// videos) shows, and whether it's a video (play icon overlay).
std::pair<api::ArtKind, bool> media_tile_kind(const Game &game, int index)
{
    const Release *media = media_release(game);
    const int shots = media == nullptr ? 0 : std::clamp(media->screenshots, 0, api::kMaxMedia);
    if (index < shots)
        return {api::shot_kind(index), false};
    return {api::video_kind(index - shots), true};
}

// The scrolling window a row's selected tile falls in once there are more
// items than fit: the window shifts by exactly one cell at a time, same as
// the validated mockup (owner, 2026-12-31) - stateless, from the selected
// index alone, so no extra per-screen field is needed.
int scroll_window(int selected, int count, int visible)
{
    const int max_window = std::max(0, count - visible);
    return std::clamp(selected - (visible - 1), 0, max_window);
}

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

// 3 buttons normally, but the Update/DLC pair is never anything but two
// permanently dead buttons when this game has neither (owner, 2027-01-01:
// "masquer les boutons DLC et Mettre à jour si le jeu n'a ni DLC ni mise à
// jour") - collapse down to just "Installer le jeu" then. Independent of
// `installed`/`owned` (unlike install_button_enabled's own Update check):
// this decides whether the row exists at all, not whether it's actionable
// right now.
int install_button_count(Context &ctx, const Game &game)
{
    const Snapshot &state = ctx.store.state();
    if (update_release(game) != nullptr || !dlc_releases(state, game).empty())
        return 3;
    const std::string title_id = game.releases.empty() ? game.id : game.releases.front().title_id;
    for (const GameUpdateItem &item : state.game_update_status.games)
        if (item.title_id == title_id)
            return 3;
    return 1;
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
                          float width, float top, float height, int btn_focus)
{
    // Same geometry as the mockup's #installCard: flex:1 each, 12px apart,
    // no leading/trailing gap, filling the slot's own height - normally 3
    // buttons, but just the one ("Installer le jeu") when there's no update
    // and no DLC for this game (install_button_count).
    constexpr float kGap = 12.0f;
    const int btn_count = install_button_count(ctx, game);
    const float btn_h =
        (height - static_cast<float>(btn_count - 1) * kGap) / static_cast<float>(btn_count);
    for (int i = 0; i < btn_count; ++i)
    {
        const ui::Rect r{left, top + static_cast<float>(i) * (btn_h + kGap), width, btn_h};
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

// One info-card row: the same spec icon Géode's own "about" panel uses
// (discover_looks.cpp), so both themes draw from the same VitrineArt set.
struct InfoSpec
{
    VitrineImage VitrineArt::*icon;
    std::string label;
    std::string value;
};

// Who made a game and how it plays, as label/value pairs - only what the
// server knows (game.genres/modes/developers/publishers are already
// human-readable strings from the catalogue, e.g. "Shooter / Arcade").
std::vector<InfoSpec> game_info_pairs(const Game &game)
{
    std::vector<InfoSpec> info;
    if (!game.developers.empty())
        info.push_back({&VitrineArt::spec_developer, tr("Developer"), game.developers});
    const std::string &makers = game.publishers.empty() ? game.publisher : game.publishers;
    if (!makers.empty() && makers != game.developers)
        info.push_back({&VitrineArt::spec_publisher, tr("Publisher"), makers});
    if (!game.release_date.empty())
        info.push_back({&VitrineArt::spec_release_date, tr("Release date"), format_date(game.release_date)});
    const std::string genres = game.genres.empty() ? game.genre : game.genres;
    if (!genres.empty())
        info.push_back({&VitrineArt::spec_genres, tr("Genre"), genres});
    if (!game.modes.empty())
    {
        // Same rule as Géode's own specs column: the modes text is the
        // server's free-form summary, so pick its icon from what it says
        // rather than always showing the generic one.
        std::string lower = game.modes;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const bool multi = lower.find("multiplayer") != std::string::npos ||
                           lower.find("co-operative") != std::string::npos ||
                           lower.find("cooperative") != std::string::npos ||
                           lower.find("online") != std::string::npos;
        const bool single = lower.find("single player") != std::string::npos;
        VitrineImage VitrineArt::*icon = multi && !single ? &VitrineArt::spec_multiplayer
                                        : single && !multi ? &VitrineArt::spec_single_player
                                                            : &VitrineArt::spec_modes;
        info.push_back({icon, tr("Modes"), game.modes});
    }
    if (const Release *release = primary_release(game))
        info.push_back({&VitrineArt::spec_storage, tr("Storage"), format_bytes(release->size_bytes)});
    return info;
}

// The mockup's "info" card (slot 1): up to 6 label/value rows, same hairline
// separators as the old decorative stat card it replaces, each with its own
// spec icon on the left - the same icons Géode's "about" panel draws (owner,
// 2027-01-01: "il manque les images a gauche des informations").
void draw_info_card(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, const ui::Rect &r,
                    bool focused)
{
    if (focused)
        list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 6.0f, 30.0f, ui::Color::rgb(0x000000, 0.55f));
    list.rounded_rect(r, 6.0f, ui::Color::rgb(0xffffff));
    if (focused)
        list.bordered_rect(r, 6.0f, {0, 0, 0, 0}, 6.0f, ui::Color::rgb(kAccent));
    const auto rows = game_info_pairs(game);
    const float pad_x = r.w * 0.08f, pad_y = r.h * 0.07f;
    const float row_h = (r.h - 2.0f * pad_y) / 6.0f;
    // Fixed label/value columns (icon + label on the left, value on the
    // right) instead of measuring each row - a long value (e.g. "Rockstar
    // Games, Take-Two Interactive") shrinks to fit its own column rather
    // than spilling left over the label (owner, 2027-01-01: "le texte ce
    // croise").
    constexpr float kIconH = 18.0f, kIconGap = 8.0f, kColumnGap = 10.0f;
    const float label_col_w = (r.w - 2.0f * pad_x) * 0.44f;
    const float value_x = r.x + r.w - pad_x;
    const float value_w = (r.w - 2.0f * pad_x) - label_col_w - kColumnGap;
    for (std::size_t i = 0; i < rows.size() && i < 6; ++i)
    {
        const float y = r.y + pad_y + row_h * static_cast<float>(i);
        if (i > 0)
            list.rounded_rect({r.x + pad_x, y, r.w - 2.0f * pad_x, 1.0f}, 0.0f, ui::Color::rgb(0x000000, 0.08f));
        float label_x = r.x + pad_x;
        const VitrineImage &icon = ctx.vitrine.*rows[i].icon;
        if (icon.valid())
        {
            const float icon_w = kIconH * static_cast<float>(icon.width) / static_cast<float>(icon.height);
            ui::image_stretch(list, icon.texture, icon.width, icon.height,
                              {label_x, y + row_h * 0.5f - kIconH * 0.5f, icon_w, kIconH}, ui::Color::rgb(0xffffff));
            label_x += icon_w + kIconGap;
        }
        ui::text(list, type.regular, rows[i].label, label_x, y + row_h * 0.38f, 14.0f, ui::Color::rgb(0x777777));
        float value_size = 16.0f;
        const std::string &value = rows[i].value;
        for (; value_size > 11.0f && type.semibold.font->measure(value, value_size) > value_w; value_size -= 1.0f)
        {
        }
        const std::string fitted = type.semibold.font->measure(value, value_size) > value_w
                                       ? type.semibold.font->fit(value, value_size, value_w)
                                       : value;
        ui::text(list, type.semibold, fitted, value_x, y + row_h * 0.62f, value_size,
                 ui::Color::rgb(0x111111), ui::Align::right);
    }
}

// The mockup's wide summary card (slots 2-3, 2 cells): the game's own blurb
// over a dark gradient plate, same palette as the hero's own scrim.
void draw_summary_card(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game,
                       const ui::Rect &r, bool focused)
{
    if (focused)
        list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 6.0f, 30.0f, ui::Color::rgb(0x000000, 0.55f));
    // Screenshot background, darkened, résumé on top - same recipe as Géode's
    // own "about" card (discover_looks.cpp): a real capture first, the cover
    // art as a fallback so the card is never a flat gradient when a shot
    // exists (owner, 2027-01-01).
    list.rounded_rect(r, 6.0f, ui::Color::rgb(0x24384f));
    const Release *media = media_release(game);
    const Artwork *shot = media != nullptr && media->screenshots > 0 ? ctx.art.get(game.id, api::shot_kind(0)) : nullptr;
    if (shot == nullptr || shot->width <= 0)
        shot = ctx.art.get(game.id, api::ArtKind::cover);
    if (shot != nullptr && shot->width > 0 && shot->height > 0)
        ui::image_cover(list, shot->texture, shot->width, shot->height, r, ui::Color::rgb(0xffffff), 6.0f);
    else
        list.gradient_rect(r, 6.0f, ui::Color::rgb(0x3d5a78, 0.7f), ui::Color::rgb(0x14212f, 0.9f));
    list.rounded_rect(r, 6.0f, ui::Color::rgb(0x15161d, 0.55f));
    if (focused)
        list.bordered_rect(r, 6.0f, {0, 0, 0, 0}, 6.0f, ui::Color::rgb(kAccent));
    const std::string &blurb = game.description.empty() ? game.tagline : game.description;
    const float pad = r.w * 0.06f;
    constexpr float kSize = 18.0f, kLineHeight = 1.35f * kSize;
    const int max_lines = std::max(1, static_cast<int>((r.h - 2.0f * pad) / kLineHeight));
    const float first_baseline = r.cy() - static_cast<float>(max_lines - 1) * kLineHeight * 0.5f + kSize * 0.36f;
    // Align::center centers each line ON x, not within [x, x+width] - give it
    // the card's own horizontal center, not its left edge (2026-12-31 fix:
    // text was spilling left, over the info card next to it).
    ui::paragraph(list, type.semibold, blurb, r.cx(), first_baseline, kSize, r.w - 2.0f * pad, kLineHeight,
                 ui::Color::rgb(0xffffff), max_lines, ui::Align::center);
}

// One rectangular tile (image on top, label below, outside the image): the
// mockup's shared shape for both the media row and the DLC row (2026-12-31).
void draw_media_tile(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, int index,
                     const ui::Rect &r, bool focused)
{
    const auto [kind, is_video] = media_tile_kind(game, index);
    const ui::Rect shot{r.x, r.y, r.w, r.w * 9.0f / 16.0f};
    const Artwork *art = ctx.art.get(game.id, kind);
    if (art != nullptr && art->width > 0)
        ui::image_cover(list, art->texture, art->width, art->height, shot, ui::Color::rgb(0xffffff), 4.0f);
    else
        list.rounded_rect(shot, 4.0f, ui::Color::rgb(0x333333));
    if (focused)
        list.bordered_rect(shot, 4.0f, {0, 0, 0, 0}, 3.0f, ui::Color::rgb(kAccent));
    if (is_video)
    {
        constexpr float kPlay = 52.0f;
        const ui::Rect disc{shot.cx() - kPlay * 0.5f, shot.cy() - kPlay * 0.5f, kPlay, kPlay};
        list.rounded_rect(disc, kPlay * 0.5f, ui::Color::rgb(0x000000, 0.45f));
        icons::draw(list, icons::Icon::play, disc.cx(), disc.cy(), kPlay * 0.45f, ui::Color::rgb(0xffffff));
    }
    const std::string label = is_video ? tr("Video {n}", {{"n", std::to_string(index + 1)}})
                                        : tr("Screenshot {n}", {{"n", std::to_string(index + 1)}});
    ui::text(list, type.semibold, label, r.x, shot.y + shot.h + r.h * 0.11f, 15.0f, ui::Color::rgb(0x333333));
}

// The mockup's media row (page 1): a windowed, horizontally scrolling strip
// of up to `visible` tiles out of `count`, starting at `x` (the first, always
// empty, slot stays blank - the caller already advanced past it).
void draw_media_row(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, float x,
                    float row_y, float cell_w, float row_h, float gap, int visible, int selected, bool row_focused)
{
    const int count = media_count(game);
    if (count <= 0)
        return;
    const int win = scroll_window(selected, count, visible);
    for (int slot = 0; slot < visible && win + slot < count; ++slot)
    {
        const int index = win + slot;
        const ui::Rect r{x + static_cast<float>(slot) * (cell_w + gap), row_y, cell_w, row_h};
        draw_media_tile(ctx, list, type, game, index, r, row_focused && index == selected);
    }
}

// A single DLC's own download/installed state (release_state scoped to just
// that release, not the whole game).
CollectionState dlc_tile_state(Context &ctx, const Release &release)
{
    const Snapshot &state = ctx.store.state();
    return release_state(release, state.jobs, state.library_games());
}

void activate_dlc_tile(Context &ctx, const Game &game, int index, Feedback &feedback)
{
    const Snapshot &state = ctx.store.state();
    const std::vector<const Release *> dlc = dlc_releases(state, game);
    if (index < 0 || static_cast<std::size_t>(index) >= dlc.size() || dlc[static_cast<std::size_t>(index)]->id.empty())
    {
        refuse(feedback, {});
        return;
    }
    const Release &release = *dlc[static_cast<std::size_t>(index)];
    if (dlc_tile_state(ctx, release).kind != CollectionState::Kind::none)
    {
        refuse(feedback, {});
        return;
    }
    const int drive_at = default_drive(state.drives, state.system.preferred_storage);
    if (drive_at < 0)
    {
        refuse(feedback, {});
        return;
    }
    ctx.store.download(release.id, state.drives[static_cast<std::size_t>(drive_at)].id);
    feedback.play(hui::audio::Cue::select);
}

// One DLC tile: fanart (the parent game's own cover - this engine has no
// per-DLC artwork of its own), its title, size and a download button, same
// shape as a media tile (owner's mockup, 2026-12-31: "mettre le fanart dans
// l'image et en dessous le titre puis un bouton installer par dlc").
void draw_dlc_tile(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game,
                   const Release &release, const ui::Rect &r, bool focused)
{
    // Height is a fraction of the row's own r.h, not of the cell's width
    // (unlike a media tile, which has no button under it): a 16:9 shot sized
    // off r.w left no room for the title/size/button below it, so the whole
    // tile overflowed past the row and touched the bottom hint bar (owner,
    // 2027-01-01: "le bouton telecharger est trop bas").
    const ui::Rect shot{r.x, r.y, r.w, r.h * 0.56f};
    draw_cover(ctx, list, game, shot, 4.0f);
    if (focused)
        list.bordered_rect(shot, 4.0f, {0, 0, 0, 0}, 3.0f, ui::Color::rgb(kAccent));
    const std::string title = release.title.empty() ? release.filename : release.title;
    const float label_y = shot.y + shot.h + r.h * 0.08f;
    ui::text(list, type.semibold, title, r.x, label_y, 15.0f, ui::Color::rgb(0x333333));
    ui::text(list, type.regular, format_bytes(release.size_bytes), r.x, label_y + r.h * 0.075f, 13.0f,
             ui::Color::rgb(0x777777));
    const CollectionState::Kind kind = dlc_tile_state(ctx, release).kind;
    const bool installed = kind == CollectionState::Kind::library;
    const bool downloading = kind == CollectionState::Kind::download;
    const ui::Rect btn{r.x, label_y + r.h * 0.17f, r.w, r.h * 0.15f};
    list.rounded_rect(btn, 6.0f, ui::Color::rgb(0xffffff, installed || downloading ? 0.6f : 1.0f));
    if (focused)
        list.bordered_rect(btn, 6.0f, {0, 0, 0, 0}, 3.0f, ui::Color::rgb(kAccent));
    const std::string label = installed ? tr("Installed") : downloading ? tr("Downloading") : tr("Download");
    ui::text(list, type.semibold, label, btn.cx(), btn.cy() + 6.0f, 16.0f,
             ui::Color::rgb(0x111111, installed || downloading ? 0.45f : 1.0f), ui::Align::center);
}

// The mockup's DLC row (page 2): same windowed scroll as the media row, this
// game's own add-ons (dlc_releases) instead of screenshots/videos.
void draw_dlc_row(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game, float x,
                  float row_y, float cell_w, float row_h, float gap, int visible, int selected, bool row_focused)
{
    const Snapshot &state = ctx.store.state();
    const std::vector<const Release *> dlc = dlc_releases(state, game);
    const int count = static_cast<int>(dlc.size());
    if (count <= 0)
        return;
    const int win = scroll_window(selected, count, visible);
    for (int slot = 0; slot < visible && win + slot < count; ++slot)
    {
        const int index = win + slot;
        const ui::Rect r{x + static_cast<float>(slot) * (cell_w + gap), row_y, cell_w, row_h};
        draw_dlc_tile(ctx, list, type, game, *dlc[static_cast<std::size_t>(index)], r, row_focused && index == selected);
    }
}

int grid_row_count(Context &ctx, int row, const Game *game)
{
    if (game == nullptr)
        return 0;
    if (row == 0)
        return 1; // just the info card - the summary card has no button, same as the mockup
    if (row == 1)
        return media_count(*game);
    return static_cast<int>(dlc_releases(ctx.store.state(), *game).size());
}

namespace
{
// Starts/stops ctx.trailer to match the viewer's current item: a trailer for
// a video tile, nothing (closed) for a screenshot - same rule as Géode's own
// popup (discover_looks.cpp).
void sync_media_viewer_trailer(Context &ctx, const Game &game, int index)
{
    if (ctx.trailer == nullptr)
        return;
    const auto [kind, is_video] = media_tile_kind(game, index);
    (void)kind;
    if (!is_video)
    {
        if (ctx.trailer->state() != Trailer::State::idle)
            ctx.trailer->close();
        return;
    }
    const Release *media = media_release(game);
    if (media == nullptr)
        return;
    const int shots = std::clamp(media->screenshots, 0, api::kMaxMedia);
    const std::size_t vi = static_cast<std::size_t>(index - shots);
    if (vi >= media->video_ids.size())
        return;
    const std::string &id = media->video_ids[vi];
    const std::string stream = vi < media->video_streams.size() ? media->video_streams[vi] : std::string();
    if (ctx.trailer->id() != id)
        ctx.trailer->open(id, stream);
}
} // namespace

void open_media_viewer(Context &ctx, MediaViewer &viewer, const Game &game, int index, Feedback &feedback)
{
    const int count = media_count(game);
    if (count <= 0)
    {
        refuse(feedback, {});
        return;
    }
    viewer.open = true;
    viewer.full = false;
    viewer.index = std::clamp(index, 0, count - 1);
    viewer.fade.target = 1.0f;
    sync_media_viewer_trailer(ctx, game, viewer.index);
    feedback.play(hui::audio::Cue::modal_open);
}

void update_media_viewer(Context &ctx, MediaViewer &viewer, const Game &game, const InputFrame &input, Feedback &feedback)
{
    const int count = media_count(game);
    if (input.is_pressed(Action::back))
    {
        if (viewer.full)
            viewer.full = false;
        else
        {
            viewer.open = false;
            viewer.fade.target = 0.0f;
            if (ctx.trailer != nullptr)
                ctx.trailer->close();
        }
        feedback.play(hui::audio::Cue::modal_close);
    }
    else if (input.is_pressed(Action::north))
    {
        viewer.full = !viewer.full;
        feedback.play(hui::audio::Cue::select);
    }
    else if (input.nav == Direction::left || input.nav == Direction::right)
    {
        const int to = viewer.index + (input.nav == Direction::right ? 1 : -1);
        if (to >= 0 && to < count)
        {
            viewer.index = to;
            sync_media_viewer_trailer(ctx, game, viewer.index);
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.is_pressed(Action::confirm) && media_tile_kind(game, viewer.index).second &&
             ctx.trailer != nullptr && ctx.trailer->state() == Trailer::State::playing)
        ctx.trailer->toggle_pause();
}

void tick_media_viewer(Context &ctx, MediaViewer &viewer, float dt)
{
    viewer.fade.update(dt);
    if (viewer.open && ctx.trailer != nullptr)
        ctx.trailer->update();
}

void draw_media_viewer(Context &ctx, hui::gfx::DrawList &list, const ui::Type &type, const Game &game,
                       const MediaViewer &viewer)
{
    const float fade = viewer.fade.value;
    const int count = media_count(game);
    if (fade < 0.01f || count <= 0)
        return;
    const int at = std::clamp(viewer.index, 0, count - 1);
    const auto [kind, is_video] = media_tile_kind(game, at);
    list.push_opacity(fade);
    list.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, ui::Color::rgb(0x000000, viewer.full ? 1.0f : 0.9f));
    const ui::Rect box = viewer.full ? ui::Rect{0.0f, 0.0f, 1920.0f, 1080.0f} : ui::Rect{160.0f, 110.0f, 1600.0f, 760.0f};
    const Artwork *art = ctx.art.get(game.id, kind);
    ui::Rect pic = box;
    const bool playing = is_video && ctx.trailer != nullptr && ctx.trailer->texture() != 0 && ctx.trailer->width() > 0;
    if (playing)
    {
        const float scale = std::min(box.w / static_cast<float>(ctx.trailer->width()), box.h / static_cast<float>(ctx.trailer->height()));
        pic.w = static_cast<float>(ctx.trailer->width()) * scale;
        pic.h = static_cast<float>(ctx.trailer->height()) * scale;
        pic.x = box.x + (box.w - pic.w) * 0.5f;
        pic.y = box.y + (box.h - pic.h) * 0.5f;
        ui::image_cover(list, ctx.trailer->texture(), ctx.trailer->width(), ctx.trailer->height(), pic, ui::Color::rgb(0xffffff), 0.0f);
    }
    else if (art != nullptr && art->width > 0 && art->height > 0)
    {
        const float scale = std::min(box.w / static_cast<float>(art->width), box.h / static_cast<float>(art->height));
        pic.w = static_cast<float>(art->width) * scale;
        pic.h = static_cast<float>(art->height) * scale;
        pic.x = box.x + (box.w - pic.w) * 0.5f;
        pic.y = box.y + (box.h - pic.h) * 0.5f;
        ui::image_cover(list, art->texture, art->width, art->height, pic, ui::Color::rgb(0xffffff), 0.0f);
    }
    else
        list.rounded_rect(pic, 0.0f, ui::Color::rgb(0xffffff, 0.08f));
    if (is_video && !playing)
    {
        constexpr float kPlay = 64.0f;
        list.circle(pic.cx(), pic.cy(), kPlay, ui::Color::rgb(0x000000, 0.55f));
        icons::draw(list, icons::Icon::play, pic.cx(), pic.cy(), kPlay * 0.85f, ui::Color::rgb(0xffffff));
        if (ctx.trailer != nullptr && ctx.trailer->state() != Trailer::State::idle)
        {
            const bool failed = ctx.trailer->state() == Trailer::State::failed;
            const std::string line = failed ? tr("Trailer unavailable") + std::string(" \xC2\xB7 ") + ctx.trailer->error()
                                             : tr("Loading the trailer") + std::string("\xE2\x80\xA6 ") + ctx.trailer->stage();
            list.rounded_rect({pic.x, pic.y + pic.h - 64.0f, pic.w, 64.0f}, 0.0f, ui::Color::rgb(0x000000, 0.6f));
            ui::text_fit(list, type.regular, line, pic.x + 24.0f, pic.y + pic.h - 22.0f, 24.0f, pic.w - 48.0f,
                        ui::Color::rgb(0xffffff));
        }
    }
    else if (is_video && ctx.trailer != nullptr && ctx.trailer->paused())
    {
        list.circle(pic.cx(), pic.cy(), 64.0f, ui::Color::rgb(0x000000, 0.55f));
        icons::draw(list, icons::Icon::pause, pic.cx(), pic.cy(), 54.0f, ui::Color::rgb(0xffffff));
    }
    if (!viewer.full)
    {
        const float ty = box.y + box.h + 48.0f;
        const std::string name = is_video ? tr("Video {n}", {{"n", std::to_string(at + 1)}})
                                           : tr("Screenshot {n}", {{"n", std::to_string(at + 1)}});
        ui::text_fit(list, type.semibold, name, box.x, ty, 32.0f, box.w - 220.0f, ui::Color::rgb(0xffffff));
        ui::text(list, type.regular, std::to_string(at + 1) + "/" + std::to_string(count), box.x + box.w, ty - 4.0f,
                 22.0f, ui::Color::rgb(0xffffff, 0.7f), ui::Align::right);
    }
    list.pop_opacity();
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
