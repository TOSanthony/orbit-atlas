// ps5-homebrew-ui - Procedural full-screen backdrops and post overlays.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gfx/backdrop.hpp"

#include "gfx/gl_program.hpp"

namespace hui::gfx
{

namespace
{

// One triangle that covers the whole target; no vertex buffer is needed.
constexpr const char *kVertex = R"(
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr const char *kFragment = R"(
layout(location = 0) uniform vec2 u_resolution;
layout(location = 1) uniform float u_time;
layout(location = 2) uniform int u_mode;
layout(location = 3) uniform vec4 u_colors[4];
layout(location = 7) uniform vec4 u_params;
layout(location = 8) uniform float u_opacity;
out vec4 frag_color;

float hash(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x),
               mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

float fbm(vec2 p)
{
    float value = 0.0;
    float amplitude = 0.5;
    for (int i = 0; i < 4; ++i)
    {
        value += amplitude * noise(p);
        p = p * 2.03 + 17.1;
        amplitude *= 0.5;
    }
    return value;
}

// Five octaves with a rotation between them, so the ray shafts of mode 11 don't
// show the square tiling a plain fbm() would give at the large scales they need.
float fbm5(vec2 p)
{
    float value = 0.0;
    float amplitude = 0.5;
    mat2 rot = mat2(0.80, 0.60, -0.60, 0.80);
    for (int i = 0; i < 5; ++i)
    {
        value += amplitude * noise(p);
        p = rot * p * 2.02 + vec2(1.7, 9.2);
        amplitude *= 0.5;
    }
    return value;
}

float star_layer(vec2 p, float scale, float seed)
{
    vec2 g = p * scale;
    vec2 id = floor(g);
    vec2 f = fract(g) - 0.5;
    float h = hash(id + seed);
    vec2 o = (vec2(hash(id + seed + 3.1), hash(id + seed + 7.7)) - 0.5) * 0.7;
    float twinkle = 0.6 + 0.4 * sin(u_time * (1.0 + 3.0 * h) + h * 40.0);
    float size = 0.03 + 0.05 * fract(h * 17.0);
    return step(0.86, h) * smoothstep(size, 0.0, length(f - o)) * twinkle;
}

void main()
{
    // uv: 0..1 with the origin at the top-left, like the virtual canvas.
    vec2 uv = vec2(gl_FragCoord.x / u_resolution.x, 1.0 - gl_FragCoord.y / u_resolution.y);
    float aspect = u_resolution.x / u_resolution.y;
    vec2 centred = (uv - 0.5) * vec2(aspect, 1.0);
    vec3 c0 = u_colors[0].rgb;
    vec3 c1 = u_colors[1].rgb;
    vec3 c2 = u_colors[2].rgb;
    vec3 c3 = u_colors[3].rgb;
    vec3 col = vec3(0.0);
    float alpha = 1.0;

    if (u_mode == 1) // gradient
    {
        col = mix(c0, c1, smoothstep(0.0, 1.0, uv.y));
        vec2 d = (uv - u_params.xy) * vec2(aspect, 1.0);
        col += c2 * u_params.z * exp(-dot(d, d) * 3.0);
    }
    else if (u_mode == 2) // aurora
    {
        vec2 p = uv * vec2(aspect, 1.0);
        float t = u_time * 0.05;
        vec2 q = p * 1.4 + vec2(fbm(p * 1.2 + t), fbm(p * 1.2 - t + 7.3));
        float a = fbm(q + vec2(t * 0.7, -t * 0.4));
        float b = fbm(q * 1.7 - vec2(t * 0.3, t * 0.6) + 3.1);
        col = mix(c0, c1, smoothstep(0.1, 0.9, uv.y));
        col = mix(col, c2, smoothstep(0.42, 0.85, a) * 0.62);
        col = mix(col, c3, smoothstep(0.48, 0.9, b) * 0.45);
        col *= 1.0 - 0.35 * smoothstep(0.45, 1.1, length(centred));
    }
    else if (u_mode == 3) // grid
    {
        float horizon = 0.56;
        if (uv.y < horizon)
        {
            float t = uv.y / horizon;
            col = mix(c0, c1, pow(t, 2.2));
            col += vec3(0.8) * step(0.9975, hash(floor(uv * vec2(640.0, 360.0)))) * (1.0 - t);
            vec2 s = vec2((uv.x - 0.5) * aspect, uv.y - (horizon - 0.13));
            float r = length(s);
            float sun = smoothstep(0.204, 0.2, r);
            float gap = clamp(s.y / 0.2, 0.0, 1.0);
            float cut = step(fract(s.y * 26.0 - u_time * 0.12), gap * 0.62) * step(0.0, s.y);
            vec3 sun_colour = mix(c3, c2, clamp((s.y + 0.2) / 0.4, 0.0, 1.0));
            col = mix(col, sun_colour, sun * (1.0 - cut));
            col += c3 * 0.22 * exp(-r * r * 16.0);
        }
        else
        {
            float d = uv.y - horizon;
            float z = 0.08 / d;
            vec2 q = vec2((uv.x - 0.5) * aspect * z * 6.0, z * 2.2 + u_time * 0.6);
            vec2 f = abs(fract(q - 0.5) - 0.5);
            vec2 aa = fwidth(q) * 1.5;
            vec2 l = 1.0 - smoothstep(vec2(0.018), vec2(0.018) + aa, f);
            float line = max(l.x, l.y) * clamp(d * 7.0, 0.0, 1.0);
            col = mix(c0 * 0.4, c2, line);
            col += c2 * 0.12 * (1.0 - clamp(d * 3.0, 0.0, 1.0));
        }
        col += c2 * 0.45 * exp(-abs(uv.y - horizon) * 46.0);
    }
    else if (u_mode == 4) // stars
    {
        vec2 cam = u_params.xy;
        col = mix(c0, c1, uv.y);
        float n = fbm(centred * 1.6 + cam * 0.15 + vec2(u_time * 0.01, 0.0));
        float n2 = fbm(centred * 2.3 + cam * 0.1 + 5.2);
        col += c2 * smoothstep(0.45, 0.9, n) * 0.35;
        col += c3 * smoothstep(0.5, 0.95, n2) * 0.25;
        col += vec3(0.9) * star_layer(centred + cam * 0.05, 14.0, 1.0);
        col += vec3(0.6) * star_layer(centred + cam * 0.12, 26.0, 9.0);
        col += vec3(0.35) * star_layer(centred + cam * 0.25, 44.0, 23.0);
    }
    else if (u_mode == 5) // waves
    {
        col = mix(c0, c1, uv.y);
        for (int i = 0; i < 5; ++i)
        {
            float fi = float(i);
            float y = 0.42 + fi * 0.1 +
                      0.05 * sin(uv.x * (2.0 + fi * 0.7) + u_time * (0.25 + 0.07 * fi) + fi * 1.7) +
                      0.025 * sin(uv.x * (5.0 + fi) - u_time * 0.2 + fi);
            vec3 ribbon = mix(c2, c3, fi / 4.0);
            col = mix(col, ribbon, smoothstep(y - 0.002, y + 0.002, uv.y) * 0.16);
            col += ribbon * 0.3 * exp(-abs(uv.y - y) * 220.0);
        }
    }
    else if (u_mode == 6) // bokeh
    {
        col = mix(c0, c1, uv.y);
        vec2 p = vec2(uv.x * aspect, uv.y);
        for (int i = 0; i < 16; ++i)
        {
            float fi = float(i);
            float h1 = hash(vec2(fi, 1.3));
            float h2 = hash(vec2(fi, 7.9));
            float h3 = hash(vec2(fi, 13.1));
            vec2 c = vec2(h1 * aspect + 0.05 * sin(u_time * 0.2 + fi),
                          fract(h2 - u_time * (0.01 + 0.02 * h3)) * 1.3 - 0.15);
            float r = 0.05 + 0.13 * h3;
            col += mix(c2, c3, h1) * smoothstep(r, r * 0.75, length(p - c)) * (0.05 + 0.07 * h2);
        }
    }
    else if (u_mode == 7) // phosphor
    {
        col = c0 + c1 * exp(-dot(centred, centred) * 1.6);
        col += c1 * 0.03 * hash(floor(uv * vec2(480.0, 270.0)) + floor(u_time * 24.0));
    }
    else if (u_mode == 8) // paper
    {
        col = mix(c0, c1, uv.y);
        vec2 d = (uv - vec2(0.15, 0.0)) * vec2(aspect, 1.0);
        col += c2 * 0.5 * exp(-dot(d, d) * 1.2);
        col += (hash(floor(uv * vec2(1920.0, 1080.0))) - 0.5) * 0.03;
    }
    else if (u_mode == 9) // dots
    {
        col = mix(c0, c1, uv.y);
        vec2 p = vec2(uv.x * aspect, uv.y) * 36.0;
        vec2 f = fract(p) - 0.5;
        vec2 id = floor(p);
        float pulse = 0.5 + 0.5 * sin(length(id - vec2(18.0 * aspect, 18.0)) * 0.5 - u_time * 1.2);
        float r = 0.06 + 0.08 * pulse;
        float fade = 1.0 - smoothstep(0.2, 0.9, length(centred));
        col += c2 * smoothstep(r, r - 0.04, length(f)) * (0.1 + 0.25 * pulse) *
               (0.35 + 0.65 * fade);
    }
    else if (u_mode == 10) // vista
    {
        col = mix(c0, c1, smoothstep(0.0, 0.75, uv.y));
        vec2 s = vec2((uv.x - 0.72) * aspect, uv.y - 0.3);
        col += vec3(1.0, 0.9, 0.7) * 0.55 * exp(-dot(s, s) * 26.0);
        col = mix(col, vec3(1.0, 0.96, 0.84), smoothstep(0.062, 0.058, length(s)));
        for (int i = 0; i < 4; ++i)
        {
            float fi = float(i);
            float depth = fi / 3.0;
            float x = uv.x * (1.2 + fi * 0.6) + u_time * u_params.x * (0.02 + 0.05 * fi * fi) +
                      fi * 13.7;
            float h = 0.5 + 0.11 * fi + (fbm(vec2(x * 1.6, fi * 3.1)) - 0.5) * (0.28 - 0.03 * fi);
            vec3 ridge = mix(mix(c2, c3, depth), c1, (1.0 - depth) * 0.55);
            col = mix(col, ridge, smoothstep(h - 0.002, h + 0.002, uv.y));
        }
    }
    else if (u_mode == 11) // rays: a volumetric beam from the top-left, plus drifting bokeh
    {
        // The beam math below is written the way the reference shades it: y growing
        // upward from the bottom. This canvas measures uv.y downward from the top, so
        // that half works in a flipped copy; the bokeh ribbon further down already
        // matches this canvas's own convention and needs no flip.
        float ry = 1.0 - uv.y;
        vec2 rp = vec2(uv.x * aspect, ry);

        // The reference mixes bottom -> top along its own (bottom-up) uv.y; ry is
        // that same bottom-up coordinate here, so the gradient direction matches
        // exactly (this line previously used uv.y directly, which is flipped).
        col = mix(c1, c0, smoothstep(0.0, 1.0, ry));

        vec2 floor_centre = vec2(0.28 * aspect, 0.04);
        vec2 floor_diff = (rp - floor_centre) * vec2(0.68, 2.35);
        col += c2 * exp(-dot(floor_diff, floor_diff) * 3.8) * 0.42;

        vec2 origin = vec2(0.06 * aspect, 1.65);
        vec2 dir = rp - origin;
        float dist = length(dir);
        vec2 n_dir = dir / max(dist, 0.0001);
        float angle = atan(n_dir.y, n_dir.x);
        float sway = sin(u_time * 0.28) * 0.018;
        float beam_axis = -1.5707963 + 0.24 + sway;
        float a = angle - beam_axis;
        float width = a > 0.0 ? 0.62 : 0.36;
        float fan = exp(-(a * a) / (width * width * 0.58));
        float a_scaled = a * (1.0 / (1.0 + dist * 0.35));
        float noise_base = fbm5(vec2(a_scaled * 11.5 + sin(u_time * 0.07) * 0.04, dist * 0.35 - u_time * 0.03));
        float noise_fine = fbm5(vec2(a_scaled * 24.0 - cos(u_time * 0.05) * 0.03, dist * 0.65 - u_time * 0.02));
        float shafts = smoothstep(0.28, 0.85, mix(noise_base, noise_fine, 0.42));
        float breath_a = 0.86 + 0.14 * sin(u_time * 0.37);
        float breath_b = 0.84 + 0.16 * sin(u_time * 0.29 + 1.2);
        float breath_c = 0.88 + 0.12 * cos(u_time * 0.33 + 2.5);
        float s1 = a - (-0.18 + sin(u_time * 0.11) * 0.008);
        float s2 = a - (0.02 - cos(u_time * 0.09) * 0.010);
        float s3 = a - (0.24 + sin(u_time * 0.12) * 0.012);
        float s4 = a - (0.46 - sin(u_time * 0.08) * 0.010);
        float blades = exp(-(s1 * s1) / 0.009) * breath_a * 0.55 + exp(-(s2 * s2) / 0.016) * breath_b * 0.72 +
                       exp(-(s3 * s3) / 0.011) * breath_c * 0.68 + exp(-(s4 * s4) / 0.022) * breath_a * 0.38;
        float mist = fbm5(rp * 1.45 + vec2(u_time * 0.016, -u_time * 0.012));
        float atten_near = exp(-dist * 3.1);
        float atten_mid = exp(-dist * 1.35);
        float atten_far = exp(-dist * 0.62);
        float ray_pattern = fan * (0.38 + shafts * 0.62) * (0.82 + mist * 0.34);
        float god_rays = (ray_pattern * 0.62 + blades * 0.78) * atten_far;
        float source_core = exp(-dot((rp - origin) * vec2(1.05, 1.9), (rp - origin) * vec2(1.05, 1.9)) * 28.0);
        float source_halo = exp(-dot((rp - origin) * vec2(0.85, 1.5), (rp - origin) * vec2(0.85, 1.5)) * 6.5);
        // The reference's own fixed hot-core/taupe constants (not derived from the
        // beam colour, which only stands in for its "champagne" constant).
        vec3 hot_core = vec3(246.0 / 255.0, 224.0 / 255.0, 206.0 / 255.0);
        vec3 taupe = vec3(138.0 / 255.0, 114.0 / 255.0, 108.0 / 255.0);
        vec3 beam_col = mix(taupe, c3, atten_mid);
        vec3 ray_accum = beam_col * god_rays * 0.56 + c3 * source_halo * 0.44 + hot_core * source_core * 0.62 +
                         taupe * fan * atten_near * 0.25;
        col += ray_accum * max(u_params.x, 0.0);
        // The reference's vignette uses its own raw (non aspect-corrected) uv with a
        // fixed 1.15 squeeze, not this shader's shared aspect-scaled "centred".
        col *= mix(0.84, 1.0, smoothstep(1.35, 0.35, length((uv - 0.5) * vec2(1.15, 1.0))));
        col += (hash(gl_FragCoord.xy + fract(u_time) * 100.0) - 0.5) * (1.6 / 255.0);
        col += (hash(gl_FragCoord.xy * 1.13 + vec2(u_time * 13.7, u_time * 7.3)) - 0.5) * 0.011;

        // A ribbon of drifting golden bokeh, bottom-left to mid-right (this part is
        // already top-down, like the reference's own particle layer).
        for (int i = 0; i < 26; ++i)
        {
            float fi = float(i);
            float h1 = hash(vec2(fi, 31.7));
            float h2 = hash(vec2(fi, 54.2));
            float h3 = hash(vec2(fi, 8.9));
            float nx = fract(h1 + u_time * (0.01 + 0.025 * h2));
            float t_curve = clamp((nx + 0.05) / 1.10, 0.0, 1.0);
            float slope_y = 0.88 - t_curve * 0.40;
            float wave_y = sin(nx * 6.2832 - u_time * 0.32) * 0.048 +
                           sin(nx * 11.9 + u_time * 0.2 + h3 * 6.2832) * (0.01 + 0.02 * h3);
            vec2 pp = vec2(nx * aspect, slope_y + wave_y + (h2 - 0.5) * 0.36);
            float edge = smoothstep(0.0, 0.12, nx) * smoothstep(1.0, 0.88, nx);
            float twinkle = 0.65 + 0.35 * sin(u_time * (0.55 + 1.45 * h3) + h3 * 17.0);
            float size = mix(0.006, 0.05, h3 * h3 * h3);
            float d = length(vec2(uv.x * aspect, uv.y) - pp);
            float glow = smoothstep(size * 1.9, size * 0.15, d) * mix(0.5, 0.045, h3) * edge * twinkle;
            col += mix(c2, c3, 0.3 + 0.7 * h1) * glow;
        }
    }
    else if (u_mode == 20) // scanlines (post)
    {
        float line = 0.5 + 0.5 * cos(uv.y * 1080.0 * 3.14159265 / 1.5);
        alpha = u_params.x * line;
        alpha = max(alpha, u_params.y * smoothstep(0.45, 1.05, length(centred)));
    }
    else if (u_mode == 21) // vignette (post)
    {
        col = c0;
        alpha = u_params.x * smoothstep(0.45, 1.1, length(centred));
    }

    // A little noise hides the banding of slow gradients on TVs.
    if (u_mode < 20)
        col += (hash(gl_FragCoord.xy + fract(u_time) * 61.0) - 0.5) / 255.0;
    frag_color = vec4(col, alpha * u_opacity);
}
)";

} // namespace

