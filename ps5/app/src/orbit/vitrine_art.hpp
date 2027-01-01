// Orbit Store TV app - Géode vitrine: the fixed decorative tiles for the Home
// screen's Genres, Collections and Éditeur sections.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Unlike game covers (orbit/art.hpp, fetched by game id over the network),
// these are bundled with the app under assets/vitrine and loaded once at
// startup, the same way a .huifont is (main.cpp's load_font): read the file,
// decode it, create one texture that lives for the app's whole run.

#pragma once

#include "orbit/art.hpp"
#include <cstdint>
#include <string>

namespace orbit
{

struct VitrineImage
{
    std::uint32_t texture = 0;
    int width = 0;
    int height = 0;

    bool valid() const
    {
        return texture != 0 && width > 0 && height > 0;
    }
};

struct VitrineArt
{
    // Genres rail: every tile Géode can show; first_genre() text picks one (discover_looks.cpp).
    VitrineImage action, arcade, driving, fighting, horror, kids, party, platform, rpg, shooter, simulation, sports;
    // Collections rail: the five fixed cards, one per franchise (see kFixedCollections, discover_looks.cpp).
    VitrineImage nfs, lego, call_of_duty, assassins_creed, resident_evil;
    // Clair's own Store > Explorer "Collections" 3-row grid (owner, 2027-01-01):
    // two extra tiles not used anywhere else - Tomb Raider, and a combined
    // "all applications on the server" tile.
    VitrineImage tomb_raider, applications;
    // Éditeur: three publisher banners, then a plain row of six placeholder covers.
    VitrineImage playstation_studios, capcom, ubisoft;
    VitrineImage row[6];
    // Home hero: the L1/R1 shoulder-button marks (image only, no text drawn over them).
    VitrineImage l1, r1;
    // Controller-button glyphs for Clair's bottom-right hint row (owner, 2026-12-30:
    // replaces plain colour dots on the Accueil screen — discover_looks.cpp).
    VitrineImage btn_dpad, btn_l1, btn_r1, btn_triangle, btn_square, btn_cross, btn_circle;
    // Small platform-logo corner badge on New Releases cards (image only).
    VitrineImage platform_ps4, platform_ps5;
    // "Add-on" and "Updates" badges, stacked under the platform badge on a cover that
    // has DLC and/or a waiting update (image only; discover_looks.cpp decides when).
    VitrineImage badge_addon, badge_updates;
    // Jeu (Vitrine) "About" specs column: one icon per row (discover_looks.cpp).
    VitrineImage spec_developer, spec_publisher, spec_genres, spec_release_date, spec_modes, spec_storage, spec_series;
    // Modes row: picked instead of spec_modes when the game's own modes text says which.
    VitrineImage spec_single_player, spec_multiplayer;
    // Applications rail: the 12 fixed app tiles (see kFixedApps, discover_looks.cpp).
    VitrineImage app_apple_tv, app_canal_plus, app_crunchyroll, app_disney_plus, app_hulu, app_netflix,
        app_peacock, app_plex, app_prime_video, app_spotify, app_twitch, app_youtube;
    // Jeu (Vitrine) media carousel: prev/next arrow buttons (discover_looks.cpp).
    VitrineImage media_arrow_left, media_arrow_right;
    // PEGI age-rating badges, one per rating value (discover_looks.cpp picks the one
    // matching the game's own age_rating, e.g. "PEGI 16" -> pegi_16).
    VitrineImage pegi_3, pegi_7, pegi_12, pegi_16, pegi_18;
    // The "Controls" card (Options/Start, cn.cpp's draw_controls_card): a real
    // photo of the pad, replacing the old vector outline when it loads.
    VitrineImage controls_manette;
};

// Reads and decodes every file under "<assets_dir>/vitrine/...". Never fails
// the app: an image that can't be read or decoded is just left invalid()
// (callers fall back to a flat colour), and a line is logged for each.
void load_vitrine_art(TextureSink &sink, const std::string &assets_dir, VitrineArt *out);

} // namespace orbit
