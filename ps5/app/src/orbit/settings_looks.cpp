#include "orbit/appearance.hpp"
#include "orbit/download_settings.hpp"
// Orbit Store TV app - App settings in Crossbar: each section is a folder
// with its value beside it; inside, each setting is a row, and its values
// open in a menu beside the list. Every row acts through Store's own
// activate(), so a setting behaves the same in either interface.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/i18n.hpp"
#include "orbit/look.hpp"
#include "orbit/screens.hpp"
#include "orbit/starter.hpp"
#include "orbit/thread.hpp"

#include <algorithm>
#include <cmath>

namespace orbit
{

namespace
{

constexpr const char *kTitles[] = {/* i18n */ "Game catalogue", /* i18n */ "Appearance", /* i18n */ "Language",
                                   /* i18n */ "Sound",          /* i18n */ "Updates",
                                   /* i18n */ "More settings"};
constexpr icons::Icon kIcons[] = {icons::Icon::refresh, icons::Icon::palette, icons::Icon::globe, icons::Icon::spark,
                                  icons::Icon::update,  icons::Icon::more};
// Géode's sections: a short name each.
constexpr const char *kChipLabels[] = {/* i18n */ "Catalogue", /* i18n */ "Appearance", /* i18n */ "Language",
                                       /* i18n */ "Sound",     /* i18n */ "Updates",
                                       /* i18n */ "More"};
constexpr const char *kNotice =
    /* i18n */ "You are responsible for checking that your downloads are lawful. Third-party downloads are at your own risk. Only download content you have permission to access and use, following applicable law and the provider’s terms. Public links do not prove permission, and the service does not guarantee the files’ safety or authenticity.";
constexpr const char *kSavedElf = "/data/orbit-store/orbit_store.elf";
// The ambient glow's 6 reference colour themes (RaysTheme in backdrop_spec.hpp),
// in that same order.
constexpr const char *kGlowThemeNames[] = {/* i18n */ "Ardoise",     /* i18n */ "Noir sombre",
                                           /* i18n */ "Bleu nuit",   /* i18n */ "Émeraude",
                                           /* i18n */ "Violet",      /* i18n */ "Bordeaux"};
const ui::Color kVitrineBlue = ui::Color::rgb(0x0072ce); // PlayStation blue

// A release's own tag, normalised the same way the game page reads it (its own
// tagged() lives in discover_looks.cpp's anonymous namespace, in another translation
// unit, so this mirrors it rather than sharing it).
bool catalogue_tagged(const Release &r, const char *tag)
{
    std::string t;
    for (const char c : r.tagline)
        if (c != ' ' && c != '\t')
            t.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return t == tag;
}

// Games, DLC and updates on offer in the whole catalogue, for one platform — not what's
// installed or downloaded, just what the NAS lists.
std::string catalogue_counts(const Snapshot &state, const std::string &platform)
{
    int games = 0, dlc = 0, updates = 0;
    for (const Game &g : state.games)
    {
        if (g.platform != platform)
            continue;
        ++games;
        for (const Release &r : g.releases)
        {
            if (catalogue_tagged(r, "DLC"))
                ++dlc;
            else if (catalogue_tagged(r, "UPDATES"))
                ++updates;
        }
    }
    return trn(games, "{count} game", "{count} games") + " \xC2\xB7 " + trn(dlc, "{count} DLC", "{count} DLC") +
           " \xC2\xB7 " + trn(updates, "{count} update", "{count} updates");
}

int wait_for(double unix_time)
{
    return std::max(0, static_cast<int>(std::ceil(unix_time - unix_seconds())));
}

bool browser_source(const std::string &id)
{
    return id == "vikingfile" || id == "akirabox" || id == "datanodes" || id == "1fichier";
}

// Géode: a setting's choices (menu_choices(), below) are one bar per row, full
// height of the panel — long lists (Background's 15 presets) need to scroll to
// stay reachable. Keeps these in step with that draw loop.
constexpr float kChoiceRowStep = 76.0f;  // bh (68) + gap (8)
constexpr float kChoiceListTop = 186.0f; // 140 (panel.y) + 46
constexpr float kChoiceListBottom = 940.0f; // panel.y (140) + panel.h (820) - 20
// The scroll offset (pixels) that keeps row `active` of `count` fully in view,
// nudged as little as possible from `from` (the current offset, or 0 to jump
// straight to it).
float choice_scroll_for(int active, int count, float from)
{
    const float avail = kChoiceListBottom - kChoiceListTop;
    const float total = static_cast<float>(std::max(0, count)) * kChoiceRowStep;
    const float item_top = static_cast<float>(std::max(0, active)) * kChoiceRowStep;
    float target = from;
    if (item_top < target)
        target = item_top;
    if (item_top + kChoiceRowStep > target + avail)
        target = item_top + kChoiceRowStep - avail;
    return std::clamp(target, 0.0f, std::max(0.0f, total - avail));
}

} // namespace

// Rows come and go while a section is open: Update Orbit appears with a release and goes once
// it's installed. The focus stays on the same setting rather than at the same position.
void SettingsScreen::keep_row_focus(bool after)
{
    int &row = cn_row_;
    const std::vector<XbEntry> entries = section_entries();
    const int count = static_cast<int>(entries.size());
    const auto same = [](XbEntry a, XbEntry b) { return a.kind == b.kind && a.index == b.index; };
    if (after)
    {
        focus_row_ = row >= 0 && row < count ? entries[row] : XbEntry{0, 0};
        return;
    }
    if (focus_row_.kind == 0 || (row >= 0 && row < count && same(entries[row], focus_row_)))
        return;
    for (int i = 0; i < count; ++i)
        if (same(entries[i], focus_row_))
        {
            row = i;
            return;
        }
}

std::vector<SettingsScreen::XbEntry> SettingsScreen::section_entries() const
{
    // The current section's settings, one row each.
    std::vector<XbEntry> out;
    switch (section_)
    {
    case Section::catalogue:
        out.push_back({'x', 0}); // PS5/PS4 counts: games, DLC, updates in the catalogue
        out.push_back({'y', 0}); // Installed games the console itself reports (Library)
        out.push_back({'c', 0});
        out.push_back({'F', 0}); // PS4 games: shown or hidden
        // The NAS address used to be typed, found on the network or saved here (kinds
        // 'M', 'G', 'v'): it's fixed in the code now (see state.c's default sources),
        // so there's nothing left to configure.
        break;
    case Section::appearance:
        out.push_back({'B', 0});
        if (look::prefs().geode_glow)
            out.push_back({'T', 0}); // the glow's own colour theme, only while it's chosen
        out.push_back({'H', 0});
        break;
    case Section::language:
        out.push_back({'L', 0});
        out.push_back({'Y', 0});
        break;
    case Section::sound:
        out.push_back({'S', 0});
        out.push_back({'Q', 0});
        break;
    case Section::updates:
        out.push_back({'t', 0});
        out.push_back({'u', 0});
        break;
    default:
        out.push_back({'E', 0});
        out.push_back({'V', 0});
        break;
    }
    return out;
}

xb::List SettingsScreen::rows_of(const std::vector<XbEntry> &entries) const
{
    xb::List list;
    list.size = static_cast<int>(entries.size());
    list.fill = [this, entries](int i, xb::Row &row)
    {
        const Snapshot &state = ctx_.store.state();
        const SettingResult &result = ctx_.store.setting_result();
        const XbEntry entry = entries[static_cast<std::size_t>(i)];
        row.has_icon = true;
        row.key = std::string(1, entry.kind) + std::to_string(entry.index);
        const auto error_for = [&](std::initializer_list<Setting> settings)
        {
            for (Setting s : settings)
                if (error_setting_ == s && !error_.empty())
                    return std::string(tr(std::string_view(error_)));
            return std::string();
        };
        switch (entry.kind)
        {
        case 's':
        {
            // A section, with what it's set to.
            const auto section = static_cast<Section>(entry.index);
            row.icon = kIcons[entry.index];
            row.title = tr(kTitles[entry.index]);
            row.value = crossbar_value(section);
            row.dot = section == Section::updates && update_available();
            row.folder = true;
            switch (section)
            {
            case Section::catalogue:
                row.text = tr("New games arrive without reinstalling the service. Your PS5 checks when the service starts and every six hours, and keeps a saved catalogue for browsing offline.");
                break;
            case Section::updates:
                row.text = tr("The service has two parts: this TV app, and the download service that keeps running after you close it. Update both at once, or each one below.");
                break;
            case Section::appearance:
                row.text = tr("Choose how the service looks and moves on this device. Your queue, favourites and settings stay the same.");
                break;
            default:
                row.text = tr("Auto-start and payload managers are in the browser version.");
                break;
            }
            break;
        }
        case 'o':
        {
            // A source: on or off until saved.
            const SourceOption &option = state.sources.options[static_cast<std::size_t>(entry.index)];
            row.icon = browser_source(option.id) ? icons::Icon::globe : icons::Icon::cloud;
            row.title = option.label;
            row.sub = trn(option.release_count, "{count} download option", "{count} download options");
            row.toggle = contains(draft_, option.id) ? 1 : 0;
            row.off = result.busy && result.setting == Setting::sources;
            if (option.id == "vikingfile")
                row.text = tr("Complete verification if shown, then wait. The service will check the generated download link automatically.");
            else if (option.id == "1fichier")
                row.text = tr("On {provider}, complete any verification and select the site’s {button} button.",
                              {{"provider", option.label}, {"button", tr("Download")}});
            else if (option.id == "akirabox")
                row.text = tr("Complete verification on AkiraBox, then wait for the service to check the download link.");
            else if (option.id == "datanodes")
                row.text = tr("Scroll to the bottom, select Continue to Download, then Free Download. Wait for the countdown and select Start Download.");
            if (state.sources.acknowledged)
                row.text += (row.text.empty() ? "" : " ") +
                            std::string(tr("Turning off a source hides its download options and pauses its unfinished "
                                           "downloads. Saved files stay on your drive. Turn the source back on and resume "
                                           "from Downloads when you\xE2\x80\x99re ready."));
            break;
        }
        case 'a':
            // The notice, and the promise that goes with it.
            row.icon = icons::Icon::info;
            row.title = tr("Before you download");
            row.sub = tr("I understand the risks and will only download content I\xE2\x80\x99m "
                         "legally entitled to access and use.");
            row.check = draft_acknowledged_ ? 1 : 0;
            row.text = tr(kNotice);
            row.off = result.busy && result.setting == Setting::sources;
            break;
        case 'v':
        {
            const bool saving = result.busy && result.setting == Setting::sources;
            const bool can_save = !saving;
            row.icon = icons::Icon::check;
            row.primary = can_save;
            row.title = saving ? tr("Saving\xE2\x80\xA6") : tr("Save");
            row.sub = tr("Saved for this console and its paired devices.");
            row.off = !can_save;
            row.detail = error_for({Setting::sources});
            row.warn = !row.detail.empty();
            break;
        }
        case 'd':
        {
            const std::string &preferred = state.system.preferred_storage;
            bool known = preferred.empty();
            row.icon = icons::Icon::drive;
            row.title = tr("Default drive");
            row.value = tr("Choose automatically");
            for (const Drive &drive : state.drives)
                if (drive.id == preferred)
                {
                    row.value = i18n::place(drive.label);
                    known = true;
                }
            row.text = tr("New downloads start with this drive selected under Save to. Choosing another "
                          "drive for a download also makes it the default.");
            if (!known)
            {
                row.warn = true;
                row.text += " " + std::string(tr("Your default drive isn\xE2\x80\x99t connected. Until it is, Save to "
                                                 "starts with the first drive available."));
            }
            if (state.drives.empty())
                row.text += " " + std::string(tr("No writable drives found. Connect a USB drive, then come back here."));
            row.detail = error_for({Setting::storage});
            break;
        }
        case 'R':
            row.icon = icons::Icon::layers;
            row.title = tr(download_settings[entry.index].label);
            row.value = std::to_string(state.system.download_recovery[entry.index]);
            row.text = tr(entry.index < 2 ? download_recovery_help : download_speed_help);
            row.detail = error_for({Setting::download_recovery});
            break;
        case 'C':
            row.icon = icons::Icon::layers;
            row.title = tr("Connections per download");
            row.value = std::to_string(state.system.download_connections);
            row.text = tr(connections_help);
            if (result.setting == Setting::download_connections && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'l':
            row.icon = icons::Icon::layers;
            row.title = tr("Simultaneous downloads");
            row.value = std::to_string(state.system.concurrent_downloads);
            row.text = tr("Choose 1–8 games. One by default. Lowering the limit lets current downloads finish.");
            if (result.setting == Setting::download_limit && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'N':
            // As Archive.org's row: the state, where it sends, and a form behind Cross.
            row.icon = icons::Icon::info;
            row.title = tr("ntfy notifications");
            row.value = state.ntfy.enabled ? tr("On") : tr("Off");
            if (state.ntfy.enabled)
                row.sub = ntfy_address(state.ntfy);
            row.text = tr("Get a push notification on your phone or computer for the events you choose. "
                          "Subscribe to the same topic in the ntfy app.");
            break;
        case 'I':
            row.icon = icons::Icon::info;
            row.title = tr("Install after downloading");
            row.toggle = state.system.auto_install_packages ? 1 : 0;
            row.sub = tr("The service can install a downloaded PKG on your PS5 as soon as it has been checked. Game images are not installed this way.");
            row.off = result.busy && result.setting == Setting::auto_install_packages;
            if (result.setting == Setting::auto_install_packages && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'P':
            row.icon = icons::Icon::info;
            row.title = tr("Delete packages after installing");
            row.toggle = state.system.delete_packages ? 1 : 0;
            row.sub = tr("The service can delete a PKG or FPKG once it has installed on your PS5, to free up space. If installation fails, the package is kept so you can try again.");
            row.off = result.busy && result.setting == Setting::packages;
            if (result.setting == Setting::packages && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'n':
            row.icon = icons::Icon::bell;
            row.title = tr("On this PS5");
            row.toggle = state.system.download_notifications ? 1 : 0;
            row.sub = tr("Notifications appear on this PS5, even while you play.");
            row.off = result.busy && result.setting == Setting::notifications;
            if (result.setting == Setting::notifications && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'e':
        {
            // One of the events, chosen for this PS5 and ntfy alike.
            const auto at = static_cast<std::size_t>(entry.index);
            row.icon = icons::Icon::check;
            row.title = tr(kNotificationEvents[at].label);
            row.toggle = state.system.notification_events[at] ? 1 : 0;
            // The list's one explanation goes on its first row; the updates row says what it costs.
            if (at == 0)
                row.sub = tr("Your choices apply to this PS5 and to ntfy.");
            if (at == 4 && state.system.notification_events[at])
                row.sub = tr("To tell you about updates, the service checks for a new release every six hours.");
            row.off = result.busy && result.setting == Setting::notification_event;
            if (result.setting == Setting::notification_event && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        }
        case 'p':
            row.icon = icons::Icon::link;
            row.title = tr("Pair a phone or computer");
            row.text = std::string(tr("Browse and queue downloads from another device on the same network as this PS5. Downloads still run on this console.")) +
                       " " + tr("The code changes when the service restarts. Devices you’ve paired stay paired.");
            break;
        case 'x':
            row.has_icon = false;
            row.platforms = true;
            row.ps5_detail = catalogue_counts(state, "ps5");
            row.ps4_detail = catalogue_counts(state, "ps4");
            break;
        case 'y':
            // Temporary troubleshooting line for "Jouer"/update detection: what the console
            // itself reports as installed (/api/v1/library), separate from the catalogue's
            // own counts above — tells whether the scan finds anything at all here.
            row.icon = icons::Icon::info;
            row.title = tr("Installed games detected");
            row.sub = state.have_library
                          ? trn(static_cast<int>(state.library_games().size()), "{count} game", "{count} games") +
                                (state.library.status.empty() ? std::string() : " \xC2\xB7 " + state.library.status) +
                                (state.library.message.empty() ? std::string() : " \xC2\xB7 " + state.library.message)
                          : std::string(tr("Not checked yet"));
            break;
        case 'c':
        {
            const CatalogueStatus &catalogue = state.catalogue;
            row.icon = icons::Icon::refresh;
            const bool sending = result.busy && result.setting == Setting::catalogue;
            const int wait = wait_for(catalogue.check_after);
            row.title = sending || catalogue.busy ? tr("Refreshing catalogue\xE2\x80\xA6")
                        : wait > 0                ? tr("Refresh in {seconds} s", {{"seconds", std::to_string(wait)}})
                                                  : tr("Refresh catalogue");
            const bool can = catalogue.available && !catalogue.busy && !sending && wait == 0;
            row.primary = can;
            row.off = !can;
            if (state.have_catalogue_status)
                row.sub = trn(catalogue.game_count, "{count} game", "{count} games") + " \xC2\xB7 " +
                          tr("Catalogue {revision}", {{"revision", std::to_string(catalogue.revision)}}) + " \xC2\xB7 " +
                          (catalogue.checked_at > 0.0 ? tr("Checked {time}", {{"time", format_age(catalogue.checked_at, unix_seconds())}})
                                                      : std::string(tr("Not checked yet")));
            row.text = tr("New games arrive without reinstalling the service. Your PS5 checks when the service starts and every six hours, and keeps a saved catalogue for browsing offline.");
            if (state.have_catalogue_status && !catalogue.available)
                row.text += " " + std::string(tr("Refreshing works with the service running on your PS5. This copy uses its bundled catalogue."));
            row.detail = error_setting_ == Setting::catalogue && !error_.empty() ? std::string(tr(std::string_view(error_)))
                         : !catalogue.error.empty()                              ? std::string(tr(std::string_view(catalogue.error)))
                                                                                 : std::string();
            break;
        }
        case 'U':
        {
            // Both parts in one press.
            const UpdateOrbit one = update_orbit();
            row.icon = icons::Icon::update;
            row.title = tr("Update the service");
            row.dot = one.offer;
            row.sub = one.status.empty() ? one.summary : one.status;
            row.text = tr("The TV app and the download service update together. Downloads pause while the service restarts, then continue.");
            row.off = !one.offer || !one.enabled;
            row.detail = error_for({Setting::update_all});
            row.warn = !row.detail.empty();
            break;
        }
        case 't':
        {
            // This app: its version, what's new, and what to do about it.
            const TvAppStatus &tv = state.tv_app;
            const std::string running = app_release_version(ctx_.app_version);
            const bool newer = !tv.latest_version.empty() && !running.empty() &&
                               starter::compare_versions(tv.latest_version, running) > 0;
            const bool waiting = tv.installed == "orbit" && !tv.installed_version.empty() && !running.empty() &&
                                 starter::compare_versions(tv.installed_version, running) > 0;
            row.icon = icons::Icon::tv;
            row.title = tr("Version");
            row.value = running.empty() ? std::string(tr("Unknown")) : running;
            row.dot = newer && !waiting;
            row.text = tr("The TV app, the app you’re using now.");
            if (!state.have_tv_app || !tv.available)
                row.sub = state.have_tv_app            ? tr("Updates work with the service running on your PS5.")
                          : state.have_service_update ? tr("Checking for TV app updates needs version 0.6.0 or later. Update the download service below.")
                                                      : tr("Loading\xE2\x80\xA6");
            else if (tv.phase == "downloading")
                row.sub = tr("Downloading the TV app: {received} of {size}",
                             {{"received", format_bytes(tv.received)}, {"size", format_bytes(tv.size)}});
            else if (tv.phase == "verifying")
                row.sub = tr("Checking the download\xE2\x80\xA6");
            else if (tv.phase == "installing")
                row.sub = tr("Installing\xE2\x80\xA6");
            else if (tv.phase == "manual")
                row.sub = tr("Installing a TV app update here is not reliable. Install it with Package Installer instead; the link is below.");
            else if (tv.phase == "checked" && !newer && !waiting)
                row.sub = tr("You\xE2\x80\x99re using the latest version.");
            else if (!tv.latest_version.empty() && !check_fresh(tv.checked_at, unix_seconds()) && !tv.busy && newer)
                row.sub = tr("Check for updates again before installing.");
            else if (newer && !waiting && !tv.busy)
                row.sub = tr("Version {version} is available. Press to install it.", {{"version", tv.latest_version}});
            if (tv.phase == "downloading" && tv.size > 0.0)
                row.bar = static_cast<float>(std::clamp(tv.received / tv.size, 0.0, 1.0));
            if (waiting || (tv.phase == "installed" && newer))
                row.text += " " + tr("Close this app (press the PS button, then Close Application) and open it again from your Games row. If version {running} still opens, restart your PS5.",
                                     {{"running", running}});
            row.detail = error_for({Setting::tv_check, Setting::tv_install});
            if (row.detail.empty() && !tv.error.empty())
                row.detail = tr(std::string_view(tv.error));
            row.warn = !row.detail.empty();
            break;
        }
        case 'r':
        {
            // The download service, and a restart that needs you.
            const ServiceUpdate &service = state.service;
            const std::string &running = !service.running_version.empty() ? service.running_version : state.system.version;
            row.icon = icons::Icon::box;
            row.title = tr("Download service");
            row.value = running.empty() ? std::string(tr("Unknown")) : running;
            row.dot = state.have_service_update && service.update_available;
            row.text = tr("The service, which downloads your games and keeps running after you close this app.");
            const Restart restart = state.restart;
            const int wait = wait_for(service.retry_at);
            if (restart == Restart::manual || restart == Restart::failed)
            {
                row.warn = true;
                row.sub = restart == Restart::manual ? tr("Start the service from your payload manager") : tr("The service didn’t restart");
                row.text = restart == Restart::manual
                               ? tr("This app can’t start the service here. Run {path} from your payload manager. This screen reconnects by itself.",
                                    {{"path", kSavedElf}})
                               : tr("Run {path} from your payload manager, or try again.", {{"path", kSavedElf}});
                if (!state.restart_detail.empty())
                    row.text += " (" + state.restart_detail + ")";
            }
            else if (!state.have_service_update || !service.available)
                row.sub = tr("Updates work with the service running on your PS5.");
            // During Update Orbit, its own row shows the progress.
            else if (service.phase == "downloading" && !service.update_all)
            {
                row.sub = tr("Downloading the update: {size}", {{"size", format_bytes(service.received)}});
                if (service.total > 0.0)
                    row.bar = static_cast<float>(std::clamp(service.received / service.total, 0.0, 1.0));
            }
            else if (service.phase == "saving" && !service.update_all)
                row.sub = tr("Saving the verified release\xE2\x80\xA6");
            else if (wait > 0 && !service.busy)
                row.sub = tr("Please wait {seconds} s before another request.", {{"seconds", std::to_string(wait)}});
            else if (service.phase == "checked" && service.latest_version == running)
                row.sub = tr("You\xE2\x80\x99re running the latest version. You can reinstall it if "
                             "needed.");
            else if (!service.latest_version.empty() && !check_fresh(service.checked_at, unix_seconds()) && !service.busy &&
                     !(service.saved_version == service.latest_version && service.restart_required))
                row.sub = tr("Check for updates again before installing.");
            if (service.restart_required)
                row.text += " " + (service.saved_version.empty()
                                       ? std::string(tr("The service’s update is saved. It runs the next time the service starts. Restart the download service to use it now."))
                                       : tr("Version {version} is saved. It runs the next time the service starts. Restart the download service to use it now.",
                                            {{"version", service.saved_version}}));
            row.detail = error_for({Setting::service_check, Setting::service_install, Setting::service_restart});
            if (row.detail.empty() && !service.error.empty())
                row.detail = tr(std::string_view(service.error));
            row.warn = row.warn || !row.detail.empty();
            break;
        }
        case 'u':
        {
            // Both parts at once: each part's own check, where it's allowed.
            const double checked = std::max(state.tv_app.checked_at, state.service.checked_at);
            row.icon = icons::Icon::refresh;
            row.title = app_update_ready() ? tr("Install the update") : tr("Check for updates");
            row.text = app_update_ready() ? tr("Installs version {version}.", {{"version", state.tv_app.latest_version}})
                                          : tr("Looks for a newer TV app.");
            if (checked > 0.0)
                row.sub = tr("Checked {time}", {{"time", format_age(checked, unix_seconds())}});
            row.off = !crossbar_can_check();
            break;
        }
        case 'm':
            row.icon = icons::Icon::eye;
            row.title = tr("Motion");
            row.value = look::prefs().reduced_motion ? tr("Reduced") : tr("Full");
            row.text = tr("Reduced keeps the art still");
            break;
        case 'A':
            row.icon = icons::Icon::layers;
            row.title = tr("Art behind menus");
            row.value = !look::prefs().art_behind ? tr("Plain black") : tr("Blurred game art");
            row.text = tr("The last game you looked at, blurred");
            break;
        case 'L':
            row.icon = icons::Icon::globe;
            row.title = tr("Language");
            row.value = language_options()[static_cast<std::size_t>(language_index())];
            row.text = tr("Choose the language the service uses on this device.");
            break;
        case 'M':
        {
            row.icon = icons::Icon::link;
            row.title = tr("My NAS index address");
            row.value = !nas_url_.empty()          ? nas_url_
                        : state.sources.nas_configured ? std::string(tr("Saved address kept. Select to change it."))
                                                       : std::string("https://nas.example.com/orbit-secret/index.json");
            if (state.sources.nas_configured)
                row.sub = !state.sources.nas_error.empty()
                              ? state.sources.nas_host + ": " + nas_message(state.sources.nas_error)
                              : tr("{host}: {count} games found.",
                                   {{"host", state.sources.nas_host}, {"count", std::to_string(state.sources.nas_count)}});
            else
                row.sub = tr("Enter the https address of the index.json on your NAS.");
            row.off = result.busy && result.setting == Setting::sources;
            break;
        }
        case 'G':
        {
            const bool looking = result.busy && result.setting == Setting::atlas_discover;
            row.icon = icons::Icon::globe;
            row.title = tr("Find Géode on my network");
            row.value = looking ? std::string(tr("Searching\xE2\x80\xA6")) : std::string();
            row.text = tr("Looks for your Géode server on this network and adds it.");
            row.off = looking || state.address.empty() || (result.busy && result.setting == Setting::sources);
            break;
        }
        case 'Y':
            row.icon = icons::Icon::list;
            row.title = tr("Keyboard");
            row.value = ctx_.keyboard_choice == "qwerty" ? "QWERTY" : ctx_.keyboard_choice == "azerty" ? "AZERTY" : std::string(tr("Automatic"));
            row.text = tr("Automatic uses AZERTY when the app is in French.");
            break;
        case 'B':
            row.icon = icons::Icon::palette;
            row.title = tr("Background");
            row.value = look::prefs().geode_glow ? tr("Ambient glow") : tr(appearance::preset(ctx_.appearance).name);
            row.text = tr("Every page, Géode's own included: one of the saved looks, or a slow-moving glow.");
            break;
        case 'T':
        {
            row.icon = icons::Icon::palette;
            row.title = tr("Glow colour");
            const int chosen = std::clamp(look::prefs().geode_glow_theme, 0, 5);
            row.value = tr(kGlowThemeNames[chosen]);
            row.text = tr("The ambient glow's own colours: a cool slate, or one of 5 other tints.");
            break;
        }
        case 'H':
            row.icon = icons::Icon::grid;
            row.title = tr("On-screen controls");
            row.toggle = look::prefs().show_hints ? 1 : 0;
            row.text = tr("The controller button hints, bottom-right on every page.");
            break;
        case 'E':
            row.icon = icons::Icon::globe;
            row.title = tr("The app’s DNS");
            row.value = state.system.own_dns ? tr("Yes") : tr("No");
            row.text = state.system.own_dns ? tr("Sony’s servers use the app’s own encrypted DNS.")
                                            : tr("Sony’s servers use your network’s DNS only.");
            row.off = result.busy && result.setting == Setting::own_dns;
            if (result.setting == Setting::own_dns && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'F':
            row.icon = icons::Icon::grid;
            row.title = tr("PS4 games");
            row.toggle = state.system.ps4_hidden ? 0 : 1;
            row.text = state.system.ps4_hidden ? tr("PS4 games are hidden.") : tr("PS4 games are shown next to PS5 games.");
            row.off = result.busy && result.setting == Setting::ps4;
            if (result.setting == Setting::ps4 && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            break;
        case 'S':
            row.icon = icons::Icon::play;
            row.title = tr("Sounds");
            row.value = ctx_.sounds_on ? tr("Yes") : tr("No");
            row.text = ctx_.sounds_on ? tr("A sound plays when you move and select.") : tr("The app is silent.");
            break;
        case 'Q':
            row.icon = icons::Icon::up;
            row.title = tr("Volume");
            row.value = std::to_string(ctx_.sound_volume) + " %";
            row.text = tr("How loud the menu sounds are.");
            break;
        case 'V':
            row.icon = icons::Icon::info;
            row.title = tr("View diagnostics");
            row.text = tr("The service’s status and recent download events.");
            break;
        case 'D':
            row.icon = icons::Icon::bug;
            row.title = tr("Save diagnostic report");
            row.text = tr("Save a report of the service’s recent activity to a drive, then attach it to your bug report on GitHub. It has no game titles, download links, passwords or tokens.");
            row.sub = state.diagnostics_path.empty() ? std::string()
                                                     : tr("Saved to {path}", {{"path", state.diagnostics_path}});
            row.off = result.busy && result.setting == Setting::diagnostics;
            if (result.setting == Setting::diagnostics && !result.error.empty())
                row.detail = tr(std::string_view(result.error));
            row.warn = !row.detail.empty();
            break;
        case 'w':
            row.icon = icons::Icon::globe;
            row.primary = true;
            row.title = tr("Open browser version");
            row.text = std::string(tr("Auto-start and payload managers are in the browser version.")) +
                       " " +
                       tr("On this PS5, the browser version is the app icon in your Media area. On a phone or computer, pair it under Pair a device.");
            break;
        default:
        {
            // The versions running now.
            const std::string running = app_release_version(ctx_.app_version);
            row.icon = entry.index == 0 ? icons::Icon::tv : icons::Icon::box;
            row.title = entry.index == 0 ? tr("TV app") : tr("Download service");
            const std::string &version = entry.index == 0 ? running : state.system.version;
            row.value = version.empty() ? std::string(tr("Unknown")) : version;
            break;
        }
        }
        if (!row.detail.empty())
            row.warn = true;
    };
    return list;
}

void SettingsScreen::act(Kind kind, int index, Intent &intent, Feedback &feedback)
{
    // Store's activate(), as a control of its own kind.
    Control control{kind, index, 0, {}, true};
    activate(control, intent, feedback);
}

void SettingsScreen::press(const std::string &key, bool off, const InputFrame &input, Intent &intent, Feedback &feedback)
{
    // Cross on a setting's row: toggle it, act, or open its values.
    const Snapshot &state = ctx_.store.state();
    const char kind = key.empty() ? ' ' : key[0];
    const int index = key.size() > 1 ? std::atoi(key.c_str() + 1) : 0;
    const auto menu = [&](int which)
    {
        xb_menu_kind_ = which;
        int at = 0;
        const std::vector<xb::MenuItem> items = crossbar_menu();
        for (int i = 0; i < static_cast<int>(items.size()); ++i)
            if (items[static_cast<std::size_t>(i)].checked)
                at = i;
        xb_menu_.show(at);
        if (cn::atlas())
            scroll_.snap(choice_scroll_for(at, static_cast<int>(items.size()), 0.0f));
        feedback.play(hui::audio::Cue::modal_open);
    };
    if (off)
    {
        refuse(feedback, input);
        return;
    }
    switch (kind)
    {
    case 'o':
        act(Kind::source, index, intent, feedback);
        break;
    case 'a':
        act(Kind::acknowledge, 0, intent, feedback);
        break;
    case 'v':
        act(Kind::save_sources, 0, intent, feedback);
        break;
    case 'd':
        menu(0);
        break;
    case 'R':
        menu(10 + index);
        break;
    case 'l':
        menu(1);
        break;
    case 'C':
        menu(14);
        break;
    case 'n':
        act(Kind::notifications_toggle, 0, intent, feedback);
        break;
    case 'e':
        act(Kind::notification_event, index, intent, feedback);
        break;
    case 'I':
        act(Kind::auto_install_toggle, 0, intent, feedback);
        break;
    case 'P':
        act(Kind::packages_toggle, 0, intent, feedback);
        break;
    case 'N':
        act(Kind::ntfy_open, 0, intent, feedback);
        break;
    case 'U':
        act(Kind::update_all, 0, intent, feedback);
        break;
    case 'c':
        act(Kind::refresh_catalogue, 0, intent, feedback);
        break;
    case 't': // the version: information only
        refuse(feedback, input);
        break;
    case 'r':
        if ((state.have_service_update && state.service.available) || state.restart == Restart::manual ||
            state.restart == Restart::failed)
            menu(3);
        else
            refuse(feedback, input);
        break;
    case 'u':
    {
        // A newer, freshly found app version is installed; otherwise look for one.
        const SettingResult &result = ctx_.store.setting_result();
        if (state.have_tv_app && state.tv_app.available && !state.tv_app.busy && !result.busy && app_update_ready())
        {
            act(Kind::tv_install, 0, intent, feedback);
            break;
        }
        if (state.have_tv_app && state.tv_app.available && !state.tv_app.busy && !result.busy &&
            std::max(wait_for(state.tv_app.retry_at), wait_for(state.tv_app.check_after)) == 0)
            act(Kind::tv_check, 0, intent, feedback);
        if (state.have_service_update && state.service.available && !state.service.busy &&
            std::max(wait_for(state.service.retry_at), wait_for(state.service.check_after)) == 0)
            act(Kind::service_check, 0, intent, feedback);
        break;
    }
    case 'm':
        menu(6);
        break;
    case 'A':
        menu(8);
        break;
    case 'L':
        menu(15);
        break;
    case 'Y':
        menu(16);
        break;
    case 'Q':
        menu(17);
        break;
    case 'B':
        menu(22);
        break;
    case 'T':
        menu(23);
        break;
    case 'H':
        act(Kind::show_hints_toggle, 0, intent, feedback);
        break;
    case 'S':
        menu(20);
        break;
    case 'E':
        menu(21);
        break;
    case 'F':
        act(Kind::ps4_toggle, 0, intent, feedback);
        break;
    case 'M':
        act(Kind::nas_url, 0, intent, feedback);
        break;
    case 'G':
        act(Kind::nas_detect, 0, intent, feedback);
        break;
    case 'w':
        act(Kind::open_browser, 0, intent, feedback);
        break;
    case 'V':
        act(Kind::view_diagnostics, 0, intent, feedback);
        break;
    case 'D':
        act(Kind::save_diagnostics, 0, intent, feedback);
        break;
    default:
        refuse(feedback, input);
        break;
    }
}

void SettingsScreen::open_section(Section section)
{
    section_ = section;
    confirm_restart_ = false;
    error_.clear();
    error_setting_ = Setting::none;
    load_draft();
}

// ---------------------------------------------------------------- Cinema

namespace
{
// A Crossbar row as a Cinema row: the line under the title, or its text.
cn::Row cinema_row(const xb::Row &row)
{
    cn::Row out;
    out.icon = row.icon;
    out.has_icon = row.has_icon;
    out.title = row.title;
    out.sub = !row.sub.empty() ? row.sub : row.text;
    {
        // A description is one short line: keep its first sentence when it runs long.
        const std::size_t stop = out.sub.find(". ");
        if (out.sub.size() > 70 && stop != std::string::npos)
            out.sub.resize(stop + 1);
    }
    if (!row.detail.empty())
        out.sub += (out.sub.empty() ? "" : " ") + row.detail;
    out.value = row.value;
    out.toggle = row.toggle;
    out.check = row.check;
    out.dot = row.dot;
    out.warn = row.warn;
    out.off = row.off;
    out.platforms = row.platforms;
    out.ps5_detail = row.ps5_detail;
    out.ps4_detail = row.ps4_detail;
    return out;
}
} // namespace

Intent SettingsScreen::update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    Intent intent;
    const xb::List rows = rows_of(section_entries());
    cn_row_ = std::clamp(cn_row_, 0, std::max(0, rows.size - 1));
    if (focused && crossbar_band_open())
        band_input(input, intent, feedback);
    else if (focused && xb_menu_.open)
    {
        // A setting's values as cards across the sheet.
        const std::vector<xb::MenuItem> items = crossbar_menu();
        const bool atlas_menu = cn::atlas();
        const int columns = atlas_menu ? 1 : std::min(4, static_cast<int>(items.size()));
        int to = xb_menu_.active;
        if (atlas_menu && input.nav == Direction::left)
        {
            // Géode: the choices are a column on the right; left closes it.
            xb_menu_.open = false;
            feedback.play(hui::audio::Cue::modal_close);
            to = -1;
        }
        else if (atlas_menu && input.nav == Direction::right)
            to = -1;
        else if (input.nav == Direction::left)
            to -= 1;
        else if (input.nav == Direction::right)
            to += 1;
        else if (input.nav == Direction::up)
            to -= columns;
        else if (input.nav == Direction::down)
            to += columns;
        if (input.nav != Direction::none && to == -1 && atlas_menu &&
            (input.nav == Direction::left || input.nav == Direction::right))
        {
            // handled above
        }
        else if (input.nav != Direction::none)
        {
            if (to >= 0 && to < static_cast<int>(items.size()))
            {
                xb_menu_.active = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::back))
        {
            xb_menu_.open = false;
            feedback.play(hui::audio::Cue::modal_close);
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (!items[static_cast<std::size_t>(xb_menu_.active)].enabled)
                refuse(feedback, input);
            else
            {
                xb_menu_.open = false;
                menu_choose(xb_menu_.active, intent, feedback);
            }
        }
        if (atlas_menu)
            scroll_.target = choice_scroll_for(xb_menu_.active, static_cast<int>(items.size()), scroll_.target);
    }
    else if (focused && cn::atlas() && input.is_pressed(Action::page_prev))
    {
        // Géode: L1 always returns to Search (not wherever Settings was opened
        // from); R1 does nothing — Settings is the last of the top tabs.
        intent.kind = Intent::Kind::open_search;
    }
    else if (focused && !cn_rows_)
    {
        // The table of contents: up and down change the section.
        if (input.is_pressed(Action::back) && !cn::atlas())
            intent.kind = Intent::Kind::close;
        else if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int to = static_cast<int>(section_) + (input.nav == Direction::down ? 1 : -1);
            if (to >= 0 && to < static_cast<int>(Section::count))
            {
                open_section(static_cast<Section>(to));
                cn_row_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (input.nav == Direction::up && !cn::atlas())
                intent.kind = Intent::Kind::top_bar;
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm) || input.nav == Direction::right)
        {
            if (rows.size == 0)
                refuse(feedback, input);
            else
            {
                cn_rows_ = true;
                cn_row_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
        }
    }
    else if (focused)
    {
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int to = cn_row_ + (input.nav == Direction::down ? 1 : -1);
            if (to >= 0 && to < rows.size)
            {
                cn_row_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (input.nav == Direction::up && !cn::atlas())
                intent.kind = Intent::Kind::top_bar;
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::back) || input.nav == Direction::left)
        {
            cn_rows_ = false;
            feedback.play(hui::audio::Cue::back);
        }
        else if (input.is_pressed(Action::confirm) && rows.size > 0)
        {
            xb::Row row;
            rows.fill(cn_row_, row);
            press(row.key, row.off, input, intent, feedback);
        }
    }
    // Géode: a setting's choices crossfade with the row list, full width, in the same panel.
    menu_t_ = std::clamp(menu_t_ + (xb_menu_.open ? dt / 0.25f : -dt / 0.45f), 0.0f, 1.0f);
    scroll_.update(dt, 16.0f);
    xb_band_in_.target = crossbar_band_open() ? 1.0f : 0.0f;
    xb_band_in_.update(dt, 16.0f);
    xb_menu_.animate(dt);
    return intent;
}

void SettingsScreen::draw_cinema(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    if (cn::atlas())
    {
        // Vitrine: the same Settings > Appearance > Background as Home/Explorer/Search
        // (frame.backdrop, already set by App::draw_backdrop_look() before this screen
        // drew) — edge to edge, no PlayStation sky, no top line (mark, name, Wi-Fi,
        // clock) either — or the ambient glow effect instead, those screens alike.
        if (look::prefs().geode_glow)
        {
            hui::gfx::apply_rays_theme(frame.backdrop, static_cast<hui::gfx::RaysTheme>(look::prefs().geode_glow_theme));
            frame.backdrop.time = ctx_.clock;
        }
    }
    else
        cn::backdrop(ctx_, list, nullptr, cn::Veil::dark);
    // The table of contents: the current section large, its neighbours brighter.
    const int current = static_cast<int>(section_);
    const bool atlas = cn::atlas();
    float y = 190.0f;
    if (atlas)
    {
        // Géode: the same Discover/Explore/Search/Settings tabs as the other vitrine
        // screens, the sections on the left (the one open, lit) and a fading line.
        // 180px, same left margin as Home/Explorer/Recherche's own kVitrineMargin.
        draw_geode_tabs(list, type, 180.0f, 48.0f + 18.0f, 3);
        for (int i = 0; i < static_cast<int>(Section::count); ++i)
        {
            const bool on = i == current;
            const float top = 140.0f + static_cast<float>(i) * 62.0f;
            // The open section stays on a blue bar with white text, like the game page's buttons.
            if (on)
                list.rounded_rect({180.0f, top + 1.0f, 340.0f, 58.0f}, 0.0f, kVitrineBlue);
            const ui::Color ink = on ? ui::Color::rgb(0xffffff) : ui::Color::rgb(0xffffff, cn_rows_ ? 0.85f : 0.45f);
            const float lw = ui::text_fit(list, type.regular, tr(kChipLabels[i]), 200.0f, top + 40.0f, 36.0f, 270.0f, ink);
            if (on)
                icons::draw(list, icons::Icon::next, 494.0f, top + 30.0f, 28.0f, ink, 2.4f);
            if (static_cast<Section>(i) == Section::updates && update_available())
                list.circle(200.0f + lw + 20.0f, top + 14.0f, 6.0f, ui::Color::rgb(0xf4c542));
        }
        draw_fading_line(list, 536.0f, 140.0f, 740.0f);
    }
    for (int i = 0; !atlas && i < static_cast<int>(Section::count); ++i)
    {
        const std::string title = tr(kTitles[i]);
        const auto &title_font = ui::face(type.cinema, type.semibold, title);
        if (i == current)
        {
            y += 10.0f;
            list.rounded_rect({100.0f, y + 27.0f, 34.0f, 2.0f}, 0.0f, cn::kGold);
            ui::text_fit(list, title_font, title, 152.0f, y + 52.0f * 0.85f, 52.0f, 548.0f, cn::kInk);
            if (!cn_rows_ && !xb_menu_.open)
                list.rounded_rect({152.0f, y + 58.0f, title_font.measure(title, 52.0f), 2.0f}, 0.0f, cn::kInk.with_alpha(0.0f));
            y += 54.6f + 14.0f;
        }
        else
        {
            const float alpha = std::abs(i - current) == 1 ? 0.62f : 0.4f;
            const float w = ui::text(list, title_font, title, 152.0f, y + 52.5f * 0.5f + 30.0f * 0.35f, 30.0f, ui::Color::rgb(0xf7f3ec, alpha));
            if (static_cast<Section>(i) == Section::updates && update_available())
                list.circle(152.0f + w + 12.0f + 5.0f, y + 52.5f * 0.5f - 6.0f, 5.0f, cn::kGold);
            y += 52.5f;
        }
    }
    // The section's panel.
    // Géode: the whole view (list + divider + panel) now spans 180 to 1740 (135 to
    // 1305 ×4/3), the same 1560px-wide, 180px-margined content column as Home/Explorer/
    // Recherche — the list and divider shifted +99 to the new margin, the panel's own
    // width trimmed to keep the same right edge (1740) at the new, narrower total.
    const ui::Rect panel = atlas ? ui::Rect{579.0f, 140.0f, 1161.0f, 820.0f} : ui::Rect{760.0f, 190.0f, 1060.0f, 800.0f};
    if (!atlas)
        cn::glass(list, panel, 30.0f);
    list.push_clip(panel);
    const float x = panel.x + (atlas ? 14.0f : 44.0f), w = panel.w - (atlas ? 28.0f : 88.0f);
    float top = panel.y + (atlas ? 0.0f : 40.0f);
    if (!atlas)
    {
        cn::kick(ctx_, list, x, top, tr(kTitles[current]));
        top += 25.6f;
    }
    {
        // The section's intro, then its rows; a long section follows the focus.
        xb::Row intro;
        rows_of({{'s', current}}).fill(0, intro);
        if (!intro.text.empty() && !atlas)
            top = ui::paragraph(list, type.regular, intro.text, x, top + 12.0f + 16.8f + 7.4f, 21.0f, std::min(940.0f, w), 32.6f, cn::kDim, 3) -
                  16.8f - 7.4f + 32.6f - 12.0f + 12.0f;
        const xb::List rows = rows_of(section_entries());
        std::vector<cn::Row> shown;
        for (int i = 0; i < rows.size; ++i)
        {
            xb::Row row;
            rows.fill(i, row);
            cn::Row out = cinema_row(row);
            // Save sources is a pill once it can save, as the design has it.
            if (row.key[0] == 'v' && !row.off)
                out.button = tr("Save");
            shown.push_back(std::move(out));
        }
        const int focus = cn_rows_ ? cn_row_ : -1;
        if (atlas)
        {
            // Géode: one bar per setting, the open one blue; the value on the right.
            // A setting's choices take over this same list (full width, no side
            // column, no narrowing): a back header, then one bar per choice,
            // crossfaded with the row list as menu_t_ opens or closes.
            const auto smooth = [](float v) { v = std::clamp(v, 0.0f, 1.0f); return v * v * (3.0f - 2.0f * v); };
            const float t = smooth(menu_t_);
            const float rx = panel.x + 54.0f, rw = panel.w - 54.0f, gap = 8.0f;
            if (t < 0.999f)
            {
                std::vector<float> tops, heights;
                float y0 = 140.0f;
                for (const cn::Row &r : shown)
                {
                    const float h = r.platforms ? 96.0f : r.sub.empty() ? 68.0f : 96.0f;
                    tops.push_back(y0);
                    heights.push_back(h);
                    y0 += h + gap;
                }
                float shift = 0.0f;
                if (focus >= 0 && focus < static_cast<int>(shown.size()))
                    shift = std::max(0.0f, tops[static_cast<std::size_t>(focus)] + heights[static_cast<std::size_t>(focus)] - (panel.y + panel.h - 30.0f));
                list.push_opacity(1.0f - t);
                for (int i = 0; i < static_cast<int>(shown.size()); ++i)
                {
                    const cn::Row &r = shown[static_cast<std::size_t>(i)];
                    const bool on = i == focus;
                    const float y = tops[static_cast<std::size_t>(i)] - shift, h = heights[static_cast<std::size_t>(i)];
                    list.push_opacity(r.off ? 0.45f : 1.0f);
                    if (r.platforms)
                    {
                        // PS5/PS4 catalogue counts: two separate buttons, side by side, the
                        // same total width (and gap) as every other row below — never a
                        // second control on the right, so this row is never mistaken for a
                        // toggle or a value. Each button's own content (platform name above,
                        // game/DLC/update counts below) is centred both ways inside it.
                        constexpr float kTileGap = 16.0f;
                        const float tile_w = (rw - kTileGap) * 0.5f;
                        const ui::Color head = on ? ui::Color::rgb(0xffffff) : ui::Color::rgb(0xffffff, 0.85f);
                        const ui::Color dim = on ? ui::Color::rgb(0xffffff, 0.8f) : ui::Color::rgb(0xaab4d6);
                        const auto tile = [&](float tx, const char *label, const std::string &detail)
                        {
                            list.rounded_rect({tx, y, tile_w, h}, 8.0f, on ? kVitrineBlue : ui::Color::rgb(0xffffff, 0.10f));
                            const float cx = tx + tile_w * 0.5f;
                            ui::text(list, type.semibold, tr(label), cx, y + h * 0.5f - 6.0f, 28.0f, head, ui::Align::center);
                            ui::text_fit(list, type.regular, detail, cx, y + h * 0.5f + 26.0f, 20.0f,
                                         tile_w - 48.0f, dim, ui::Align::center);
                        };
                        tile(rx, "PS5", r.ps5_detail);
                        tile(rx + tile_w + kTileGap, "PS4", r.ps4_detail);
                        list.pop_opacity();
                        continue;
                    }
                    list.rounded_rect({rx, y, rw, h}, 8.0f,
                                      on ? kVitrineBlue : ui::Color::rgb(0xffffff, 0.10f));
                    const ui::Color ink = on ? ui::Color::rgb(0xffffff)
                                             : r.warn ? ui::Color::rgb(0xe8c27a) : ui::Color::rgb(0xffffff, 0.85f);
                    float control = 0.0f; // the room the right side takes
                    if (r.toggle >= 0)
                        control = 58.0f;
                    else if (r.check >= 0)
                        control = 32.0f;
                    else if (!r.button.empty())
                        control = type.regular.measure(r.button, 24.0f) + 56.0f;
                    else if (!r.value.empty())
                        control = std::min(520.0f, type.light.measure(r.value, 28.0f)) + (on ? 40.0f : 0.0f);
                    const float tw = rw - 64.0f - (control > 0.0f ? control + 24.0f : 0.0f);
                    const float mid = y + h * 0.5f;
                    if (r.sub.empty())
                        ui::text_fit(list, type.regular, r.title, rx + 32.0f, mid + 30.0f * 0.35f, 30.0f, tw, ink);
                    else
                    {
                        ui::text_fit(list, type.regular, r.title, rx + 32.0f, y + 40.0f, 30.0f, tw, ink);
                        ui::text_fit(list, type.regular, r.sub, rx + 32.0f, y + 74.0f, 20.0f, tw, ink.with_alpha(on ? 0.8f : 0.55f));
                    }
                    const float right = rx + rw - 32.0f;
                    if (r.toggle >= 0)
                    {
                        const float cx = rx + rw - 32.0f - 58.0f;
                        list.rounded_rect({cx, mid - 16.0f, 58.0f, 32.0f}, 16.0f, r.toggle > 0 ? ui::Color::rgb(0x065baa) : ui::Color::rgb(0xffffff, 0.24f));
                        list.circle(cx + (r.toggle > 0 ? 42.0f : 16.0f), mid, 13.0f, ui::Color::rgb(0xffffff));
                    }
                    else if (r.check >= 0)
                    {
                        const ui::Rect box{rx + rw - 64.0f, mid - 16.0f, 32.0f, 32.0f};
                        if (r.check > 0)
                        {
                            list.rounded_rect(box, 8.0f, ui::Color::rgb(0xffffff));
                            icons::draw(list, icons::Icon::check, box.cx(), box.cy(), 20.0f, kVitrineBlue, 3.0f);
                        }
                        else
                            list.bordered_rect(box, 8.0f, ui::Color{0, 0, 0, 0}, 2.0f, ink);
                    }
                    else if (!r.button.empty())
                    {
                        const float bw = control;
                        list.rounded_rect({rx + rw - 32.0f - bw, mid - 24.0f, bw, 48.0f}, 24.0f, on ? ui::Color::rgb(0xffffff) : ui::Color::rgb(0xffffff, 0.16f));
                        ui::text(list, type.medium, r.button, rx + rw - 32.0f - bw * 0.5f, mid + 24.0f * 0.35f, 24.0f,
                                 on ? ui::Color::rgb(0x101223) : ui::Color::rgb(0xffffff), ui::Align::center);
                    }
                    else if (!r.value.empty())
                    {
                        ui::text_fit(list, type.light, r.value, right, mid + 28.0f * 0.35f, 28.0f, 520.0f, ink, ui::Align::right);
                        if (r.dot)
                            list.circle(right - std::min(520.0f, type.light.measure(r.value, 28.0f)) - 18.0f, mid, 6.0f, ui::Color::rgb(0xf4c542));
                    }
                    list.pop_opacity();
                }
                list.pop_opacity();
            }
            if (t > 0.001f)
            {
                // The setting's choices, full width in the same panel: a small
                // back header naming the section, then one bar per choice.
                list.push_opacity(t);
                icons::draw(list, icons::Icon::back, rx + 9.0f, 140.0f + 18.0f, 18.0f, ui::Color::rgb(0xffffff, 0.64f), 2.4f);
                ui::text_fit(list, type.regular, tr(kChipLabels[current]), rx + 30.0f, 140.0f + 25.0f, 19.0f, 300.0f, ui::Color::rgb(0xffffff, 0.64f));
                const std::vector<xb::MenuItem> items = crossbar_menu();
                const float bh = 68.0f;
                const float list_top = kChoiceListTop;
                // A long list (Background's 15 presets) scrolls, following the focus
                // (scroll_, kept in view by update_cinema's choice_scroll_for call):
                // clipped to the panel so rows above/below the visible band don't show.
                list.push_clip({rx, list_top, rw, kChoiceListBottom - list_top});
                for (int i = 0; i < static_cast<int>(items.size()); ++i)
                {
                    const xb::MenuItem &item = items[static_cast<std::size_t>(i)];
                    const bool on = i == xb_menu_.active;
                    const float y = list_top + static_cast<float>(i) * (bh + gap) - scroll_.value;
                    if (y + bh < list_top)
                        continue;
                    if (y > kChoiceListBottom)
                        break;
                    list.push_opacity(item.enabled ? 1.0f : 0.45f);
                    list.rounded_rect({rx, y, rw, bh}, 8.0f, on ? kVitrineBlue : ui::Color::rgb(0xffffff, 0.10f));
                    const ui::Color ink = ui::Color::rgb(0xffffff, on ? 1.0f : 0.85f);
                    ui::text_fit(list, type.regular, item.label, rx + 32.0f, y + bh * 0.5f + 30.0f * 0.35f, 30.0f, rw - 120.0f, ink);
                    if (item.checked)
                        icons::draw(list, icons::Icon::check, rx + rw - 32.0f - 11.0f, y + bh * 0.5f, 26.0f,
                                   on ? ui::Color::rgb(0xffffff) : ui::Color::rgb(0xf4c542), 3.0f);
                    list.pop_opacity();
                }
                list.pop_clip();
                list.pop_opacity();
            }
        }
        else
        {
        float shift = 0.0f;
        if (focus >= 0)
        {
            // Measure the rows above the focus and the focused one.
            const std::vector<cn::Row> before(shown.begin(), shown.begin() + focus + 1);
            const float bottom = cn::draw_rows(ctx_, nullptr, x, top + 16.0f, w, before, -1, false);
            shift = std::max(0.0f, bottom - (panel.y + panel.h - 30.0f));
        }
        cn::draw_rows(ctx_, &list, x, top + 16.0f - shift, w, shown, focus, false);
        }
        list.pop_clip();
    }
    // A setting's values: a sheet of cards; the interface's, with that interface behind.
    if (!atlas && xb_menu_.in.value > 0.01f)
    {
        hui::gfx::DrawList &over = frame.overlay;
        over.push_opacity(xb_menu_.in.value);
        xb::MenuFoot foot;
        const std::vector<xb::MenuItem> items = crossbar_menu(&foot);
        std::string kicker = crossbar_menu_title();
        for (const auto &[label, value] : foot.figures)
            kicker += " \xC2\xB7 " + label + " " + value;
        std::vector<cn::Card> cards;
        for (int i = 0; i < static_cast<int>(items.size()); ++i)
        {
            const xb::MenuItem &item = items[static_cast<std::size_t>(i)];
            cn::Card card;
            card.title = item.label;
            card.sub = !item.sub.empty() ? item.sub : item.value;
            card.chosen = item.checked;
            card.focus = i == xb_menu_.active;
            card.enabled = item.enabled;
            card.big = xb_menu_kind_ == 1 || (xb_menu_kind_ >= 10 && xb_menu_kind_ <= 14); // numbers
            cards.push_back(std::move(card));
        }
        const int columns = std::min(4, static_cast<int>(cards.size()));
        const float h = cn::draw_cards(ctx_, nullptr, 100.0f, 0.0f, 1720.0f, cards, columns) + 56.0f * 2.0f + 25.6f + 18.0f +
                        (foot.note.empty() ? 0.0f : 20.0f + 28.8f);
        const float sheet_top = cn::draw_sheet(over, std::max(360.0f, h)) + 56.0f;
        cn::kick(ctx_, over, 100.0f, sheet_top, kicker);
        const float end = cn::draw_cards(ctx_, &over, 100.0f, sheet_top + 25.6f + 18.0f, 1720.0f, cards, columns);
        if (!foot.note.empty())
            ui::text_fit(over, type.regular, foot.note, 100.0f, end + 20.0f + 18.0f, 18.0f, 1720.0f, cn::kFaint);
        over.pop_opacity();
    }
    // Restarting and the confirmations, as title cards.
    if (xb_band_in_.value > 0.01f)
    {
        const xb::Band band = crossbar_band();
        cn::Title question;
        question.title = band.title;
        question.body = band.body;
        question.spin = band.busy;
        for (int i = 0; i < static_cast<int>(band.buttons.size()); ++i)
        {
            cn::Button b;
            b.label = band.buttons[static_cast<std::size_t>(i)];
            b.primary = i == 0;
            b.focus = i == xb_band_;
            question.buttons.push_back(std::move(b));
        }
        cn::draw_title(ctx_, frame.overlay, question, xb_band_in_.value);
    }
}

std::vector<hui::ui::Hint> SettingsScreen::cinema_hints() const
{
    if (crossbar_band_open())
        return crossbar_band().buttons.empty()
                   ? std::vector<hui::ui::Hint>{}
                   : std::vector<hui::ui::Hint>{{hui::ui::Button::cross, tr("Select")}, {hui::ui::Button::circle, tr("Back")}};
    if (xb_menu_.open)
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Back")}};
    if (!cn_rows_)
        return {{hui::ui::Button::cross, tr("Select")}, {hui::ui::Button::circle, tr("Back")}};
    const xb::List rows = rows_of(section_entries());
    xb::Row row;
    if (rows.size > 0)
        rows.fill(std::clamp(cn_row_, 0, rows.size - 1), row);
    std::vector<hui::ui::Hint> hints;
    const char kind = row.key.empty() ? ' ' : row.key[0];
    if (row.toggle >= 0)
        hints.push_back({hui::ui::Button::cross, row.toggle > 0 ? tr("Turn off") : tr("Turn on")});
    else if (kind == 'd' || kind == 'l' || kind == 'C' || kind == 'i' || kind == 'b' || kind == 'm' || kind == 'L' || kind == 'B' || kind == 'Y' || kind == 'Q' || kind == 'M')
        hints.push_back({hui::ui::Button::cross, tr("Change")});
    else if (kind == 'r' || kind == 'w' || kind == 'G' || kind == 'N' || kind == 'V')
        hints.push_back({hui::ui::Button::cross, tr("Open")});
    else if (kind == 'u' && !row.off)
        hints.push_back({hui::ui::Button::cross, row.title == tr("Install the update") ? tr("Install") : tr("Refresh")});
    else if (kind == 'c' && !row.off)
        hints.push_back({hui::ui::Button::cross, tr("Refresh")});
    else if (kind == 'U' && !row.off)
        hints.push_back({hui::ui::Button::cross, tr("Update the service")});
    else if (kind == 'D' && !row.off)
        hints.push_back({hui::ui::Button::cross, tr("Save")});
    else if (kind == 'a' || (kind == 'v' && !row.off))
        hints.push_back({hui::ui::Button::cross, tr("Select")});
    hints.push_back({hui::ui::Button::circle, tr("Back")});
    return hints;
}

// ---------------------------------------------------------------- Panorama

bool SettingsScreen::page(int)
{
    return false;
}

std::string SettingsScreen::crossbar_value(Section section) const
{
    // What each section is set to, as the browser's Settings list shows it.
    const Snapshot &state = ctx_.store.state();
    switch (section)
    {
    case Section::catalogue:
        return state.have_catalogue_status ? tr("Catalogue {revision}", {{"revision", std::to_string(state.catalogue.revision)}})
                                           : std::string();
    case Section::updates:
        return update_available() ? std::string(tr("Update available")) : state.system.version;
    default:
        return {};
    }
}

// True when the newest release found a moment ago is newer than this app and not yet installed.
bool SettingsScreen::app_update_ready() const
{
    const TvAppStatus &tv = ctx_.store.state().tv_app;
    const std::string running = app_release_version(ctx_.app_version);
    return !tv.latest_version.empty() && !running.empty() && check_fresh(tv.checked_at, unix_seconds()) &&
           starter::compare_versions(tv.latest_version, running) > 0 && tv.installed != "orbit" && tv.phase != "installing";
}

bool SettingsScreen::crossbar_can_check() const
{
    const Snapshot &state = ctx_.store.state();
    const SettingResult &result = ctx_.store.setting_result();
    const TvAppStatus &tv = state.tv_app;
    const ServiceUpdate &service = state.service;
    const bool tv_can = state.have_tv_app && tv.available && !tv.busy && !result.busy &&
                        std::max(wait_for(tv.retry_at), wait_for(tv.check_after)) == 0;
    const bool service_can = state.have_service_update && service.available && !service.busy && !result.busy &&
                             std::max(wait_for(service.retry_at), wait_for(service.check_after)) == 0;
    return tv_can || service_can ||
           (state.have_tv_app && tv.available && !tv.busy && !result.busy && app_update_ready());
}

std::vector<xb::MenuItem> SettingsScreen::crossbar_menu(xb::MenuFoot *foot) const
{
    // A setting's values, or a part's update actions.
    const Snapshot &state = ctx_.store.state();
    const SettingResult &result = ctx_.store.setting_result();
    const look::Prefs &prefs = look::prefs();
    std::vector<xb::MenuItem> items;
    xb::MenuFoot unused;
    xb::MenuFoot &note = foot != nullptr ? *foot : unused;
    switch (xb_menu_kind_)
    {
    case 0:
        items.push_back(xb::choice(tr("Choose automatically"), state.system.preferred_storage.empty(),
                                   tr("The first USB or external drive, otherwise internal storage"), !result.busy));
        for (const Drive &drive : state.drives)
            items.push_back(xb::choice(i18n::place(drive.label), drive.id == state.system.preferred_storage,
                                       tr("{size} free", {{"size", format_bytes(drive.free_bytes)}}) + " \xC2\xB7 " +
                                           (drive.pending_bytes > 0.0
                                                ? tr("{size} after queued downloads",
                                                     {{"size", format_bytes(std::max(0.0, drive.projected_free_bytes))}})
                                                : tr("of {size}", {{"size", format_bytes(drive.total_bytes)}})),
                                       !result.busy));
        note.note = tr("Downloads save inside the drive\xE2\x80\x99s homebrew folder.");
        break;
    case 1:
        for (int n = 1; n <= 8; ++n)
            items.push_back(xb::choice(trn(n, "{count} game", "{count} games"), n == state.system.concurrent_downloads, {},
                                       !result.busy));
        note.note = tr("Choose 1–8 games. One by default. Lowering the limit lets current downloads finish.");
        break;
    case 2:
    {
        const TvAppStatus &tv = state.tv_app;
        const std::string running = app_release_version(ctx_.app_version);
        const bool newer = !tv.latest_version.empty() && !running.empty() &&
                           starter::compare_versions(tv.latest_version, running) > 0;
        const bool waiting = tv.installed == "orbit" && !tv.installed_version.empty() && !running.empty() &&
                             starter::compare_versions(tv.installed_version, running) > 0;
        const int wait = wait_for(tv.retry_at);
        const int check_wait = std::max(wait, wait_for(tv.check_after));
        const bool disabled = (result.busy && (result.setting == Setting::tv_check || result.setting == Setting::tv_install)) || tv.busy;
        if (newer && !waiting)
        {
            const bool installing = tv.busy && tv.phase != "checking";
            xb::MenuItem install = xb::action(icons::Icon::update,
                                              installing                 ? tr("Installing\xE2\x80\xA6")
                                              : tv.installed == "orbit" ? tr("Update TV app")
                                                                        : tr("Install on this PS5"),
                                              !disabled && wait == 0 && check_fresh(tv.checked_at, unix_seconds()));
            install.value = tv.latest_version + " \xC2\xB7 " + format_bytes(tv.size);
            items.push_back(install);
        }
        items.push_back(xb::action(icons::Icon::refresh,
                                   tv.phase == "checking" ? tr("Checking\xE2\x80\xA6")
                                   : check_wait > 0       ? tr("Check again in {seconds} s", {{"seconds", std::to_string(check_wait)}})
                                                          : tr("Check for updates"),
                                   !disabled && check_wait == 0));
        note.figures.push_back({tr("This app"), running.empty() ? std::string(tr("Unknown")) : running});
        if (waiting)
            note.figures.push_back({tr("Installed, opens next time"), tv.installed_version});
        if (!tv.latest_version.empty())
            note.figures.push_back({tr("Latest release"), tv.latest_version + " \xC2\xB7 " + format_bytes(tv.size)});
        break;
    }
    case 3:
    {
        const ServiceUpdate &service = state.service;
        const std::string &running = !service.running_version.empty() ? service.running_version : state.system.version;
        const int wait = wait_for(service.retry_at);
        const int check_wait = std::max(wait, wait_for(service.check_after));
        const bool disabled = (result.busy && (result.setting == Setting::service_check || result.setting == Setting::service_install ||
                                               result.setting == Setting::service_restart)) ||
                              service.busy;
        const bool saved_latest = !service.latest_version.empty() && service.saved_version == service.latest_version &&
                                  service.restart_required;
        if (state.restart == Restart::manual || state.restart == Restart::failed)
        {
            if (ctx_.store.can_start())
                items.push_back(xb::action(icons::Icon::power, tr("Try again")));
        }
        else
        {
            if (!service.latest_version.empty() && !saved_latest &&
                starter::compare_versions(service.latest_version, running) >= 0)
            {
                const bool installing = service.phase == "downloading" || service.phase == "saving";
                xb::MenuItem install = xb::action(icons::Icon::update,
                                                  installing                                  ? tr("Installing\xE2\x80\xA6")
                                                  : service.latest_version == running ? tr("Reinstall release")
                                                                                              : tr("Install update"),
                                                  !disabled && wait == 0 && check_fresh(service.checked_at, unix_seconds()));
                install.value = service.latest_version;
                items.push_back(install);
            }
            items.push_back(xb::action(icons::Icon::power, tr("Restart download service"), !disabled));
            items.push_back(xb::action(icons::Icon::refresh,
                                       service.phase == "checking" ? tr("Checking\xE2\x80\xA6")
                                       : check_wait > 0            ? tr("Check again in {seconds} s", {{"seconds", std::to_string(check_wait)}})
                                                                   : tr("Check for updates"),
                                       !disabled && check_wait == 0));
        }
        note.figures.push_back({tr("Running"), running.empty() ? std::string(tr("Unknown")) : running});
        if (!service.saved_version.empty() && service.saved_version != running)
            note.figures.push_back({tr("Starts next time"), service.saved_version});
        if (!service.latest_version.empty())
            note.figures.push_back({tr("Latest release"), service.latest_version});
        break;
    }
    case 8:
    {
        items.push_back(xb::choice(tr("Blurred game art"), prefs.art_behind));
        items.push_back(xb::choice(tr("Plain black"), !prefs.art_behind));
        break;
    }
    case 15:
    {
        const std::vector<std::string> options = language_options();
        const int chosen = language_index();
        for (int i = 0; i < static_cast<int>(options.size()); ++i)
            items.push_back(xb::choice(options[static_cast<std::size_t>(i)], i == chosen));
        break;
    }
    case 16:
    {
        const int chosen = ctx_.keyboard_choice == "qwerty" ? 1 : ctx_.keyboard_choice == "azerty" ? 2 : 0;
        items.push_back(xb::choice(tr("Automatic"), chosen == 0));
        items.push_back(xb::choice("QWERTY", chosen == 1));
        items.push_back(xb::choice("AZERTY", chosen == 2));
        note.note = tr("The on-screen keyboard\xE2\x80\x99s letters. Automatic uses AZERTY when the app is in French.");
        break;
    }
    case 22:
    {
        // Every saved background preset, then Ambient glow (not a preset — Géode's own
        // moving glow effect, coloured by "Glow colour" below) as one more choice after them.
        const bool glow = look::prefs().geode_glow;
        for (std::size_t i = 0; i < appearance::count(); ++i)
            items.push_back(xb::choice(tr(appearance::preset(i).name), !glow && i == ctx_.appearance));
        items.push_back(xb::choice(tr("Ambient glow"), glow));
        note.note = tr("Every page, Géode's own included: one of the saved looks, or a slow-moving glow.");
        break;
    }
    case 23:
    {
        const int chosen = std::clamp(look::prefs().geode_glow_theme, 0, 5);
        for (int i = 0; i < 6; ++i)
            items.push_back(xb::choice(tr(kGlowThemeNames[i]), i == chosen));
        note.note = tr("The ambient glow's own colours.");
        break;
    }
    case 19:
        items.push_back(xb::choice(tr("Yes"), state.system.ps4_hidden == false, {}, !result.busy));
        items.push_back(xb::choice(tr("No"), state.system.ps4_hidden, {}, !result.busy));
        break;
    case 20:
        items.push_back(xb::choice(tr("Yes"), ctx_.sounds_on));
        items.push_back(xb::choice(tr("No"), !ctx_.sounds_on));
        break;
    case 21:
        items.push_back(xb::choice(tr("Yes"), state.system.own_dns, {}, !result.busy));
        items.push_back(xb::choice(tr("No"), !state.system.own_dns, {}, !result.busy));
        break;
    case 17:
        for (int value = 0; value <= 100; value += 10)
            items.push_back(xb::choice(std::to_string(value), value == (ctx_.sound_volume + 5) / 10 * 10));
        break;
    case 14:
        for (int value : connection_choices(state.system.download_connections))
            items.push_back(xb::choice(std::to_string(value), value == state.system.download_connections, {}, !result.busy));
        note.note = tr(connections_help);
        break;
    case 10: case 11: case 12: case 13:
    {
        const int index = xb_menu_kind_ - 10;
        for (int value : download_choices(index, state.system.download_recovery[index]))
            items.push_back(xb::choice(std::to_string(value), value == state.system.download_recovery[index], {}, !result.busy));
        note.note = tr(index < 2 ? download_recovery_help : download_speed_help);
        break;
    }
    default:
        items.push_back(xb::choice(tr("Full"), !prefs.reduced_motion));
        items.push_back(xb::choice(tr("Reduced"), prefs.reduced_motion));
        break;
    }
    return items;
}

std::string SettingsScreen::crossbar_menu_title() const
{
    static const char *const kMenus[] = {/* i18n */ "Default drive", /* i18n */ "Simultaneous downloads", /* i18n */ "Version",
                                         /* i18n */ "Download service", "", "",
                                         /* i18n */ "Motion", ""};
    if (xb_menu_kind_ >= 10 && xb_menu_kind_ <= 13) return tr(download_settings[xb_menu_kind_ - 10].label);
    if (xb_menu_kind_ == 14)
        return tr("Connections per download");
    if (xb_menu_kind_ == 15)
        return tr("Language");
    if (xb_menu_kind_ == 16)
        return tr("Keyboard");
    if (xb_menu_kind_ == 17)
        return tr("Volume");
    if (xb_menu_kind_ == 22)
        return tr("Background");
    if (xb_menu_kind_ == 23)
        return tr("Glow colour");
    if (xb_menu_kind_ == 8)
        return tr("Art behind menus");
    if (xb_menu_kind_ == 19)
        return tr("PS4 games");
    if (xb_menu_kind_ == 20)
        return tr("Sounds");
    if (xb_menu_kind_ == 21)
        return tr("The app’s DNS");
    return tr(kMenus[std::clamp(xb_menu_kind_, 0, 7)]);
}

xb::Band SettingsScreen::crossbar_band() const
{
    // Restarting, and the two confirmations Updates asks for.
    const Snapshot &state = ctx_.store.state();
    xb::Band band;
    if (state.restart == Restart::stopping || state.restart == Restart::starting)
    {
        band.busy = true;
        band.title = state.restart == Restart::stopping ? tr("Stopping the download service\xE2\x80\xA6")
                                                        : tr("Starting the download service\xE2\x80\xA6");
        band.body = tr("Downloads are paused. This takes a few seconds.");
    }
    else if (confirm_restart_)
    {
        band.title = tr("Restart the download service?");
        band.body = ctx_.store.state().service.self_restart
                        ? tr("Active downloads pause and continue once the service is back.")
                        : tr("Active downloads pause. This app stops the service and starts it again, then you can resume your downloads from Downloads.");
        band.buttons = {tr("Restart now"), tr("Not now")};
    }
    band.focus = xb_band_;
    return band;
}

bool SettingsScreen::crossbar_band_open() const
{
    const Restart restart = ctx_.store.state().restart;
    return restart == Restart::stopping || restart == Restart::starting || confirm_restart_;
}

void SettingsScreen::band_input(const InputFrame &input, Intent &intent, Feedback &feedback)
{
    // Restarting has no buttons; the two confirmations have two each.
    const int count = static_cast<int>(crossbar_band().buttons.size());
    if (input.nav == Direction::left || input.nav == Direction::right)
    {
        const int to = xb_band_ + (input.nav == Direction::right ? 1 : -1);
        if (to >= 0 && to < count)
        {
            xb_band_ = to;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (count > 0 && (input.is_pressed(Action::back) || (input.is_pressed(Action::confirm) && xb_band_ == 1)))
    {
        act(Kind::restart_cancel, 0, intent, feedback);
        feedback.play(hui::audio::Cue::modal_close);
    }
    else if (count > 0 && input.is_pressed(Action::confirm))
        act(Kind::restart_confirm, 0, intent, feedback);
    else if (input.is_pressed(Action::back) || input.is_pressed(Action::confirm))
        refuse(feedback, input);
}

void SettingsScreen::menu_choose(int chosen, Intent &intent, Feedback &feedback)
{
    // A value from a setting's menu (or sheet).
    const Snapshot &state = ctx_.store.state();
    switch (xb_menu_kind_)
    {
    case 0:
        act(Kind::drive, chosen, intent, feedback);
        break;
    case 1:
        if (chosen + 1 != state.system.concurrent_downloads && !ctx_.store.setting_result().busy)
            ctx_.store.set_download_limit(chosen + 1);
        break;
    case 2:
    {
        // The install (when offered) comes first, then the check.
        const std::vector<xb::MenuItem> items = crossbar_menu();
        if (chosen == static_cast<int>(items.size()) - 1)
            act(Kind::tv_check, 0, intent, feedback);
        else
            act(Kind::tv_install, 0, intent, feedback);
        break;
    }
    case 3:
    {
        const std::vector<xb::MenuItem> items = crossbar_menu();
        const std::string &label = items[static_cast<std::size_t>(chosen)].label;
        if (label == tr("Try again"))
            act(Kind::restart_retry, 0, intent, feedback);
        else if (label == tr("Restart download service"))
        {
            act(Kind::service_restart, 0, intent, feedback);
            xb_band_ = 1; // Not now, as Store focuses it
        }
        else if (chosen == static_cast<int>(items.size()) - 1)
            act(Kind::service_check, 0, intent, feedback);
        else
            act(Kind::service_install, 0, intent, feedback);
        break;
    }
    case 8:
        act(Kind::art_behind, chosen, intent, feedback);
        break;
    case 15:
        act(Kind::language, chosen, intent, feedback);
        break;
    case 16:
        act(Kind::keyboard, chosen, intent, feedback);
        break;
    case 22:
        act(Kind::geode_bg, chosen, intent, feedback);
        break;
    case 23:
        act(Kind::geode_glow_theme, chosen, intent, feedback);
        break;
    case 19: // Yes: PS4 games shown
        if (!ctx_.store.setting_result().busy && (chosen == 1) != state.system.ps4_hidden)
            act(Kind::ps4_toggle, 0, intent, feedback);
        break;
    case 20:
        if ((chosen == 0) != ctx_.sounds_on)
            act(Kind::sounds_toggle, 0, intent, feedback);
        break;
    case 21:
        if (!ctx_.store.setting_result().busy && (chosen == 0) != state.system.own_dns)
            act(Kind::own_dns_toggle, 0, intent, feedback);
        break;
    case 17:
        if (chosen >= 0 && chosen <= 10 && chosen * 10 != ctx_.sound_volume)
        {
            ctx_.sound_volume = chosen * 10;
            ctx_.store.set_sound_volume(ctx_.sound_volume);
            feedback.play(hui::audio::Cue::slider); // the new level, heard at once
        }
        break;
    case 14:
    {
        const auto choices = connection_choices(state.system.download_connections);
        if (!ctx_.store.setting_result().busy && chosen >= 0 && chosen < static_cast<int>(choices.size()) &&
            choices[static_cast<std::size_t>(chosen)] != state.system.download_connections)
            ctx_.store.set_download_connections(choices[static_cast<std::size_t>(chosen)]);
        break;
    }
    case 10: case 11: case 12: case 13:
    {
        int index = xb_menu_kind_ - 10;
        const auto choices = download_choices(index, state.system.download_recovery[index]);
        if (!ctx_.store.setting_result().busy && chosen >= 0 && chosen < static_cast<int>(choices.size()))
            ctx_.store.set_download_recovery(index, choices[chosen]);
        break;
    }
    default:
        act(Kind::motion, chosen, intent, feedback);
        break;
    }
}

} // namespace orbit