Backdrop::~Backdrop()
{
    release();
}

void Backdrop::release()
{
    if (vao_ != 0)
        glDeleteVertexArrays(1, &vao_);
    if (program_ != 0)
        glDeleteProgram(program_);
    vao_ = program_ = 0;
}

bool Backdrop::init()
{
    program_ = build_program("backdrop", kVertex, kFragment);
    if (program_ == 0)
        return false;
    glGenVertexArrays(1, &vao_);
    return true;
}

void Backdrop::draw(const BackdropSpec &spec, int width, int height, float opacity)
{
    if (spec.mode == BackdropMode::none || program_ == 0 || opacity <= 0.0f)
        return;
    const bool post = static_cast<int>(spec.mode) >= 20;
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    if (post || opacity < 1.0f)
    {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    else
    {
        glDisable(GL_BLEND);
    }
    glUseProgram(program_);
    glUniform2f(0, static_cast<float>(width), static_cast<float>(height));
    glUniform1f(1, spec.time);
    glUniform1i(2, static_cast<int>(spec.mode));
    float colors[16];
    for (int i = 0; i < 4; ++i)
    {
        colors[i * 4 + 0] = spec.colors[i].r;
        colors[i * 4 + 1] = spec.colors[i].g;
        colors[i * 4 + 2] = spec.colors[i].b;
        colors[i * 4 + 3] = spec.colors[i].a;
    }
    glUniform4fv(3, 4, colors);
    glUniform4f(7, spec.params[0], spec.params[1], spec.params[2], spec.params[3]);
    glUniform1f(8, opacity);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

} // namespace hui::gfx
