// ps5-homebrew-ui - What a backdrop or post overlay should paint (no GL here).
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "gfx/draw_list.hpp"

namespace hui::gfx
{

// What the fragment shader paints behind (or over) the draw list. Each mode
// reads the four colours and the four parameters in its own way; see
// docs/BACKDROPS.md for the table.
enum class BackdropMode : int
{
    none = 0,     // nothing is drawn
    gradient = 1, // c0 top, c1 bottom, c2 highlight at (p0, p1) of strength p2
    aurora = 2,   // slow domain-warped colour clouds: c0/c1 base, c2/c3 clouds
    grid = 3,     // synthwave floor and sun: c0 sky top, c1 horizon, c2 lines, c3 sun
    stars = 4,    // star field with a nebula: c0/c1 space, c2/c3 nebula; p0,p1 camera
    waves = 5,    // layered sine ribbons: c0/c1 base, c2/c3 ribbons
    bokeh = 6,    // drifting soft discs: c0/c1 base, c2/c3 discs
    phosphor = 7, // CRT glass: c0 dark, c1 centre glow
    paper = 8,    // warm paper with grain: c0/c1 paper, c2 light from the top-left
    dots = 9,     // dot matrix with a travelling pulse: c0/c1 base, c2 dots
    vista = 10,   // parallax ridges under a sky, a stand-in game world: c0 sky,
                  // c1 horizon haze, c2 far ridge, c3 near ridge; p0 scroll speed
    rays = 11,    // slate backdrop with a volumetric light beam and drifting golden
                  // bokeh, top-left source: c0/c1 slate base, c2 cold floor glow,
                  // c3 warm beam/particle colour; p0 ray intensity (1.6 = 160%),
                  // p1 floor glow strength (0 = default 0.42), p2 dark-theme white ray (0..1)
    // Post overlays, blended over the finished frame:
    scanlines = 20, // CRT lines and vignette: p0 line strength, p1 vignette
    vignette = 21,  // darkened corners: c0 tint, p0 strength
};

// The 6 reference colour themes for BackdropMode::rays ("Lueur ambiante" in
// Settings > Theme), picked from a swatch beside the glow theme choice.
enum class RaysTheme : int
{
    slate = 0,   // Ardoise (par défaut, rayons champagne chauds)
    dark = 1,    // Noir sombre (rayons blancs/argentés)
    blue = 2,    // Bleu nuit
    emerald = 3, // Émeraude
    purple = 4,  // Violet
    crimson = 5, // Bordeaux
};

struct BackdropSpec
{
    BackdropMode mode = BackdropMode::none;
    Color colors[4] = {};
    float params[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float time = 0.0f; // seconds; freeze it to stop the motion
};

// Applies one of the 6 reference colour themes to a BackdropSpec in rays mode.
inline void apply_rays_theme(BackdropSpec &spec, RaysTheme theme, float ray_intensity = 1.6f)
{
    spec.mode = BackdropMode::rays;
    spec.params[0] = ray_intensity;
    spec.params[3] = 0.0f;

    const auto rgb = [](unsigned hex) -> Color {
        return Color{
            static_cast<float>((hex >> 16) & 0xff) / 255.0f,
            static_cast<float>((hex >> 8) & 0xff) / 255.0f,
            static_cast<float>(hex & 0xff) / 255.0f,
            1.0f,
        };
    };

    switch (theme)
    {
    case RaysTheme::dark:
        spec.colors[0] = rgb(0x020204);
        spec.colors[1] = rgb(0x06070a);
        spec.colors[2] = rgb(0x161c24);
        spec.colors[3] = rgb(0xd4dae2);
        spec.params[1] = 0.24f;
        spec.params[2] = 1.0f;
        break;
    case RaysTheme::blue:
        spec.colors[0] = rgb(0x050b16);
        spec.colors[1] = rgb(0x0c182c);
        spec.colors[2] = rgb(0x224470);
        spec.colors[3] = rgb(0xd4dae2);
        spec.params[1] = 0.40f;
        spec.params[2] = 1.0f;
        break;
    case RaysTheme::emerald:
        spec.colors[0] = rgb(0x05110e);
        spec.colors[1] = rgb(0x0a1e1a);
        spec.colors[2] = rgb(0x1c4e44);
        spec.colors[3] = rgb(0xd4dae2);
        spec.params[1] = 0.38f;
        spec.params[2] = 1.0f;
        break;
    case RaysTheme::purple:
        spec.colors[0] = rgb(0x0d0716);
        spec.colors[1] = rgb(0x180e26);
        spec.colors[2] = rgb(0x4a2c66);
        spec.colors[3] = rgb(0xd4dae2);
        spec.params[1] = 0.38f;
        spec.params[2] = 1.0f;
        break;
    case RaysTheme::crimson:
        spec.colors[0] = rgb(0x140608);
        spec.colors[1] = rgb(0x220c10);
        spec.colors[2] = rgb(0x60242c);
        spec.colors[3] = rgb(0xd4dae2);
        spec.params[1] = 0.36f;
        spec.params[2] = 1.0f;
        break;
    case RaysTheme::slate:
    default:
        spec.colors[0] = rgb(0x0a0e13);
        spec.colors[1] = rgb(0x141b22);
        spec.colors[2] = rgb(0x344a54);
        spec.colors[3] = rgb(0xdabcaa);
        spec.params[1] = 0.42f;
        spec.params[2] = 0.0f;
        break;
    }
}

} // namespace hui::gfx
