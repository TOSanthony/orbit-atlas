// Orbit Store TV app - Géode vitrine: loading the bundled decorative tiles.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/vitrine_art.hpp"
#include "orbit/image.hpp"
#include "core/save_file.hpp"
#include "platform/ps5/system.hpp"

namespace orbit
{
namespace
{

void load_one(TextureSink &sink, const std::string &path, VitrineImage *out)
{
    std::string data;
    if (!hui::save::read_file(path, &data))
    {
        hui::sys::log("[ORBIT] vitrine art %s: not found", path.c_str());
        return;
    }
    image::Pixels pixels;
    std::string error;
    // These are decorative tiles, never full-screen: 640px is plenty and keeps
    // the textures light.
    if (!image::decode(data, 640, 640, &pixels, &error))
    {
        hui::sys::log("[ORBIT] vitrine art %s: %s", path.c_str(), error.c_str());
        return;
    }
    out->texture = sink.create(pixels);
    out->width = pixels.width;
    out->height = pixels.height;
}

} // namespace

void load_vitrine_art(TextureSink &sink, const std::string &assets_dir, VitrineArt *out)
{
    const std::string base = assets_dir + "/vitrine/";
    load_one(sink, base + "genres/action.png", &out->action);
    load_one(sink, base + "genres/arcade.png", &out->arcade);
    load_one(sink, base + "genres/driving.png", &out->driving);
    load_one(sink, base + "genres/fighting.png", &out->fighting);
    load_one(sink, base + "genres/horror.png", &out->horror);
    load_one(sink, base + "genres/kids.png", &out->kids);
    load_one(sink, base + "genres/party.png", &out->party);
    load_one(sink, base + "genres/platform.png", &out->platform);
    load_one(sink, base + "genres/rpg.png", &out->rpg);
    load_one(sink, base + "genres/shooter.png", &out->shooter);
    load_one(sink, base + "genres/simulation.png", &out->simulation);
    load_one(sink, base + "genres/sports.png", &out->sports);

    load_one(sink, base + "collections/nfs.jpg", &out->nfs);
    load_one(sink, base + "collections/lego.jpg", &out->lego);
    load_one(sink, base + "collections/call_of_duty.jpg", &out->call_of_duty);
    load_one(sink, base + "collections/assassins_creed.jpg", &out->assassins_creed);
    load_one(sink, base + "collections/resident_evil.png", &out->resident_evil);
    load_one(sink, base + "collections/tomb_raider.jpg", &out->tomb_raider);
    load_one(sink, base + "collections/applications.jpg", &out->applications);

    load_one(sink, base + "editeur/playstation_studios.png", &out->playstation_studios);
    load_one(sink, base + "editeur/capcom.png", &out->capcom);
    load_one(sink, base + "editeur/ubisoft.png", &out->ubisoft);
    load_one(sink, base + "editeur/row_01_rockstar.jpg", &out->row[0]);
    load_one(sink, base + "editeur/row_02_ea.png", &out->row[1]);
    load_one(sink, base + "editeur/row_03_xbox.png", &out->row[2]);
    load_one(sink, base + "editeur/row_04_squareenix.png", &out->row[3]);
    load_one(sink, base + "editeur/row_05_2k.png", &out->row[4]);
    load_one(sink, base + "editeur/row_06_bandainamco.jpg", &out->row[5]);

    load_one(sink, base + "hero/l1.png", &out->l1);
    load_one(sink, base + "hero/r1.png", &out->r1);
    load_one(sink, base + "hero/ps4.png", &out->platform_ps4);
    load_one(sink, base + "hero/ps5.png", &out->platform_ps5);

    load_one(sink, base + "hero/buttons/dpad.png", &out->btn_dpad);
    load_one(sink, base + "hero/buttons/l1.png", &out->btn_l1);
    load_one(sink, base + "hero/buttons/r1.png", &out->btn_r1);
    load_one(sink, base + "hero/buttons/triangle.png", &out->btn_triangle);
    load_one(sink, base + "hero/buttons/square.png", &out->btn_square);
    load_one(sink, base + "hero/buttons/cross.png", &out->btn_cross);
    load_one(sink, base + "hero/buttons/circle.png", &out->btn_circle);

    load_one(sink, base + "badges/addon.png", &out->badge_addon);
    load_one(sink, base + "badges/updates.png", &out->badge_updates);

    load_one(sink, base + "specs/developer.png", &out->spec_developer);
    load_one(sink, base + "specs/publisher.png", &out->spec_publisher);
    load_one(sink, base + "specs/genres.png", &out->spec_genres);
    load_one(sink, base + "specs/release_date.png", &out->spec_release_date);
    load_one(sink, base + "specs/modes.png", &out->spec_modes);
    load_one(sink, base + "specs/storage.png", &out->spec_storage);
    load_one(sink, base + "specs/series.png", &out->spec_series);
    load_one(sink, base + "specs/single_player.png", &out->spec_single_player);
    load_one(sink, base + "specs/multiplayer.png", &out->spec_multiplayer);

    load_one(sink, base + "apps/apple_tv.png", &out->app_apple_tv);
    load_one(sink, base + "apps/canal_plus.png", &out->app_canal_plus);
    load_one(sink, base + "apps/crunchyroll.png", &out->app_crunchyroll);
    load_one(sink, base + "apps/disney_plus.png", &out->app_disney_plus);
    load_one(sink, base + "apps/hulu.png", &out->app_hulu);
    load_one(sink, base + "apps/netflix.png", &out->app_netflix);
    load_one(sink, base + "apps/peacock.png", &out->app_peacock);
    load_one(sink, base + "apps/plex.png", &out->app_plex);
    load_one(sink, base + "apps/prime_video.png", &out->app_prime_video);
    load_one(sink, base + "apps/spotify.jpg", &out->app_spotify);
    load_one(sink, base + "apps/twitch.png", &out->app_twitch);
    load_one(sink, base + "apps/youtube.jpg", &out->app_youtube);

    load_one(sink, base + "media/arrow_left.png", &out->media_arrow_left);
    load_one(sink, base + "media/arrow_right.png", &out->media_arrow_right);

    load_one(sink, base + "pegi/pegi_3.png", &out->pegi_3);
    load_one(sink, base + "pegi/pegi_7.png", &out->pegi_7);
    load_one(sink, base + "pegi/pegi_12.png", &out->pegi_12);
    load_one(sink, base + "pegi/pegi_16.png", &out->pegi_16);
    load_one(sink, base + "pegi/pegi_18.png", &out->pegi_18);

    load_one(sink, base + "controls/manette.png", &out->controls_manette);
}

} // namespace orbit
