#include "orbit/download_settings.hpp"
// Orbit Store TV app - App settings: sources, storage, pairing, the catalogue and updates.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The browser version's settings (src/Sources.tsx, src/Pairing.tsx,
// src/CatalogueUpdates.tsx, src/Updates.tsx, src/TvApp.tsx) on one page for
// a controller. Each section is laid out by one function that, given a draw
// list, also draws it, so what the focus moves between is what is drawn.

#include "orbit/screens.hpp"
#include "orbit/appearance.hpp"
#include "orbit/i18n.hpp"
#include "orbit/look.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace orbit
{

namespace
{

constexpr float kNasKeyboardTop = 560.0f;
// Vitrine: the same flat dark storefront background as the Settings screen behind
// this overlay (and Home/Explorer/Search) — the owner's choice in Settings.
ui::Color kVitrineBg()
{
    return ui::Color::rgb(look::prefs().geode_dark ? 0x000000 : 0x1f1f1f);
}

int seconds_until(double unix_time)
{
    return std::max(0, static_cast<int>(std::ceil(unix_time - unix_seconds())));
}

} // namespace

// ---- the screen ----

// The service words the NAS notices in English; a skipped-entries count is part of the sentence.
std::string nas_message(const std::string &error)
{
    unsigned long count = 0;
    if (std::sscanf(error.c_str(), "%lu entr", &count) == 1 &&
        error.find(" skipped: invalid, duplicated or not on your NAS address.") != std::string::npos)
        return trn(static_cast<long>(count),
                   "{count} entry was skipped: invalid, duplicated or not on your NAS address.",
                   "{count} entries were skipped: invalid, duplicated or not on your NAS address.");
    return std::string(tr(std::string_view(error)));
}

SettingsScreen::SettingsScreen(Context &context)
    : Screen(context), ntfy_form_(context), diagnostics_view_(context)
{
    nas_keyboard_.style.theme = keyboard_theme();
    nas_keyboard_.style.bindings = hui::ui::KeyboardBindings::standard();
    nas_keyboard_.style.max_length = 1000;
    nas_keyboard_.style.done_label = tr("Done");
    nas_keyboard_.set_bounds({ui::kGutter + 220.0f, kNasKeyboardTop + 40.0f, 1280.0f, 400.0f});
}

void SettingsScreen::open(Section section, bool content)
{
    section_ = section;
    confirm_restart_ = false;
    error_.clear();
    error_setting_ = Setting::none;
    age_ = 0.0f;
    scroll_.snap(0.0f);
    load_draft();
    setting_serial_ = ctx_.store.setting_result().serial;
    ctx_.store.want_settings(true);
    // Opens on the contents, or in the section's rows.
    cn_rows_ = content;
    cn_row_ = 0;
}

void SettingsScreen::close()
{
    ctx_.store.want_settings(false);
}

void SettingsScreen::load_draft()
{
    // The NAS is the only source, always on, with no notice to accept.
    draft_ = {"nas"};
    draft_acknowledged_ = true;
    first_setup_ = false;
    nas_url_.clear();
    nas_edit_ = false;
}

void SettingsScreen::close_nas_editor()
{
    nas_edit_ = false;
}

// "http://" is only accepted for a server given by its local IP address (192.168.x.x…); a name such as
// my.domain.me must be https. The keyboard starts on "http://", so a typed name is upgraded here.
static std::string normalised_nas_address(std::string address)
{
    while (!address.empty() && address.back() == ' ')
        address.pop_back();
    if (address.rfind("http://", 0) != 0)
        return address;
    const std::size_t end = address.find_first_of("/:?", 7);
    const std::string host = address.substr(7, end == std::string::npos ? std::string::npos : end - 7);
    const bool numeric = !host.empty() && host.find_first_not_of("0123456789.") == std::string::npos;
    if (!numeric && !host.empty())
        address.replace(0, 7, "https://");
    return address;
}

// Adds the server in one step (a typed or a found address): turns the NAS source on and saves it, so
// nothing is left to tick or press. Only when the download notice was already accepted; otherwise the
// address stays in the field and "Save sources" does it, as before.
void SettingsScreen::save_nas_now()
{
    const Snapshot &state = ctx_.store.state();
    const std::string address = normalised_nas_address(nas_url_);
    if (address.empty() || address == "https://" || address == "http://")
        return;
    std::vector<std::string> enabled = {"nas"};
    ctx_.store.save_sources(std::move(enabled), state.sources.notice_version, address);
}

bool SettingsScreen::update_available() const
{
    const Snapshot &state = ctx_.store.state();
    const std::string running = app_release_version(ctx_.app_version);
    const bool tv = state.have_tv_app && !state.tv_app.latest_version.empty() && !running.empty() &&
                    starter::compare_versions(state.tv_app.latest_version, running) > 0;
    return tv || (state.have_service_update && state.service.update_available);
}

SettingsScreen::UpdateOrbit SettingsScreen::update_orbit() const
{
    const Snapshot &state = ctx_.store.state();
    const SettingResult &result = ctx_.store.setting_result();
    const ServiceUpdate &service = state.service;
    const TvAppStatus &tv = state.tv_app;
    const bool tv_update = state.have_tv_app && tv.available && tv.update_available;
    // A release that's already saved only needs a restart (the service card offers it).
    const bool service_update = state.have_service_update && service.available && service.needs_install();
    const bool running = service.update_all && (service.busy || service.phase == "restarting");
    const bool tv_done = service.update_all && service.phase == "updated" && !service.tv_app_updated.empty();
    UpdateOrbit one;
    one.show = tv_update || service_update || running || tv_done;
    one.offer = (tv_update || service_update) && !running;
    const bool sending = result.busy && result.setting == Setting::update_all;
    // After a failed install, Orbit asks for a pause before the next one.
    const int wait = std::max(service_update ? seconds_until(service.retry_at) : 0,
                              tv_update ? seconds_until(tv.retry_at) : 0);
    one.enabled = !sending && !service.busy && !tv.busy && wait == 0 &&
                  (state.restart == Restart::idle || state.restart == Restart::done);
    if (tv_update && service_update)
        one.summary = tr("TV app {tv} and download service {service} are available.",
                         {{"tv", tv.latest_version}, {"service", service.latest_version}});
    else if (service_update)
        one.summary = tr("Download service {version} is available.", {{"version", service.latest_version}});
    else if (tv_update)
        one.summary = tr("TV app {version} is available.", {{"version", tv.latest_version}});
    else if (tv_done)
        one.summary = tr("TV app {version} is installed", {{"version", service.tv_app_updated}});
    if (sending)
        one.status = tr("Checking\xE2\x80\xA6");
    else if (service.update_all && service.phase == "tv-app" && tv.busy)
        one.status = tr("Downloading the TV app: {received} of {size}",
                        {{"received", format_bytes(tv.received)}, {"size", format_bytes(tv.size)}});
    else if (service.update_all && service.phase == "downloading")
        one.status = tr("Downloading the update: {size}", {{"size", format_bytes(service.received)}});
    else if (service.update_all && service.phase == "saving")
        one.status = tr("Saving the verified release\xE2\x80\xA6");
    else if (service.phase == "restarting")
        one.status = tr("Restarting the service…");
    else if (one.offer && wait > 0)
        one.status = tr("Please wait {seconds} s before another request.", {{"seconds", std::to_string(wait)}});
    return one;
}

std::vector<std::string> SettingsScreen::language_options() const
{
    std::string automatic = "English";
    for (const i18n::Language &l : i18n::languages())
        if (l.code == i18n::system())
            automatic = std::string(l.name);
    std::vector<std::string> out{tr("Automatic ({language})", {{"language", automatic}})};
    for (const i18n::Language &l : i18n::languages())
        out.emplace_back(l.name);
    return out;
}

int SettingsScreen::language_index() const
{
    const std::span<const i18n::Language> all = i18n::languages();
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
        if (all[static_cast<std::size_t>(i)].code == look::prefs().language)
            return i + 1;
    return 0;
}

void SettingsScreen::choose_language(int index) const
{
    const std::span<const i18n::Language> all = i18n::languages();
    if (index < 0 || index > static_cast<int>(all.size()))
        return;
    look::Prefs prefs = look::prefs();
    prefs.language = index == 0 ? std::string() : std::string(all[static_cast<std::size_t>(index - 1)].code);
    look::set(prefs);
    (void)i18n::choose(prefs.language);
}

// What the diagnostic report says about this app.
void SettingsScreen::save_diagnostics() const
{
    ctx_.store.save_diagnostics(app_release_version(ctx_.app_version),
                                std::string(i18n::language()) + "|geode");
}

// ---- input ----

void SettingsScreen::activate(const Control &control, Intent &intent, Feedback &feedback)
{
    const Snapshot &state = ctx_.store.state();
    feedback.play(hui::audio::Cue::select);
    look::Prefs prefs = look::prefs();
    switch (control.kind)
    {
    case Kind::motion:
        prefs.reduced_motion = control.index == 1;
        look::set(prefs);
        break;
    case Kind::art_behind:
        prefs.art_behind = control.index == 0;
        look::set(prefs);
        break;
    case Kind::geode_bg:
        // 0: black, 1: grey, 2: the ambient glow effect (geode_dark keeps whichever of
        // black/grey was last chosen, so switching away from the effect remembers it).
        if (control.index == 2)
            prefs.geode_glow = true;
        else
        {
            prefs.geode_glow = false;
            prefs.geode_dark = control.index == 0;
        }
        look::set(prefs);
        break;
    case Kind::show_hints_toggle:
        prefs.show_hints = !prefs.show_hints;
        look::set(prefs);
        break;
    case Kind::language:
        choose_language(control.index);
        break;
    case Kind::appearance:
        if (control.index >= 0 && static_cast<std::size_t>(control.index) < appearance::count())
        {
            ctx_.appearance = static_cast<std::size_t>(control.index);
            appearance::save(ctx_.appearance);
        }
        break;
    case Kind::keyboard:
    {
        static const char *const layouts[] = {"auto", "qwerty", "azerty"};
        if (control.index >= 0 && control.index < 3)
        {
            ctx_.keyboard_choice = layouts[control.index];
            ctx_.store.set_keyboard(layouts[control.index]);
        }
        break;
    }
    case Kind::download_recovery_less:
    case Kind::download_recovery_more:
        if (!ctx_.store.setting_result().busy && control.index >= 0 && control.index < 4) {
            int i = control.index, current = state.system.download_recovery[i];
            const auto choices = download_choices(i, current);
            auto at = std::find(choices.begin(), choices.end(), current);
            if (control.kind == Kind::download_recovery_more && at + 1 != choices.end())
                ctx_.store.set_download_recovery(i, *(at + 1));
            else if (control.kind == Kind::download_recovery_less && at != choices.begin())
                ctx_.store.set_download_recovery(i, *(at - 1));
        }
        break;
    case Kind::connections_less:
    case Kind::connections_more:
        if (!ctx_.store.setting_result().busy) {
            const int current = state.system.download_connections;
            const auto choices = connection_choices(current);
            auto at = std::find(choices.begin(), choices.end(), current);
            if (control.kind == Kind::connections_more && at + 1 != choices.end())
                ctx_.store.set_download_connections(*(at + 1));
            else if (control.kind == Kind::connections_less && at != choices.begin())
                ctx_.store.set_download_connections(*(at - 1));
        }
        break;
    case Kind::download_limit_less:
    case Kind::download_limit_more:
        if (!ctx_.store.setting_result().busy) {
            const int limit = state.system.concurrent_downloads + (control.kind == Kind::download_limit_more ? 1 : -1);
            if (limit >= 1 && limit <= 8) ctx_.store.set_download_limit(limit);
        }
        break;
    case Kind::view_diagnostics:
        error_.clear();
        diagnostics_view_.open();
        break;
    case Kind::save_diagnostics:
        error_.clear();
        save_diagnostics();
        break;
    case Kind::own_dns_toggle:
        error_.clear();
        ctx_.store.set_own_dns(!state.system.own_dns);
        break;
    case Kind::game_updates_check:
        error_.clear();
        ctx_.store.check_game_updates();
        break;
    case Kind::sound_volume:
        break; // left and right change it
    case Kind::sounds_toggle:
        error_.clear();
        ctx_.store.set_sounds_off(!state.system.sounds_off);
        break;
    case Kind::art_cache_clear:
        error_.clear();
        ctx_.store.art_cache(true);
        break;
    case Kind::ps4_toggle:
        error_.clear();
        ctx_.store.set_ps4_hidden(!state.system.ps4_hidden);
        break;
    case Kind::notifications_toggle:
        error_.clear();
        ctx_.store.set_download_notifications(!state.system.download_notifications);
        break;
    case Kind::notification_event:
        error_.clear();
        if (control.index >= 0 && control.index < static_cast<int>(state.system.notification_events.size()))
            ctx_.store.set_notification_event(
                control.index, !state.system.notification_events[static_cast<std::size_t>(control.index)]);
        break;
    case Kind::auto_install_toggle:
        error_.clear();
        ctx_.store.set_auto_install_packages(!state.system.auto_install_packages);
        break;
    case Kind::packages_toggle:
        error_.clear();
        ctx_.store.set_delete_packages(!state.system.delete_packages);
        break;
    case Kind::ntfy_open:
        error_.clear();
        ntfy_form_.open();
        break;
    case Kind::update_all:
        error_.clear();
        ctx_.store.update_orbit();
        break;
    case Kind::source:
    {
        if (control.index >= static_cast<int>(state.sources.options.size()))
            break;
        const std::string &id = state.sources.options[static_cast<std::size_t>(control.index)].id;
        const auto at = std::find(draft_.begin(), draft_.end(), id);
        if (at != draft_.end())
            draft_.erase(at);
        else
            draft_.push_back(id);
        break;
    }
    case Kind::acknowledge:
        draft_acknowledged_ = !draft_acknowledged_;
        break;
    case Kind::nas_url:
        nas_edit_ = true;
        if (nas_url_.empty())
            nas_url_ = "https://";
        nas_keyboard_.enter();
        nas_keyboard_.set_length(static_cast<int>(nas_url_.size()));
        feedback.play(hui::audio::Cue::modal_open);
        break;
    case Kind::nas_detect:
        error_.clear();
        feedback.play(hui::audio::Cue::modal_open);
        ctx_.store.discover_atlas(state.address);
        break;
    case Kind::save_sources:
    {
        error_.clear();
        // Only a typed address is sent; "https://" alone is the untouched prefix.
        const std::string address = normalised_nas_address(nas_url_);
        std::optional<std::string> nas;
        if (!address.empty() && address != "https://" && address != "http://")
            nas = address;
        ctx_.store.save_sources(draft_, state.sources.notice_version, nas);
        break;
    }
    case Kind::drive:
    {
        const std::string id =
            control.index > 0 && control.index <= static_cast<int>(state.drives.size())
                ? state.drives[static_cast<std::size_t>(control.index - 1)].id
                : std::string();
        if (id != state.system.preferred_storage)
        {
            error_.clear();
            ctx_.store.set_preferred_storage(id);
        }
        break;
    }
    case Kind::refresh_catalogue:
        error_.clear();
        ctx_.store.refresh_catalogue();
        break;
    case Kind::tv_check:
        error_.clear();
        ctx_.store.check_tv_app();
        break;
    case Kind::tv_install:
        error_.clear();
        ctx_.store.install_tv_app(state.tv_app.latest_version, state.tv_app.checksum);
        break;
    case Kind::service_check:
        error_.clear();
        ctx_.store.check_service_update();
        break;
    case Kind::service_install:
        error_.clear();
        ctx_.store.install_service_update(state.service.latest_version, state.service.checksum);
        break;
    case Kind::service_restart:
        confirm_restart_ = true;
        feedback.play(hui::audio::Cue::modal_open);
        break;
    case Kind::restart_confirm:
        error_.clear();
        ctx_.store.restart_service();
        break;
    case Kind::restart_cancel:
        confirm_restart_ = false;
        break;
    case Kind::restart_retry:
        ctx_.store.start_orbit();
        break;
    case Kind::open_browser:
        feedback.play(hui::audio::Cue::launch);
        if (!ctx_.open_browser || !ctx_.open_browser())
            intent.toast = tr("The browser could not be opened.");
        break;
    }
}

Intent SettingsScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    Intent intent;
    age_ += dt;
    const SettingResult &result = ctx_.store.setting_result();
    if (result.serial != setting_serial_ && !result.busy)
    {
        setting_serial_ = result.serial;
        error_ = result.error;
        error_setting_ = result.setting;
        if (error_.empty())
        {
            switch (result.setting)
            {
            case Setting::atlas_discover:
                nas_url_ = ctx_.store.state().atlas_found;
                intent.toast = tr("Géode server found");
                save_nas_now();
                break;
            case Setting::sources:
                intent.toast = tr("Sources saved");
                if (first_setup_)
                {
                    // Setting up is done: on to the games.
                    intent.kind = Intent::Kind::show_tab;
                    intent.tab = tab::discover;
                }
                load_draft();
                break;
            case Setting::storage:
                intent.toast = tr("Default drive saved");
                break;
            case Setting::service_restart:
                confirm_restart_ = false;
                break;
            default:
                break;
            }
        }
    }
    if (ntfy_form_.active())
    {
        if (focused)
            ntfy_form_.update(input, dt, feedback);
        return intent;
    }
    if (diagnostics_view_.active())
    {
        if (focused)
            diagnostics_view_.update(input, dt, feedback);
        return intent;
    }
    // The My NAS address: the keyboard takes every button while it is open.
    // Géode: the keyboard as the search has it, flat keys under the typed address.
    xb::keyboard_look(nas_keyboard_.style, false);
    nas_keyboard_.style.panel = false;
    nas_keyboard_.style.surfaces = false;
    nas_keyboard_.style.binding_glyphs = false;
    nas_keyboard_.style.gap = 8.0f;
    nas_keyboard_.style.label_size = 36.0f;
    nas_keyboard_.style.wide_label_size = 20.0f;
    nas_keyboard_.style.theme.primary = ui::Color::rgb(0x3d7bff);
    nas_keyboard_.style.theme.on_primary = ui::Color::rgb(0xffffff);
    nas_keyboard_.set_bounds({580.0f, 560.0f, 760.0f, 380.0f});
    nas_keyboard_.style.bindings = hui::ui::KeyboardBindings::standard();
    nas_keyboard_.style.max_length = 1000;
    nas_keyboard_.set_azerty(ctx_.azerty);
    nas_keyboard_.style.space_label = tr("Space");
    nas_keyboard_.style.done_label = tr("Done");
    nas_keyboard_.set_active(nas_edit_);
    nas_keyboard_.update(dt);
    nas_keyboard_in_.target = nas_edit_ ? 1.0f : 0.0f;
    nas_keyboard_in_.update(dt, 14.0f);
    if (focused && nas_edit_)
    {
        const hui::ui::Event event = nas_keyboard_.handle(input, feedback);
        for (int i = 0; i < nas_keyboard_.erased() && !nas_url_.empty(); ++i)
        {
            std::size_t pos = nas_url_.size() - 1;
            while (pos > 0 && (static_cast<unsigned char>(nas_url_[pos]) & 0xc0) == 0x80)
                --pos;
            nas_url_.resize(pos);
        }
        if (nas_url_.size() + nas_keyboard_.typed().size() <= 1000)
            nas_url_ += nas_keyboard_.typed();
        nas_keyboard_.set_length(static_cast<int>(nas_url_.size()));
        if (event == hui::ui::Event::activated || event == hui::ui::Event::cancelled)
        {
            close_nas_editor();
            if (event == hui::ui::Event::activated)
                save_nas_now();
            feedback.play(hui::audio::Cue::modal_close);
        }
        return intent;
    }

    // A saved setting's toast (above) and what the rows ask for both count.
    keep_row_focus(false);
    const Intent more = update_cinema(input, dt, feedback, focused);
    keep_row_focus(true);
    if (intent.kind == Intent::Kind::none && intent.toast.empty())
        return more;
    if (!more.toast.empty())
        intent.toast = more.toast;
    return intent;
}

