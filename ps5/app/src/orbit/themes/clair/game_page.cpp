// Orbit Store TV app - Clair's fiche jeu ("la page d'un jeu seul"): the same
// page as Accueil/CategoryScreen (hero fanart, carousel, title beside the
// cover, the 5-cell row below), just with one cover and no top nav. No
// download sheets yet — see screens.hpp's GamePage comment for what's
// intentionally not built yet.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"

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
constexpr std::uint32_t kInk2 = 0x333333;
constexpr std::uint32_t kInk3 = 0x555555;

constexpr float kSelLeft = 4.2f * 19.2f;  // 80.64
constexpr float kSelW = 16.0f * 19.2f;    // 307.2
constexpr float kCarouselGap = 0.9f * 19.2f; // 17.28, reused as the row/column gap throughout

// The locked "5 equal cells" row, same as discover_looks.cpp's own (the
// detail cell, then the 4 real cards) - duplicated here per this codebase's
// per-file convention (not exported from discover_looks.cpp's anonymous
// namespace).
constexpr float kRowLeft = 0.02f * 1920.0f;
constexpr float kRowRight = 0.02f * 1920.0f;
constexpr float kRowBottom = 0.04f * 1080.0f;
constexpr float kRowGap = kCarouselGap;
constexpr int kSlots = 1 + DiscoverScreen::kCardCount;
constexpr float kRowWidth = 1920.0f - kRowLeft - kRowRight;
constexpr float kCellW = (kRowWidth - kRowGap * (kSlots - 1)) / kSlots;

} // namespace

