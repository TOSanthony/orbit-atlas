// ps5-homebrew-ui - Procedural full-screen backdrops and post overlays.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "gfx/backdrop_spec.hpp"

#include <GL/glcorearb.h>

#include <vector>

namespace hui::gfx
{

// One program draws every mode over a full-screen triangle.
class Backdrop
{
  public:
    Backdrop() = default;
    Backdrop(const Backdrop &) = delete;
    Backdrop &operator=(const Backdrop &) = delete;
    ~Backdrop();

    bool init();
    void release();
    // Draws into the bound framebuffer. opacity < 1 blends over what is there
    // (used to cross-fade two backdrops); post overlays always blend.
    void draw(const BackdropSpec &spec, int width, int height, float opacity = 1.0f);

  private:
    struct BokehParticle
    {
        float tier;
        float start_nx;
        float offset_y;
        float radius;
        float base_alpha;
        float speed;
        float r, g, b;
        float blur_factor;
        float twinkle_phase;
        float twinkle_speed;
        float drift_phase;
        float drift_amp;
    };

    struct BokehInstance
    {
        float px, py, outer_r, tier;
        float r, g, b, alpha;
    };

    void init_bokeh();
    void draw_bokeh(float time, int width, int height, float opacity);

    GLuint program_ = 0;
    GLuint vao_ = 0;

    // Instanced golden bokeh ribbon for BackdropMode::rays (420 particles).
    GLuint bokeh_program_ = 0;
    GLuint bokeh_vao_ = 0;
    GLuint bokeh_quad_vbo_ = 0;
    GLuint bokeh_inst_vbo_ = 0;
    std::vector<BokehParticle> bokeh_particles_;
    std::vector<BokehInstance> bokeh_instances_;
};

} // namespace hui::gfx