// ---- drawing ----

void SettingsScreen::draw(Frame &frame, bool focused) const
{
    draw_look(frame, focused);
    ntfy_form_.draw(frame);
    diagnostics_view_.draw(frame);
    const ui::Type &type = ctx_.type;
    // ---- the My NAS address: a view of its own, as the search has ----
    if (nas_keyboard_in_.value > 0.01f)
    {
        hui::gfx::DrawList &overlay = frame.overlay;
        overlay.push_opacity(nas_keyboard_in_.value);
        if (cn::atlas())
        {
            // Vitrine: a flat dark fill of its own, so the Settings rows behind don't
            // show through and clash with this overlay's own text — no PlayStation
            // top line either, to match — or the same ambient glow as the rest of
            // Settings when that's the owner's choice.
            if (look::prefs().geode_glow)
            {
                frame.backdrop.mode = hui::gfx::BackdropMode::rays;
                frame.backdrop.time = ctx_.clock;
                frame.backdrop.colors[0] = ui::Color::rgb(0x0a0e13);
                frame.backdrop.colors[1] = ui::Color::rgb(0x141b22);
                frame.backdrop.colors[2] = ui::Color::rgb(0x34444a);
                frame.backdrop.colors[3] = ui::Color::rgb(0xdab8aa);
                frame.backdrop.params[0] = 1.6f; // the html reference's own default (and max) intensity
            }
            else
                overlay.gradient_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, kVitrineBg(), kVitrineBg());
        }
        else
            draw_geode_sky(overlay, type);
        ui::text_fit(overlay, type.semibold, tr("My NAS index address"), 960.0f, 243.0f, 64.0f, 1500.0f,
                     ui::Color::rgb(0xffffff), ui::Align::center);
        // What was typed, its end in view, with the cursor, on a thin line.
        std::string shown = nas_url_;
        bool cut = false;
        while (shown.size() > 1 && type.light.measure(cut ? "\xE2\x80\xA6" + shown : shown, 44.0f) > 780.0f)
        {
            std::size_t n = 1;
            while (n < shown.size() && (static_cast<unsigned char>(shown[n]) & 0xc0) == 0x80)
                ++n;
            shown.erase(0, n);
            cut = true;
        }
        if (cut)
            shown = "\xE2\x80\xA6" + shown;
        const float typed = ui::text(overlay, type.light, shown, 560.0f, 388.0f, 44.0f, ui::Color::rgb(0xffffff));
        overlay.rounded_rect({563.0f + typed, 344.0f, 3.0f, 52.0f}, 0.0f, ui::Color::rgb(0xffffff));
        overlay.rounded_rect({560.0f, 420.0f, 800.0f, 2.0f}, 0.0f, ui::Color::rgb(0xffffff, 0.38f));
        hui::ui::Canvas canvas{overlay, ctx_.fonts, frame.glass_texture, ctx_.clock};
        nas_keyboard_.draw(canvas);
        overlay.pop_opacity();
    }
}

void SettingsScreen::draw_look(Frame &frame, bool) const
{
    draw_cinema(frame);
}

std::vector<hui::ui::Hint> SettingsScreen::hints() const
{
    if (ntfy_form_.active())
        return ntfy_form_.hints();
    if (diagnostics_view_.active())
        return diagnostics_view_.hints();
    if (nas_edit_)
        return {{hui::ui::Button::cross, tr("Type")},     {hui::ui::Button::square, tr("Delete")},
                {hui::ui::Button::triangle, tr("Space")}, {hui::ui::Button::l2, tr("Capitals")},
                {hui::ui::Button::r2, tr("Symbols")},     {hui::ui::Button::circle, tr("Back")}};
    return cinema_hints();
}

} // namespace orbit