Intent GamePage::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    tick_media_viewer(ctx_, viewer_, dt);
    if (!focused)
        return {};
    Intent intent;
    if (viewer_.open)
    {
        const Game *viewer_game = ctx_.store.state().game(game_id_);
        if (viewer_game != nullptr)
            update_media_viewer(ctx_, viewer_, *viewer_game, input, feedback);
        else
            viewer_.open = false;
        return intent;
    }
    if (input.is_pressed(Action::back))
    {
        feedback.play(hui::audio::Cue::back);
        intent.kind = Intent::Kind::close;
        return intent;
    }
    // Applications (Netflix, ...): Back plus Cross-to-install, same as the
    // old AppPageScreen's own Back-only page (owner, 2026-12-30) - no
    // navigation between apps, permanently in reduced carousel mode (no
    // toggle, no card row).
    if (is_app_)
    {
        if (input.is_pressed(Action::confirm))
        {
            feedback.play(hui::audio::Cue::select);
            // Same placeholder convention as a real game's own Start (below):
            // installing apps isn't wired up yet.
            intent.toast = tr("Installing the app is coming next.");
        }
        return intent;
    }
    // Same carousel/cards zone split as Discover (discover.cpp) and
    // CategoryScreen (category.cpp): Left/Right on the carousel always
    // refuses here, since this page's carousel holds only this one game.
    if (zone_ == Zone::carousel)
    {
        if (input.nav == Direction::left || input.nav == Direction::right)
            refuse(feedback, input);
        else if (input.nav == Direction::down)
        {
            zone_ = Zone::cards;
            card_row_ = 0;
            card_idx_ = std::clamp(card_idx_, -1, DiscoverScreen::kCardCount - 1);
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
    else // Zone::cards
    {
        const Snapshot &zone_state = ctx_.store.state();
        const Game *zone_game = zone_state.game(game_id_);
        // The row's own item count varies by page now (install/info/summary
        // has just the one card; media/DLC have as many as the game has) -
        // owner's 2026-12-31 request, replacing the old fixed kCardCount loop.
        const int row_count = grid_row_count(ctx_, card_row_, zone_game);
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            if (input.nav == Direction::right)
            {
                if (card_idx_ < row_count - 1)
                {
                    ++card_idx_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else // left
            {
                if (card_idx_ > 0)
                {
                    --card_idx_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else if (card_idx_ == 0 && card_row_ == 0)
                {
                    // Enter the install/update/DLC column (owner, 2026-12-31,
                    // same as Discover's own): only page 0 has one.
                    card_idx_ = -1;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input); // already at the row's own left edge
            }
        }
        else if (card_idx_ == -1)
        {
            // The install/update/DLC column: its own buttons (1 or 3,
            // install_button_count - there's only ever that many),
            // independent of the real cards' row-paging.
            const int btn_count = zone_game != nullptr ? install_button_count(ctx_, *zone_game) : 1;
            if (input.nav == Direction::up)
            {
                if (install_btn_ > 0)
                {
                    --install_btn_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                {
                    zone_ = Zone::carousel;
                    feedback.play(hui::audio::Cue::focus);
                }
            }
            else if (input.nav == Direction::down)
            {
                if (install_btn_ < btn_count - 1)
                {
                    ++install_btn_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                {
                    // From the bottom button, Down continues on to the
                    // screenshots row instead of refusing (owner, 2027-01-01:
                    // "pouvoir descendre vers la ligne des captures du jeu
                    // depuis les boutons aussi").
                    card_row_ = 1;
                    card_idx_ = 0;
                    feedback.play(hui::audio::Cue::focus);
                }
            }
            else if (input.is_pressed(Action::confirm))
            {
                const Snapshot &state = ctx_.store.state();
                if (const Game *game = state.game(game_id_))
                    activate_install_button(ctx_, *game, install_btn_, feedback);
                else
                    refuse(feedback, input);
            }
        }
        else if (input.nav == Direction::up)
        {
            if (card_row_ > 0)
            {
                --card_row_;
                card_idx_ = 0; // the previous row may have fewer/more items (owner, 2026-12-31)
                feedback.play(hui::audio::Cue::focus);
            }
            else
            {
                zone_ = Zone::carousel;
                feedback.play(hui::audio::Cue::focus);
            }
        }
        else if (input.nav == Direction::down)
        {
            // No DLC row at all when this game has none to show (owner,
            // 2027-01-01: "ne pas mettre de ligne DLC si le jeu n'en a pas").
            const bool has_dlc = zone_game != nullptr && !dlc_releases(zone_state, *zone_game).empty();
            const int max_row = has_dlc ? DiscoverScreen::kCardRows - 1 : DiscoverScreen::kCardRows - 2;
            if (card_row_ < max_row)
            {
                ++card_row_;
                card_idx_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm))
        {
            // Page 1 (media): opens the screenshot/trailer viewer. Page 2
            // (DLC): Confirm downloads the focused one, same as Discover's
            // own (owner, 2026-12-31). Page 0 stays decorative.
            if (card_row_ == 1)
            {
                if (zone_game != nullptr)
                    open_media_viewer(ctx_, viewer_, *zone_game, card_idx_, feedback);
                else
                    refuse(feedback, input);
            }
            else if (card_row_ == 2)
            {
                if (zone_game != nullptr)
                    activate_dlc_tile(ctx_, *zone_game, card_idx_, feedback);
                else
                    refuse(feedback, input);
            }
            else
                feedback.play(hui::audio::Cue::select);
        }
    }
    return intent;
}

void GamePage::draw(Frame &frame, bool focused) const
{
    const ui::Type &type = ctx_.type;
    hui::gfx::DrawList &list = frame.scene;

    frame.backdrop.mode = BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    if (is_app_)
    {
        // Applications (Netflix, ...): the same page as a real game's own,
        // permanently in reduced carousel mode (the owner's 2026-12-31
        // request: "charger la page d'un jeu solo en mode carrousel réduit"
        // instead of the old, now-retired, AppPageScreen - same look as
        // that page drew, just this class now). The 12 fixed tiles, same
        // order, as browse_looks.cpp's own apps[]/app_names[] (kept in step
        // by hand, like that file's own genre/publisher/collection tables) -
        // this page has nothing of its own to look the art up by except the
        // index browse.cpp passed through the intent.
        const VitrineImage *const images[12] = {
            &ctx_.vitrine.app_apple_tv, &ctx_.vitrine.app_canal_plus, &ctx_.vitrine.app_crunchyroll,
            &ctx_.vitrine.app_disney_plus, &ctx_.vitrine.app_hulu, &ctx_.vitrine.app_netflix,
            &ctx_.vitrine.app_peacock, &ctx_.vitrine.app_plex, &ctx_.vitrine.app_prime_video,
            &ctx_.vitrine.app_spotify, &ctx_.vitrine.app_twitch, &ctx_.vitrine.app_youtube,
        };
        // Full-bleed background, the same single image as the app's own cover
        // (there's no separate fanart asset bundled for these, unlike a real
        // game's networked hero art), covering the whole screen the way a
        // real game's own hero does - in place of that image shown small and
        // letterboxed in the middle (owner, 2026-12-30).
        const VitrineImage &img = *images[std::clamp(app_index_, 0, 11)];
        if (img.valid())
            ui::image_cover(list, img.texture, img.width, img.height, {0.0f, 0.0f, 1920.0f, 1080.0f},
                            Color::rgb(0xffffff));
        else
            list.gradient_rect({0, 0, 1920, 1080}, 0, Color::rgb(kHeroTop), Color::rgb(kHeroBottom));

        // Pinned near the bottom, same spot as a real game's own carousel
        // would sit if this page had a reduced mode to collapse to.
        constexpr float kFullCollapseY = ui::kContentBottom;
        list.gradient_rect({0, 0, 1920, kFullCollapseY}, 0, Color::rgb(kHeroBottom, 0.55f),
                           Color::rgb(kHeroBottom, 0.12f));
        list.rounded_rect({0, kFullCollapseY, 1920, 1080 - kFullCollapseY}, 0, Color::rgb(kBg));

        // Just this one app's own cover, no side thumbnails (the owner's
        // 2026-12-30 request: "si je clique sur Netflix... ne charger
        // que le cover de Netflix" - same single-item carousel a real
        // game's own page has, not the old AppPageScreen's strip of all
        // 12 apps).
        constexpr float kCarTop = 0.374f * 1080.0f;
        constexpr float kCarHeight = 0.176f * 1080.0f;
        constexpr float kHeroHeight = 0.55f * 1080.0f;
        constexpr float kSelH = kSelW * 1.1f;
        const float kCarMidY = kCarTop + kCarHeight * 0.5f + (kFullCollapseY - kHeroHeight);
        // The cover itself is a perfect square (kSelW) now, not the 1:1.1
        // frame kSelH above - but it keeps that frame's own bottom edge, not
        // its centre, so it still sits at the same height as before, and the
        // title/cover_bottom math below is untouched (owner, 2027-01-01).
        const Rect r{kSelLeft, kCarMidY + kSelH * 0.5f - kSelW, kSelW, kSelW};
        list.shadow({r.x, r.y + 12.0f, r.w, r.h}, 4.0f, 30.0f, Color::rgb(0x000000, 0.55f));
        const VitrineImage &tile_img = *images[static_cast<std::size_t>(std::clamp(app_index_, 0, 11))];
        if (tile_img.valid())
            // Edge to edge, no crop (owner, 2026-12-30): same as a real
            // game's own cover now (views.cpp's draw_cover).
            ui::image_stretch(list, tile_img.texture, tile_img.width, tile_img.height, r, Color::rgb(0xffffff), 4.0f);
        else
            list.rounded_rect(r, 4.0f, Color::rgb(0xffffff));

        // ---- app name, next to the cover on the white band (same spot as a
        // real game's own title - discover's/category's own convention
        // reused here), in place of the old plain-white top-left label
        // (owner, 2026-12-30) ----
        {
            const float cover_bottom = kCarMidY + kSelH * 0.5f;
            const float center = (kFullCollapseY + cover_bottom) * 0.5f;
            constexpr float kTitleLeft = kSelLeft + kSelW + kCarouselGap;
            constexpr float kTitleSize = 36.0f;
            ui::text(list, type.semibold, app_title_, kTitleLeft, center + kTitleSize * 0.36f, kTitleSize,
                      Color::rgb(kInk));
        }

        // Circle goes back, Cross installs the app (owner, 2026-12-30: the
        // old Back-only row - Géode's own fallback app page was Circle-only
        // too - now also offers the install action every app tile needs).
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
                {ctx_.vitrine.btn_cross, 0x4893df, tr("Install")},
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
                const float w = ui::text(list, type.medium, action.label, x + kIcon + 8.0f, label_baseline,
                                          kLabelSize, Color::rgb(kInk2));
                x += kIcon + 8.0f + w + 0.022f * 1920.0f;
            }
        }
        return;
    }

    const Snapshot &state = ctx_.store.state();
    const Game *game = state.game(game_id_);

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

    // ---- the single selected cover (no side thumbnails: nothing else to
    // scroll to), same spot and relief as Discover's/CategoryScreen's own ----
    constexpr float kCarTop = 0.374f * 1080.0f;
    constexpr float kCarHeight = 0.176f * 1080.0f;
    constexpr float kCarMidY = kCarTop + kCarHeight * 0.5f;
    constexpr float kSelH = kSelW * 1.1f;
    // The cover itself is a perfect square (kSelW) now, not the 1:1.1 frame
    // kSelH above - but it keeps that frame's own bottom edge, not its
    // centre, so it still sits at the same height as before, and the
    // title/cover_bottom math below (still based on kSelH) is untouched
    // (owner, 2027-01-01).
    const Rect cover_rect{kSelLeft, kCarMidY + kSelH * 0.5f - kSelW, kSelW, kSelW};
    if (game != nullptr)
    {
        list.shadow({cover_rect.x, cover_rect.y + 12.0f, cover_rect.w, cover_rect.h}, 4.0f, 30.0f,
                     Color::rgb(0x000000, 0.55f));
        draw_cover(ctx_, list, *game, cover_rect, 4.0f, 1.0f);
        // Same badge as Parcourir's own grid and the Accueil/Catégorie
        // carousels, at full (selected-cover) size here since this carousel
        // is always just the one cover (owner, 2026-12-30).
        draw_platform_badge(ctx_, list, *game, cover_rect, 1.0f);
        // Same heart as Parcourir's own grid (owner, 2026-12-30): transparent
        // until favourited, then pink.
        draw_favourite_heart(ctx_, list, *game, cover_rect, 1.0f);
    }
    else
    {
        list.shadow(cover_rect, 4.0f, 18.0f, Color::rgb(0x000000, 0.4f));
        list.rounded_rect(cover_rect, 4.0f, Color::rgb(0x333333));
    }
    // Same as Discover/CategoryScreen: the white border only while the
    // carousel itself holds the focus.
    if (zone_ == Zone::carousel)
        list.bordered_rect(cover_rect, 4.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(0xffffff, focused ? 1.0f : 0.65f));

    // ---- game title, next to the cover (same spot as Accueil/CategoryScreen) ----
    const float hero_split = kHeroHeight;
    const float cover_bottom = kCarMidY + kSelH * 0.5f;
    const float center = (hero_split + cover_bottom) * 0.5f;
    if (game != nullptr)
    {
        constexpr float kTitleLeft = kSelLeft + kSelW + kCarouselGap;
        constexpr float kTitleSize = 36.0f;
        ui::text(list, type.semibold, game->title, kTitleLeft, center + kTitleSize * 0.36f, kTitleSize,
                  Color::rgb(kInk));
    }

    // ---- bottom row: the detail cell (slot 0), then the same 4 decorative
    // stat cards as Accueil, 3 pages cycled the same way (card_row_) ----
    // Same centering as Discover's own bottom row (discover_looks.cpp):
    // kRowTop only sizes the row's height - the actual y is centred between
    // the hero/white split and the screen's bottom edge (a bug fixed here
    // per the owner's 2026-12-31 report: this row was sitting too low).
    // Same as Discover: the 4 cards always draw; only the detail cell itself
    // (slot 0) is conditional on there being a game to show.
    constexpr float kRowTop = 0.656f * 1080.0f;
    {
        const float row_h = (1080.0f - kRowBottom) - kRowTop;
        const float row_y = hero_split + ((1080.0f - hero_split) - row_h) * 0.5f;
        // Slot 0, right under the cover, stays empty on every page - same as
        // the mockup's own #statCards (justify-content:flex-end) and its
        // explicit media/dlc-slot-empty spacers (owner's 2026-12-31 report:
        // everything was sitting one cell too far left, buttons overlapping
        // the cover instead of starting past it).
        const float x = kRowLeft + kCellW + kRowGap;
        // Same mockup grid as Discover (owner, 2026-12-31): page 0 is the
        // install buttons (slot 1), info card (slot 2) and wide summary card
        // (slots 3-4); pages 1/2 are the game's own screenshots/videos and
        // DLC, scrolling across the same 4 slots.
        if (game != nullptr)
        {
            const bool cards_focused = focused && zone_ == Zone::cards;
            if (card_row_ == 0)
            {
                const int btn_focus = (focused && zone_ == Zone::cards && card_idx_ == -1) ? install_btn_ : -1;
                draw_install_buttons(ctx_, list, type, *game, x, kCellW, row_y, row_h, btn_focus);
                const float info_x = x + kCellW + kRowGap;
                draw_info_card(ctx_, list, type, *game, {info_x, row_y, kCellW, row_h}, cards_focused && card_idx_ == 0);
                const Rect wide{info_x + kCellW + kRowGap, row_y, 2.0f * kCellW + kRowGap, row_h};
                draw_summary_card(ctx_, list, type, *game, wide, false);
            }
            else if (card_row_ == 1)
                draw_media_row(ctx_, list, type, *game, x, row_y, kCellW, row_h, kRowGap,
                               DiscoverScreen::kCardCount, card_idx_, cards_focused);
            else
                draw_dlc_row(ctx_, list, type, *game, x, row_y, kCellW, row_h, kRowGap,
                            DiscoverScreen::kCardCount, card_idx_, cards_focused);
        }
    }

    // ---- bottom-right hints: the same 4 as Accueil (owner, 2026-12-31: no
    // more visible Favoris/Réglages/Retour row — Square/Triangle are the same
    // decorative placeholders as Accueil's own, Cross starts the game instead
    // of opening another page, since this already is one) ----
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
            {ctx_.vitrine.btn_square, 0xff69f8, tr("Add to favourites")},
            {ctx_.vitrine.btn_triangle, 0x40e2a0, tr("Game settings")},
            {ctx_.vitrine.btn_circle, 0xff6666, tr("Back")},
            {ctx_.vitrine.btn_cross, 0x4893df, tr("Start")},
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
                                      Color::rgb(kInk3));
            x += kIcon + 8.0f + w + 0.022f * 1920.0f;
        }
    }

    if (game != nullptr)
        draw_media_viewer(ctx_, list, type, *game, viewer_);
}

std::vector<hui::ui::Hint> GamePage::hints() const
{
    // This screen draws its own bottom-right hint row above, with the real
    // button-glyph images, same as Discover/CategoryScreen - not this one.
    return {};
}

} // namespace orbit::clair
