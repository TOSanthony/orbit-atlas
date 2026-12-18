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

    load_one(sink, base + "collections/ps_indies.png", &out->ps_indies);
    load_one(sink, base + "collections/editors_choice.png", &out->editors_choice);
    load_one(sink, base + "collections/superheroes.png", &out->superheroes);
    load_one(sink, base + "collections/ps_vr_essentials.png", &out->ps_vr_essentials);
    load_one(sink, base + "collections/ps4_essentials.png", &out->ps4_essentials);

    load_one(sink, base + "editeur/playstation_studios.png", &out->playstation_studios);
    load_one(sink, base + "editeur/capcom.png", &out->capcom);
    load_one(sink, base + "editeur/ea_play.png", &out->ea_play);
    load_one(sink, base + "editeur/row_01_devilmaycry5.png", &out->row[0]);
    load_one(sink, base + "editeur/row_02_nba2k21.png", &out->row[1]);
    load_one(sink, base + "editeur/row_03_zodiac.png", &out->row[2]);
    load_one(sink, base + "editeur/row_04_farcry6.png", &out->row[3]);
    load_one(sink, base + "editeur/row_05_crysisremastered.png", &out->row[4]);
    load_one(sink, base + "editeur/row_06_cloudpunk.png", &out->row[5]);

    load_one(sink, base + "hero/l1.png", &out->l1);
    load_one(sink, base + "hero/r1.png", &out->r1);
}

} // namespace orbit
