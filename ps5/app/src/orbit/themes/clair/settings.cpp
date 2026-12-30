// Orbit Store TV app - Clair's Réglages: 6 categories in a sidebar, each a
// handful of rows in a white content panel, ported from the locked mockup
// (theme_clair_accueil_boutique_v36_4.html). The dark theme's source/NAS
// picker, ntfy notifications, drive selection, separate TV-app/service
// update flow with a restart confirmation, motion/interface-theme options
// and detailed diagnostics aren't carried over — confirmed with the owner
// (2026-12-30) that none of it is used any more.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/clair/look.hpp"

#include <algorithm>
#include <cmath>

namespace orbit::clair
{
namespace
{

using hui::gfx::Align;
using hui::gfx::Color;
using Rect = ui::Rect;

// Same palette as the rest of clair (discover_looks.cpp, game_page.cpp).
constexpr std::uint32_t kBg = 0xeef0f2;
constexpr std::uint32_t kSidebarBg = 0xf5f6f8;
constexpr std::uint32_t kInk = 0x111111;
constexpr std::uint32_t kInk4 = 0x666666;
constexpr std::uint32_t kAccent = 0x4893df;
constexpr std::uint32_t kBorder = 0xeceff2;
constexpr std::uint32_t kSegBg = 0xeef0f3;

// The mockup's 6 glow swatches (Apparence > Glow colour).
constexpr std::uint32_t kGlowSwatches[6] = {0x4893df, 0x8b5cf6, 0x10b981, 0xf59e0b, 0xef4444, 0x334155};
constexpr const char *kBackgrounds[4] = {"Clair", "Sombre", "Dégradé", "Dynamique"};

// "il y a 3 min" / "à l'instant": the mockup shows a last-checked timestamp;
// this engine has no locale-aware date/time formatter, so a short relative
// string is used instead.
std::string relative_time(double checked_at)
{
    if (checked_at <= 0.0)
        return std::string(tr("never checked"));
    const double seconds = std::max(0.0, unix_seconds() - checked_at);
    if (seconds < 60.0)
        return std::string(tr("just now"));
    if (seconds < 3600.0)
        return trn(static_cast<long>(seconds / 60.0), "{count} minute ago", "{count} minutes ago");
    if (seconds < 86400.0)
        return trn(static_cast<long>(seconds / 3600.0), "{count} hour ago", "{count} hours ago");
    return trn(static_cast<long>(seconds / 86400.0), "{count} day ago", "{count} day ago");
}

int clamp_i(int v, int lo, int hi)
{
    return std::max(lo, std::min(hi, v));
}

// Same as Géode's own helper (settings_looks.cpp): seconds left before a
// retry/check cooldown clears, 0 once it has.
int wait_for(double unix_time)
{
    return std::max(0, static_cast<int>(std::ceil(unix_time - unix_seconds())));
}

} // namespace

bool SettingsScreen::update_available() const
{
    const Snapshot &state = ctx_.store.state();
    const std::string running = app_release_version(ctx_.app_version);
    const bool tv = state.have_tv_app && !state.tv_app.latest_version.empty() && !running.empty() &&
                    starter::compare_versions(state.tv_app.latest_version, running) > 0;
    return tv || (state.have_service_update && state.service.update_available);
}

int SettingsScreen::max_row() const
{
    switch (section_)
    {
    case Section::catalogue:
    case Section::appearance:
        return 2;
    default:
        return 1;
    }
}

void SettingsScreen::step(int row, int delta, Intent &intent)
{
    const Snapshot &state = ctx_.store.state();
    look::Prefs prefs = look::prefs();
    switch (section_)
    {
    case Section::appearance:
        if (row == 0)
        {
            background_ = (background_ + delta + 4) % 4;
            intent.toast = tr("Background: {name}", {{"name", std::string(tr(kBackgrounds[background_]))}});
        }
        else if (row == 1)
            glow_ = (glow_ + delta + 6) % 6;
        break;
    case Section::language:
        if (row == 0)
        {
            static const char *const langs[] = {"Français", "English", "Español", "Deutsch"};
            static const char *const codes[] = {"fr", "en", "es", "de"};
            int idx = 0;
            for (int i = 0; i < 4; ++i)
                if (prefs.language == codes[i])
                    idx = i;
            idx = (idx + delta + 4) % 4;
            prefs.language = codes[idx];
            look::set(prefs);
            (void)i18n::choose(prefs.language);
            intent.toast = tr("Language: {name}", {{"name", std::string(tr(langs[idx]))}});
        }
        else if (row == 1)
        {
            const bool to_qwerty = ctx_.keyboard_choice != "qwerty";
            ctx_.keyboard_choice = to_qwerty ? "qwerty" : "azerty";
            ctx_.store.set_keyboard(ctx_.keyboard_choice);
            intent.toast = to_qwerty ? tr("Keyboard: QWERTY") : tr("Keyboard: AZERTY");
        }
        break;
    case Section::sound:
        if (row == 1 && !state.system.sounds_off)
            ctx_.store.set_sound_volume(clamp_i(state.system.sound_volume + delta * 5, 0, 100));
        break;
    default:
        break;
    }
}

void SettingsScreen::activate(int row, Intent &intent, Feedback &feedback)
{
    const Snapshot &state = ctx_.store.state();
    feedback.play(hui::audio::Cue::select);
    switch (section_)
    {
    case Section::catalogue:
        if (row == 1)
        {
            ctx_.store.refresh_catalogue();
            intent.toast = tr("Catalogue refreshed");
        }
        else if (row == 2)
            ctx_.store.set_ps4_hidden(!state.system.ps4_hidden);
        break;
    case Section::appearance:
        if (row == 0 || row == 1)
            step(row, 1, intent);
        else if (row == 2)
        {
            look::Prefs prefs = look::prefs();
            prefs.show_hints = !prefs.show_hints;
            look::set(prefs);
        }
        break;
    case Section::language:
        step(row, 1, intent);
        break;
    case Section::sound:
        if (row == 0)
            ctx_.store.set_sounds_off(!state.system.sounds_off);
        else
            step(row, 1, intent);
        break;
    case Section::updates:
        // Copied from Géode's own "Install the update" / "Check for updates"
        // button, the one the owner confirmed works on real hardware
        // (settings_looks.cpp's 'u' row and its activate() case) — not the
        // separate 'U' "Update the service" row this used to call instead
        // (update_orbit()/Setting::update_all), which was the bug: a ready
        // TV-app install takes priority; otherwise it asks for a fresh check
        // of whichever of the TV app and the service isn't still on cooldown.
        if (row == 1)
        {
            const TvAppStatus &tv = state.tv_app;
            const ServiceUpdate &service = state.service;
            const SettingResult &result = ctx_.store.setting_result();
            const std::string running = app_release_version(ctx_.app_version);
            const bool tv_ready = !tv.latest_version.empty() && !running.empty() &&
                                  check_fresh(tv.checked_at, unix_seconds()) &&
                                  starter::compare_versions(tv.latest_version, running) > 0 &&
                                  tv.installed != "orbit" && tv.phase != "installing";
            if (state.have_tv_app && tv.available && !tv.busy && !result.busy && tv_ready)
            {
                ctx_.store.install_tv_app(tv.latest_version, tv.checksum);
                intent.toast = tr("Installing the update\xE2\x80\xA6");
            }
            else
            {
                bool asked = false;
                if (state.have_tv_app && tv.available && !tv.busy && !result.busy &&
                    std::max(wait_for(tv.retry_at), wait_for(tv.check_after)) == 0)
                {
                    ctx_.store.check_tv_app();
                    asked = true;
                }
                if (state.have_service_update && service.available && !service.busy &&
                    std::max(wait_for(service.retry_at), wait_for(service.check_after)) == 0)
                {
                    ctx_.store.check_service_update();
                    asked = true;
                }
                intent.toast = asked ? tr("Checking for an update\xE2\x80\xA6") : tr("Please wait a moment and try again.");
            }
        }
        break;
    case Section::more:
        if (row == 0)
        {
            vpn_ = !vpn_;
            intent.toast = vpn_ ? tr("VPN enabled") : tr("VPN disabled");
        }
        else
            diag_open_ = true;
        break;
    default:
        break;
    }
}

Intent SettingsScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    (void)dt;
    Intent intent;
    if (!focused)
        return intent;
    if (!diag_open_ && input.is_pressed(Action::page_prev))
    {
        // L1 leaves Réglages for the Boutique tab, wherever the player was
        // before opening Settings (unlike Circle, which goes back there).
        feedback.play(hui::audio::Cue::tab);
        intent.kind = Intent::Kind::show_tab;
        intent.tab = tab::browse;
        return intent;
    }
    if (diag_open_)
    {
        if (input.is_pressed(Action::confirm) || input.is_pressed(Action::back))
        {
            diag_open_ = false;
            feedback.play(hui::audio::Cue::modal_close);
        }
        return intent;
    }
    if (focus_ == Zone::sidebar)
    {
        if (input.nav == Direction::up)
        {
            if (section_ != Section::catalogue)
            {
                section_ = static_cast<Section>(static_cast<int>(section_) - 1);
                row_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
        }
        else if (input.nav == Direction::down)
        {
            if (section_ != Section::more)
            {
                section_ = static_cast<Section>(static_cast<int>(section_) + 1);
                row_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
        }
        else if (input.nav == Direction::right || input.is_pressed(Action::confirm))
        {
            focus_ = Zone::content;
            row_ = 0;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.is_pressed(Action::back))
            intent.kind = Intent::Kind::close;
        return intent;
    }
    // Zone::content
    const bool steppable = (section_ == Section::appearance && row_ <= 1) ||
                            (section_ == Section::language && row_ <= 1) ||
                            (section_ == Section::sound && row_ == 1);
    if (input.nav == Direction::left)
    {
        if (steppable)
            step(row_, -1, intent);
        else
        {
            focus_ = Zone::sidebar;
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.nav == Direction::right && steppable)
        step(row_, 1, intent);
    else if (input.nav == Direction::up)
    {
        if (row_ > 0)
        {
            --row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            focus_ = Zone::sidebar;
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.nav == Direction::down)
    {
        if (row_ < max_row())
        {
            ++row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.is_pressed(Action::confirm))
        activate(row_, intent, feedback);
    else if (input.is_pressed(Action::back))
        focus_ = Zone::sidebar;
    return intent;
}

// ---- drawing ----

namespace
{

// A pill-shaped segmented control (Arrière-plan, Langue, Clavier): returns
// its total width so callers can right-align a row of these.
float draw_segmented(hui::gfx::DrawList &list, const ui::Type &type, float right, float y,
                     const std::vector<std::string> &labels, int active, bool focused)
{
    constexpr float kPadV = 0.22f * 19.2f;
    constexpr float kPadH = 0.38f * 19.2f;
    constexpr float kFont = 0.8f * 19.2f;
    constexpr float kBtnGap = 0.2f * 19.2f;
    constexpr float kH = kFont + 2.0f * (0.38f * 19.2f);
    std::vector<float> widths(labels.size());
    float total = 0.0f;
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        widths[i] = type.semibold.measure(labels[i], kFont) + 2.0f * (0.9f * 19.2f);
        total += widths[i];
        if (i > 0)
            total += kBtnGap;
    }
    total += 2.0f * kPadH;
    const float x0 = right - total;
    const Rect seg{x0, y - kH * 0.5f - kPadV, total, kH + 2.0f * kPadV};
    list.rounded_rect(seg, seg.h * 0.5f, Color::rgb(kSegBg));
    if (focused)
        list.bordered_rect(seg.inset(-2.0f), seg.h * 0.5f + 2.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
    float x = x0 + kPadH;
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const bool on = static_cast<int>(i) == active;
        if (on)
            list.rounded_rect({x, y - kH * 0.5f, widths[i], kH}, kH * 0.5f, Color::rgb(kInk));
        ui::text(list, type.semibold, labels[i], x + widths[i] * 0.5f, y + kFont * 0.35f, kFont,
                  Color::rgb(on ? 0xffffff : 0x444444), Align::center);
        x += widths[i] + kBtnGap;
    }
    return total;
}

void draw_toggle(hui::gfx::DrawList &list, float right, float y, bool on, bool focused)
{
    constexpr float kW = 3.2f * 19.2f;
    constexpr float kH = 1.7f * 19.2f;
    const Rect r{right - kW, y - kH * 0.5f, kW, kH};
    list.rounded_rect(r, kH * 0.5f, Color::rgb(on ? kAccent : 0xcbd5e1));
    if (focused)
        list.bordered_rect(r.inset(-2.0f), kH * 0.5f + 2.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
    const float knob = 1.3f * 19.2f;
    const float pad = 0.2f * 19.2f;
    const float kx = on ? r.x + kW - pad - knob : r.x + pad;
    list.circle(kx + knob * 0.5f, r.cy(), knob * 0.5f, Color::rgb(0xffffff));
}

void draw_swatches(hui::gfx::DrawList &list, float right, float y, int active, bool focused)
{
    constexpr float kD = 1.85f * 19.2f;
    constexpr float kGap = 0.55f * 19.2f;
    const float total = 6.0f * kD + 5.0f * kGap;
    float x = right - total + kD * 0.5f;
    for (int i = 0; i < 6; ++i)
    {
        const bool on = i == active;
        list.circle(x, y, kD * 0.5f, Color::rgb(kGlowSwatches[i]));
        if (on)
        {
            list.ring(x, y, kD * 0.5f - 1.0f, 2.0f, Color::rgb(0xffffff));
            list.ring(x, y, kD * 0.5f + 1.5f, 2.0f, Color::rgb(kAccent));
        }
        if (focused && on)
            list.ring(x, y, kD * 0.5f + 5.0f, 2.0f, Color::rgb(kAccent, 0.5f));
        x += kD + kGap;
    }
}

void draw_pill_button(hui::gfx::DrawList &list, const ui::Type &type, float right, float y, const std::string &label,
                      bool secondary, bool focused)
{
    constexpr float kFont = 0.84f * 19.2f;
    constexpr float kPadV = 0.52f * 19.2f;
    constexpr float kPadH = 1.25f * 19.2f;
    const float w = type.semibold.measure(label, kFont) + 2.0f * kPadH;
    const float h = kFont + 2.0f * kPadV;
    const Rect r{right - w, y - h * 0.5f, w, h};
    list.rounded_rect(r, h * 0.5f, Color::rgb(secondary ? 0xe5e7eb : kInk));
    if (focused)
        list.bordered_rect(r.inset(-2.0f), h * 0.5f + 2.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
    ui::text(list, type.semibold, label, r.cx(), y + kFont * 0.35f, kFont, Color::rgb(secondary ? 0x111111 : 0xffffff),
              Align::center);
}

void draw_badge(hui::gfx::DrawList &list, const ui::Type &type, float right, float y, const std::string &label,
                std::uint32_t bg)
{
    constexpr float kFont = 0.7f * 19.2f;
    constexpr float kPadV = 0.2f * 19.2f;
    constexpr float kPadH = 0.55f * 19.2f;
    const float w = type.semibold.measure(label, kFont) + 2.0f * kPadH;
    const float h = kFont + 2.0f * kPadV;
    const Rect r{right - w, y - h * 0.5f, w, h};
    list.rounded_rect(r, 4.0f, Color::rgb(bg));
    ui::text(list, type.semibold, label, r.cx(), y + kFont * 0.35f, kFont, Color::rgb(0xffffff), Align::center);
}

} // namespace

void SettingsScreen::draw_diag(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.overlay;
    const ui::Type &type = ctx_.type;
    list.rounded_rect({0, 0, 1920, 1080}, 0, Color::rgb(0x000000, 0.55f));
    constexpr float kW = 0.68f * 1920.0f;
    constexpr float kMaxH = 0.74f * 1080.0f;
    const Rect box{(1920.0f - kW) * 0.5f, (1080.0f - kMaxH) * 0.5f, kW, kMaxH};
    list.rounded_rect(box, 10.0f, Color::rgb(0x111827));
    ui::text(list, type.semibold, tr("Diagnostics & app logs"), box.x + 1.6f * 19.2f, box.y + 1.4f * 19.2f + 22.0f,
              22.08f, Color::rgb(0xffffff));
    draw_pill_button(list, type, box.x + box.w - 1.6f * 19.2f, box.y + 1.4f * 19.2f + 22.0f, tr("Close"), true, true);

    const Snapshot &state = ctx_.store.state();
    const Rect logbox{box.x + 1.6f * 19.2f, box.y + 1.4f * 19.2f + 22.0f + 40.0f, kW - 2.0f * 1.6f * 19.2f, 0.0f};
    const int ps5_games = static_cast<int>(std::count_if(state.games.begin(), state.games.end(), [](const Game &g)
                                                           { return g.platform == "ps5" && game_category(g) == Category::game; }));
    const int ps4_games = static_cast<int>(std::count_if(state.games.begin(), state.games.end(), [](const Game &g)
                                                           { return g.platform == "ps4" && game_category(g) == Category::game; }));
    const std::vector<std::string> lines = {
        tr("App started {version}", {{"version", app_release_version(ctx_.app_version)}}),
        tr("Catalogue loaded: {total} games ({ps5} PS5, {ps4} PS4)",
           {{"total", std::to_string(ps5_games + ps4_games)}, {"ps5", std::to_string(ps5_games)},
            {"ps4", std::to_string(ps4_games)}}),
        tr("Virtual keyboard: {layout} \xC2\xB7 Language: {language}",
           {{"layout", ctx_.keyboard_choice == "qwerty" ? "QWERTY" : "AZERTY"},
            {"language", std::string(look::prefs().language.empty() ? "Français" : look::prefs().language)}}),
        tr("Navigation audio: {state}", {{"state", state.system.sounds_off
                                                       ? std::string(tr("off"))
                                                       : std::to_string(state.system.sound_volume) + "%"}}),
        tr("VPN: {state}", {{"state", std::string(vpn_ ? tr("connected") : tr("off"))}}),
    };
    float y = logbox.y + 24.0f;
    for (const std::string &line : lines)
    {
        ui::text(list, type.medium, line, logbox.x, y, 14.98f, Color::rgb(0xcbd5e1));
        y += 24.0f;
    }
}

void SettingsScreen::draw(Frame &frame, bool focused) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    const Snapshot &state = ctx_.store.state();

    frame.backdrop.mode = hui::gfx::BackdropMode::gradient;
    frame.backdrop.colors[0] = frame.backdrop.colors[1] = Color::rgb(kBg);
    frame.backdrop.params[2] = 0.0f;

    // ---- top nav (L1 [Accueil] [Boutique] [Réglages] R1) ----
    draw_clair_top_nav(list, type, 2);

    constexpr float kSide = 4.2f * 19.2f;
    constexpr float kTop = 0.118f * 1080.0f;
    constexpr float kBottom = 0.07f * 1080.0f;
    constexpr float kGap = 1.5f * 19.2f;
    const Rect layout{kSide, kTop, 1920.0f - 2.0f * kSide, 1080.0f - kTop - kBottom};
    const float sidebar_w = layout.w * 0.24f;
    const Rect sidebar{layout.x, layout.y, sidebar_w, layout.h};
    const Rect panel{layout.x + sidebar_w + kGap, layout.y, layout.w - sidebar_w - kGap, layout.h};

    // Same white + border as the content panel (kSidebarBg is kept for the
    // nested stat cards further down, which do need to stand out against a
    // white panel — just not for this outer rect, which should match it).
    list.bordered_rect(sidebar, 8.0f, Color::rgb(0xffffff), 1.0f, Color::rgb(kBorder));
    list.bordered_rect(panel, 8.0f, Color::rgb(0xffffff), 1.0f, Color::rgb(kBorder));

    // ---- sidebar ----
    static const std::pair<Section, const char *> kCats[] = {
        {Section::catalogue, "Catalogue"}, {Section::appearance, "Apparence"}, {Section::language, "Langue"},
        {Section::sound, "Son"},           {Section::updates, "Mise à jour"},  {Section::more, "Plus"},
    };
    constexpr float kPad = 19.2f;
    constexpr float kItemGap = 0.45f * 19.2f;
    constexpr float kItemH = 0.8f * 19.2f * 2.0f + 18.43f;
    float sy = sidebar.y + kPad;
    for (const auto &[sec, label] : kCats)
    {
        const bool active = sec == section_;
        const bool item_focused = focused && focus_ == Zone::sidebar && active;
        const Rect item{sidebar.x + kPad, sy, sidebar.w - 2.0f * kPad, kItemH};
        if (active)
            list.rounded_rect(item, 6.0f, Color::rgb(kInk));
        if (item_focused)
            list.bordered_rect(item.inset(-2.0f), 8.0f, {0, 0, 0, 0}, 2.0f, Color::rgb(kAccent));
        ui::text(list, type.semibold, tr(label), item.x + 1.0f * 19.2f, item.cy() + 6.5f, 18.43f,
                  Color::rgb(active ? 0xffffff : 0x333333));
        sy += kItemH + kItemGap;
    }

    // ---- content ----
    const float px = panel.x + 1.8f * 19.2f;
    const float pw = panel.w - 2.0f * 1.8f * 19.2f;
    const float right = px + pw;
    float y = panel.y + 1.2f * 19.2f + 35.52f;
    ui::text(list, type.semibold, tr(kCats[static_cast<int>(section_)].second), px, y, 35.52f, Color::rgb(kInk));
    y += 1.4f * 19.2f;

    const auto row_rect = [&](float h) {
        const Rect r{px - 0.6f * 19.2f, y, pw + 1.2f * 19.2f, h};
        y += h;
        return r;
    };
    const auto draw_row_text = [&](const Rect &r, const std::string &label, const std::string &sub)
    {
        ui::text(list, type.semibold, label, r.x + 0.6f * 19.2f, r.y + r.h * 0.42f, 18.82f, Color::rgb(kInk));
        if (!sub.empty())
            ui::text(list, type.regular, sub, r.x + 0.6f * 19.2f, r.y + r.h * 0.42f + 20.0f, 14.98f, Color::rgb(kInk4));
    };
    const auto row_focus = [&](const Rect &r, int row)
    {
        if (focused && focus_ == Zone::content && row == row_)
        {
            list.rounded_rect(r, 6.0f, Color::rgb(0xf5f8fc));
            list.rounded_rect({r.x, r.y, 3.0f, r.h}, 0.0f, Color::rgb(kAccent));
        }
    };
    const auto divider = [&](const Rect &r)
    {
        list.rounded_rect({r.x + 0.6f * 19.2f, r.y + r.h - 1.0f, r.w - 1.2f * 19.2f, 1.0f}, 0.0f, Color::rgb(kBorder));
    };

    constexpr float kRowH = 84.0f;

    switch (section_)
    {
    case Section::catalogue:
    {
        const int ps5_games = static_cast<int>(std::count_if(state.games.begin(), state.games.end(), [](const Game &g)
                                                               { return g.platform == "ps5" && game_category(g) == Category::game; }));
        const int ps4_games = static_cast<int>(std::count_if(state.games.begin(), state.games.end(), [](const Game &g)
                                                               { return g.platform == "ps4" && game_category(g) == Category::game; }));
        const int ps5_dlc = static_cast<int>(std::count_if(state.addons.begin(), state.addons.end(), [](const Game &g)
                                                             { return g.platform == "ps5" && game_category(g) == Category::dlc; }));
        const int ps4_dlc = static_cast<int>(std::count_if(state.addons.begin(), state.addons.end(), [](const Game &g)
                                                             { return g.platform == "ps4" && game_category(g) == Category::dlc; }));
        const int ps5_upd = static_cast<int>(std::count_if(state.addons.begin(), state.addons.end(), [](const Game &g)
                                                             { return g.platform == "ps5" && game_category(g) == Category::updates; }));
        const int ps4_upd = static_cast<int>(std::count_if(state.addons.begin(), state.addons.end(), [](const Game &g)
                                                             { return g.platform == "ps4" && game_category(g) == Category::updates; }));
        const float card_gap = 1.1f * 19.2f;
        const float card_w = (pw - card_gap) * 0.5f;
        constexpr float kCardH = 118.0f;
        const auto draw_card = [&](float cx, const char *plat, std::uint32_t badge_bg, int games, int dlc, int upd)
        {
            const Rect card{cx, y, card_w, kCardH};
            list.rounded_rect(card, 8.0f, Color::rgb(kSidebarBg));
            const float pad_v = 1.1f * 19.2f;
            const float pad_h = 1.2f * 19.2f;
            draw_badge(list, type, card.x + pad_h + 34.0f, card.y + pad_v + 10.0f, plat, badge_bg);
            ui::text(list, type.medium, tr("Library"), card.x + card.w - pad_h, card.y + pad_v + 10.0f, 13.82f,
                      Color::rgb(kInk4), Align::right);
            const float col_w = (card.w - 2.0f * pad_h) / 3.0f;
            const int values[3] = {games, dlc, upd};
            static const char *const labels[3] = {"Games", "DLC", "Updates"};
            for (int i = 0; i < 3; ++i)
            {
                const float cxp = card.x + pad_h + col_w * (static_cast<float>(i) + 0.5f);
                ui::text(list, type.semibold, std::to_string(values[i]), cxp, card.y + pad_v + 50.0f, 24.0f,
                          Color::rgb(kInk), Align::center);
                ui::text(list, type.medium, tr(labels[i]), cxp, card.y + pad_v + 50.0f + 20.0f, 13.82f,
                          Color::rgb(kInk4), Align::center);
            }
        };
        draw_card(px, "PS5", 0x111111, ps5_games, ps5_dlc, ps5_upd);
        draw_card(px + card_w + card_gap, "PS4", 0x4b5563, ps4_games, ps4_dlc, ps4_upd);
        y += kCardH + 1.4f * 19.2f;

        const int installed = state.have_library ? static_cast<int>(state.library_games().size()) : -1;
        Rect r = row_rect(kRowH);
        row_focus(r, 0);
        draw_row_text(r, tr("Installed games"), tr("Local storage detected"));
        ui::text(list, type.semibold,
                  installed >= 0 ? trn(installed, "{count} game installed", "{count} games installed")
                                 : std::string(tr("Unknown")),
                  right, r.cy() + 7.0f, 18.24f, Color::rgb(kInk), Align::right);
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 1);
        draw_row_text(r, tr("Refresh the catalogue"),
                       tr("Last checked: {when}", {{"when", relative_time(state.catalogue.checked_at)}}));
        draw_pill_button(list, type, right, r.cy(),
                         tr("Refresh the catalogue ({count})", {{"count", std::to_string(ps5_games + ps4_games)}}),
                         false, focused && focus_ == Zone::content && row_ == 1);
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 2);
        draw_row_text(r, tr("Show PS4 games"), tr("Hide or show the PS4 library"));
        draw_toggle(list, right, r.cy(), !state.system.ps4_hidden, focused && focus_ == Zone::content && row_ == 2);
        divider(r);
        break;
    }
    case Section::appearance:
    {
        Rect r = row_rect(kRowH);
        row_focus(r, 0);
        draw_row_text(r, tr("Background"), tr("The interface's overall style"));
        {
            std::vector<std::string> labels;
            for (const char *b : kBackgrounds)
                labels.emplace_back(tr(b));
            draw_segmented(list, type, right, r.cy(), labels, background_, focused && focus_ == Zone::content && row_ == 0);
        }
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 1);
        draw_row_text(r, tr("Glow colour"), tr("The ambient glow's colour"));
        draw_swatches(list, right, r.cy(), glow_, focused && focus_ == Zone::content && row_ == 1);
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 2);
        draw_row_text(r, tr("On screen controls"), tr("Show the controller button hints on screen"));
        draw_toggle(list, right, r.cy(), look::prefs().show_hints, focused && focus_ == Zone::content && row_ == 2);
        divider(r);
        break;
    }
    case Section::language:
    {
        static const char *const langs[] = {"Français", "English", "Español", "Deutsch"};
        static const char *const codes[] = {"fr", "en", "es", "de"};
        int lang_idx = 0;
        for (int i = 0; i < 4; ++i)
            if (look::prefs().language == codes[i])
                lang_idx = i;
        Rect r = row_rect(kRowH);
        row_focus(r, 0);
        draw_row_text(r, tr("Language"), tr("Choose the interface language"));
        {
            std::vector<std::string> labels;
            for (const char *l : langs)
                labels.emplace_back(tr(l));
            draw_segmented(list, type, right, r.cy(), labels, lang_idx, focused && focus_ == Zone::content && row_ == 0);
        }
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 1);
        draw_row_text(r, tr("Keyboard"), tr("Virtual keyboard layout (Search)"));
        draw_segmented(list, type, right, r.cy(), {std::string(tr("AZERTY")), std::string(tr("QWERTY"))},
                       ctx_.keyboard_choice == "qwerty" ? 1 : 0, focused && focus_ == Zone::content && row_ == 1);
        divider(r);
        break;
    }
    case Section::sound:
    {
        Rect r = row_rect(kRowH);
        row_focus(r, 0);
        draw_row_text(r, tr("Sound"), tr("Turn navigation sounds on or off"));
        draw_toggle(list, right, r.cy(), !state.system.sounds_off, focused && focus_ == Zone::content && row_ == 0);
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 1);
        draw_row_text(r, tr("Volume"), tr("Navigation sound volume"));
        {
            constexpr float kTrackW = 11.0f * 19.2f;
            constexpr float kValW = 2.8f * 19.2f;
            const float track_x = right - kValW - 0.7f * 19.2f - kTrackW;
            const float pct = static_cast<float>(state.system.sound_volume) / 100.0f;
            list.rounded_rect({track_x, r.cy() - 2.0f, kTrackW, 4.0f}, 2.0f, Color::rgb(0x000000, 0.12f));
            list.rounded_rect({track_x, r.cy() - 2.0f, kTrackW * pct, 4.0f}, 2.0f, Color::rgb(kAccent));
            const bool on = focused && focus_ == Zone::content && row_ == 1;
            list.circle(track_x + kTrackW * pct, r.cy(), on ? 9.0f : 7.0f, Color::rgb(kAccent));
            ui::text(list, type.semibold, std::to_string(state.system.sound_volume) + "%", right, r.cy() + 6.0f, 16.51f,
                      Color::rgb(kInk), Align::right);
        }
        divider(r);
        break;
    }
    case Section::updates:
    {
        const bool available = update_available();
        Rect r = row_rect(kRowH);
        row_focus(r, 0);
        draw_row_text(r, tr("App version"),
                       available ? tr("An update is available.") : tr("Your app is up to date."));
        draw_badge(list, type, right, r.cy(), app_release_version(ctx_.app_version) + (available ? tr(" \xE2\x80\xA2 New") : tr(" \xE2\x80\xA2 Up to date")),
                  available ? 0xb45309 : 0x15803d);
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 1);
        draw_row_text(r, tr("Update"), tr("Check for and install the latest version"));
        draw_pill_button(list, type, right, r.cy(), available ? tr("Install the update") : tr("Check for an update"),
                         false, focused && focus_ == Zone::content && row_ == 1);
        divider(r);
        break;
    }
    case Section::more:
    {
        Rect r = row_rect(kRowH);
        row_focus(r, 0);
        draw_row_text(r, tr("VPN"), tr("Turn the app's VPN on or off"));
        {
            constexpr float kDot = 0.65f * 19.2f;
            const float dot_x = right - (3.2f * 19.2f) - 0.6f * 19.2f - 40.0f;
            list.circle(dot_x, r.cy(), kDot * 0.5f, Color::rgb(vpn_ ? 0x16a34a : 0x94a3b8));
            ui::text(list, type.semibold, vpn_ ? tr("On") : tr("Off"), dot_x + kDot, r.cy() + 5.0f, 15.36f,
                      Color::rgb(vpn_ ? 0x15803d : 0x64748b));
        }
        draw_toggle(list, right, r.cy(), vpn_, focused && focus_ == Zone::content && row_ == 0);
        divider(r);

        r = row_rect(kRowH);
        row_focus(r, 1);
        draw_row_text(r, tr("Diagnostics"), tr("Show the app's logs"));
        draw_pill_button(list, type, right, r.cy(), tr("View diagnostics"), true,
                         focused && focus_ == Zone::content && row_ == 1);
        divider(r);
        break;
    }
    default:
        break;
    }

    if (diag_open_)
        draw_diag(frame);
}

std::vector<hui::ui::Hint> SettingsScreen::hints() const
{
    using hui::ui::Button;
    if (diag_open_)
        return {{Button::cross, tr("Close")}, {Button::circle, tr("Close")}};
    return {{Button::cross, tr("Select")}, {Button::circle, tr("Back")}};
}

} // namespace orbit::clair
