// Orbit Store TV app - The app: top bar, tabs, the game page, status and dialogs.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/appearance.hpp"
#include "orbit/mark.hpp"
#include "orbit/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/look.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace orbit
{

namespace
{

// Left to right in the top bar.
constexpr int kOrder[] = {tab::discover, tab::browse, tab::apps, tab::addons, tab::updates};
constexpr int kTabCount = tab::count;
constexpr int kSearchItem = kTabCount;
constexpr int kSettingsItem = kTabCount + 1;
constexpr int kTopItems = kTabCount + 2; // the tabs, search, settings
// How long the opening screen shows before "Orbit isn't running".
constexpr float kOpeningGrace = 2.5f;

// Updates shows only while an installed game has an update waiting, and DLC only while the NAS has a
// DLC an installed game lacks; each goes away again once they are all done.
bool tab_hidden(const Snapshot &state, int index)
{
    // Apps come from the NAS folders: no tab until the catalogue has some.
    if (index == tab::apps)
        return state.have_catalog && std::none_of(state.games.begin(), state.games.end(),
                                                  [](const Game &g) { return game_category(g) == Category::apps; });
    if (index == tab::dlc)
        return true; // the NAS DLC are add-ons now: no tab of their own
    // The console keeps the list of what it downloads and the games it has: no screens of ours.
    if (index == tab::library || index == tab::downloads)
        return true;
    if (index == tab::updates)
        return state.game_updates <= 0;
    return false;
}

bool starting_now(const Snapshot &state)
{
    return state.starting == Starting::starting || state.starting == Starting::waiting;
}

} // namespace

App::App(Context &context)
    : ctx_(context), discover_(context), browse_(context), addons_(context, true), apps_(context, false, true), dlc_(context, true), updates_(context),
      game_(context), settings_(context)
{
    ctx_.appearance = appearance::load();
    top_focus_.resize(kTopItems);
    backdrop_in_.snap(1.0f);
}

Screen &App::screen()
{
    switch (tab_)
    {
    case tab::apps:
        return apps_;
    case tab::dlc:
        return dlc_;
    case tab::updates:
        return updates_;
    case tab::discover:
        return discover_;
    case tab::addons:
        return addons_;
    default:
        return browse_;
    }
}

const Screen &App::screen() const
{
    return const_cast<App *>(this)->screen();
}

bool App::content_blocked() const
{
    // Library and Downloads don't depend on the download sources or the catalogue.
    if (tab_ == tab::downloads || tab_ == tab::library || tab_ == tab::dlc || tab_ == tab::updates)
        return false;
    const Snapshot &state = ctx_.store.state();
    return state.setup_needed() || (state.have_catalog && state.games.empty());
}

void App::open_game_updates(int view)
{
    show_tab(view == 2 ? tab::dlc : tab::updates);
}

std::vector<int> App::top_items() const
{
    const Snapshot &state = ctx_.store.state();
    std::vector<int> items;
    for (const int i : kOrder)
        if (!tab_hidden(state, i))
            items.push_back(i);
    items.push_back(kSearchItem);
    items.push_back(kSettingsItem);
    return items;
}

void App::show_tab(int tab)
{
    if (tab == tab::library || tab == tab::downloads)
        tab = tab::discover;
    search_open_ = false;
    tab_ = std::clamp(tab, 0, kTabCount - 1);
    game_open_ = false;
    if (settings_open_)
        settings_.close();
    settings_open_ = false;
    area_ = Area::content;
    screen().focus();
}

void App::open_game(const std::string &game_id)
{
    game_.open(game_id);
    game_.set_section(section());
    game_open_ = true;
    game_in_.snap(0.0f);
}

void App::open_settings(SettingsScreen::Section section, bool content)
{
    area_ = Area::content;
    settings_open_ = true;
    game_open_ = false;
    settings_.open(section, content);
}

bool App::update_badge() const
{
    const Snapshot &state = ctx_.store.state();
    const std::string running = app_release_version(ctx_.app_version);
    const bool tv = state.have_tv_app && !state.tv_app.latest_version.empty() && !running.empty() &&
                    starter::compare_versions(state.tv_app.latest_version, running) > 0;
    return tv || (state.have_service_update && state.service.update_available);
}

void App::show_toast(std::string text, float seconds, bool update)
{
    toast_ = std::move(text);
    toast_time_ = seconds;
    toast_length_ = seconds;
    toast_update_ = update;
    toast_favourite_ = false;
}

void App::handle_intent(const Intent &intent, Feedback &feedback)
{
    switch (intent.kind)
    {
    case Intent::Kind::open_updates:
        show_tab(intent.tab == 2 ? tab::dlc : tab::updates);
        break;
    case Intent::Kind::top_bar:
        area_ = Area::top;
        gear_focus_ = false;
        top_index_ = tab_;
        feedback.play(hui::audio::Cue::focus);
        break;
    case Intent::Kind::open_addons:
        addons_.for_base(intent.id);
        show_tab(tab::addons);
        break;
    case Intent::Kind::open_game:
        if (tab_ == tab::addons && addons_.open_group(intent.id))
            break;
        open_game(intent.id);
        if (intent.detail == "about")
            game_.show_about();
        feedback.play(hui::audio::Cue::open, 1.0f, 0.0f, 0.7f);
        break;
    case Intent::Kind::close:
        if (settings_open_)
        {
            settings_open_ = false;
            settings_.close();
            show_section(before_settings_ == section::settings ? section::discover : before_settings_);
            break;
        }
        game_open_ = false;
        if (tab_ == tab::discover)
            discover_.return_to(game_.game_id());
        else if (tab_ == tab::browse)
            browse_.return_to(game_.game_id());
        else if (tab_ == tab::addons) addons_.return_to(game_.game_id());
        else if (tab_ == tab::apps) apps_.return_to(game_.game_id());
        break;
    case Intent::Kind::show_job:
        break; // the console shows its own download: stay where the person is
    case Intent::Kind::show_tab:
        show_tab(intent.tab);
        feedback.play(hui::audio::Cue::tab);
        break;
    case Intent::Kind::show_library:
        break; // no Library of ours any more
    case Intent::Kind::open_settings:
        show_section(section::settings);
        feedback.play(hui::audio::Cue::modal_open);
        break;
    default:
        break;
    }
    if (!intent.toast.empty())
    {
        show_toast(intent.toast);
    }
}

int App::section() const
{
    if (settings_open_)
        return section::settings;
    if (search_open_)
        return section::search;
    // Updates and DLC are sections of their own in the looks without the Store top bar.
    static const int kOfTab[tab::count] = {section::discover, section::browse, section::addons, section::library,
                                           section::downloads, section::updates, section::updates, section::apps};
    return kOfTab[std::clamp(tab_, 0, tab::count - 1)];
}

void App::show_section(int next)
{
    game_open_ = false;
    search_open_ = false;
    if (next == section::settings)
    {
        if (!settings_open_)
            before_settings_ = section();
        open_settings(SettingsScreen::Section::catalogue);
        return;
    }
    if (settings_open_)
        settings_.close();
    settings_open_ = false;
    area_ = Area::content;
    gear_focus_ = false;
    if (next == section::search)
    {
        search_open_ = true;
        tab_ = tab::browse;
        browse_.focus();
        browse_.open_search_section();
        return;
    }
    static const int kTabOf[section::count] = {tab::browse, tab::discover, tab::browse, tab::apps, tab::addons,
                                               tab::discover, tab::discover, tab::updates, tab::discover};
    tab_ = kTabOf[std::clamp(next, 0, section::count - 1)];
    screen().focus();
}

int App::adjacent_section(int step) const
{
    // Géode: the four menus, Discover to Search; the ends stay put. Settings is reached from its wheel.
    static const int order[] = {section::discover, section::browse, section::apps, section::search};
    constexpr int n = 4;
    int at = 1;
    const int now = section();
    for (int i = 0; i < n; ++i)
        if (order[i] == now)
            at = i;
    return order[std::clamp(at + step, 0, n - 1)];
}

bool App::update_section_nav(const InputFrame &input, float dt, Feedback &feedback)
{
    if (settings_open_ ? settings_.modal() : screen().modal())
        return false;
    const bool horizontal = input.nav == Direction::left || input.nav == Direction::right;
    if (area_ != Area::top)
        return false;
    if (settings_open_)
    {
        // Only the wheel is on this bar. Down or Cross go back to the page; Circle closes Settings.
        if (input.is_pressed(Action::back))
        {
            Intent intent;
            intent.kind = Intent::Kind::close;
            handle_intent(intent, feedback);
        }
        else if (input.nav == Direction::down || input.is_pressed(Action::confirm))
        {
            area_ = Area::content;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.nav != Direction::none)
            refuse(feedback, input);
    }
    else if (gear_focus_)
    {
        // The wheel: Cross opens Settings, Down returns to the menu where it was.
        if (input.is_pressed(Action::confirm))
        {
            gear_focus_ = false;
            show_section(section::settings);
            area_ = Area::content;
            feedback.play(hui::audio::Cue::modal_open);
        }
        else if (input.nav == Direction::down || input.is_pressed(Action::back))
        {
            gear_focus_ = false;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.nav != Direction::none)
            refuse(feedback, input);
    }
    else if (horizontal || input.is_pressed(Action::page_prev) || input.is_pressed(Action::page_next))
    {
        const int step = input.nav == Direction::right || input.is_pressed(Action::page_next) ? 1 : -1;
        const int to = adjacent_section(step);
        if (to == section())
            refuse(feedback, input);
        else
        {
            show_section(to);
            area_ = Area::top;
            feedback.play(hui::audio::Cue::tab);
        }
    }
    else if (input.nav == Direction::down || input.is_pressed(Action::confirm) || input.is_pressed(Action::back))
    {
        area_ = Area::content;
        feedback.play(hui::audio::Cue::focus);
    }
    else if (input.nav == Direction::up)
    {
        gear_focus_ = true;
        feedback.play(hui::audio::Cue::focus);
    }
    // Keep animation running, without delivering navbar input to a collection.
    const InputFrame idle{};
    if (settings_open_)
        settings_.update(idle, dt, feedback, false);
    else
        screen().update(idle, dt, feedback, false);
    return true;
}

bool App::update_sections(const InputFrame &input, Feedback &feedback)
{
    if (!input.is_pressed(Action::page_prev) && !input.is_pressed(Action::page_next))
        return false;
    // Settings keeps L1/R1 to change its categories; a dialog, keyboard or list keeps them too.
    if (settings_open_ || screen().modal())
        return false;
    const int step = input.is_pressed(Action::page_next) ? 1 : -1;
    // Géode's L1/R1 go straight to the next section: its collections are reached from the grid.
    const int to = adjacent_section(step);
    if (to == section())
        return true; // the first or last menu: stay
    show_section(to);
    feedback.play(hui::audio::Cue::tab);
    return true;
}

void App::update(const InputFrame &input, float dt, Feedback &feedback)
{
    ctx_.clock += dt;
    controls_in_.target = controls_open_ ? 1.0f : 0.0f;
    controls_in_.update(dt, 16.0f);
    ctx_.store.tick();
    {
        // The choices the download service keeps for this console (the app cannot keep files itself).
        const Snapshot &saved = ctx_.store.state();
        if (!keyboard_synced_ && saved.have_system)
        {
            keyboard_synced_ = true;
            if (!saved.system.keyboard.empty())
                ctx_.keyboard_choice = saved.system.keyboard;
        }
        // Normally read straight from this app's own /app0/sce_sys/param.json at launch
        // (main.cpp); a sandbox that won't let a title read back its own sce_sys folder
        // leaves ctx_.app_version empty ("Unknown" everywhere it's shown). Orbit reads the
        // same contentVersion unsandboxed from /user/appmeta/PPSA99177/param.json, so take
        // it from there once the service has reported it, rather than stay unknown forever.
        // This must be tv_app.content_version, not installed_version: the latter is Orbit's
        // own install record, the release feed's tag (e.g. "1.1.0"), which app_release_version()
        // rejects outright (it only accepts the "01.002.000" shape param.json actually has) --
        // using it here left the version permanently stuck on "Unknown" once that record
        // existed, never mind how many times the tick below retried.
        // Keep trying on every tick the service answers until a version actually comes back
        // (a fresh restart of either side can race the very first report, giving one empty
        // read that otherwise would have been final).
        if (!app_version_synced_ && saved.have_tv_app && ctx_.app_version.empty())
        {
            if (!saved.tv_app.content_version.empty())
            {
                app_version_synced_ = true;
                ctx_.app_version = saved.tv_app.content_version;
            }
        }
        ctx_.azerty = ctx_.keyboard_choice == "azerty" ||
                      (ctx_.keyboard_choice != "qwerty" && i18n::language() == "fr");
        // A widget or companion app asked to open a game (the Welcome Hub widget,
        // for instance): act on it once, the same way a direct open_game() call does.
        if (!saved.pending_open_game.empty() && saved.pending_open_game != open_request_seen_)
        {
            open_request_seen_ = saved.pending_open_game;
            open_game(open_request_seen_);
        }
    }
    ctx_.sounds_on = !ctx_.store.state().system.sounds_off;
    ctx_.sound_volume = ctx_.store.state().system.sound_volume;
    if (language_ != i18n::revision())
    {
        language_ = i18n::revision();
        for (Screen *screen : std::initializer_list<Screen *>{&discover_, &browse_, &addons_, &apps_, &game_, &settings_})
            screen->retranslate();
    }
    const Snapshot &state = ctx_.store.state();
    ctx_.art.set_token(state.token);
    ctx_.art.tick();
    ctx_.store.set_fast(false);
    toast_time_ = std::max(0.0f, toast_time_ - dt);
    status_age_ += dt;

    const InputFrame idle{};
    const bool ready = state.have_system && state.link != Link::connecting &&
                       (state.have_catalog || state.setup_needed()) && !art_waiting(state);
    if (!ready)
    {
        // The opening and offline screens move on by themselves. Once Orbit is
        // known not to be running, Cross asks the store to start it again.
        if (status_offline(state) && ctx_.store.can_start() && input.is_pressed(Action::confirm))
        {
            ctx_.store.start_orbit();
            feedback.play(hui::audio::Cue::launch);
        }
        else if (art_waiting(state) && input.is_pressed(Action::confirm))
            art_skipped_ = true; // enough waiting: the pictures that are not there yet come in as they are drawn
        return;
    }
    art_skipped_ = true; // the splash is over: a later picture pass (new games) never brings it back

    // Ask for every game's cover and tile picture at launch, a few at a time, so that by the time a
    // screen draws them they are textures already (the service has them on disk: see backend/art.c).
    if (ctx_.art.idle() && art_preload_ < state.games.size() && art_preload_ < 150)
    {
        for (int n = 0; n < 12 && art_preload_ < state.games.size() && art_preload_ < 150; ++n, ++art_preload_)
        {
            ctx_.art.get(state.games[art_preload_].id, api::ArtKind::cover);
            ctx_.art.get(state.games[art_preload_].id, api::ArtKind::thumbnail);
        }
    }

    // A finished restart of the download service, wherever the player is.
    if (state.restart == Restart::done)
    {
        bool paused = false;
        for (const Job &job : state.jobs)
            paused = paused || job.status == "paused";
        show_toast(paused ? tr("Download service {version} is running. Resume your downloads in "
                               "Downloads.",
                               {{"version", state.restart_detail}})
                          : tr("Download service {version} is running",
                               {{"version", state.restart_detail}}),
                   4.5f);
        ctx_.store.dismiss_restart();
    }
    // Every look confirms a favourite (Store too, as the browser and Zero
    // do); the count before the request and after it says whether it was
    // added or removed. The count is held while the request is out, so a
    // refresh that brings the new list first doesn't hide the notice.
    if (ctx_.store.favourite_action().busy)
        favourite_waiting_ = true;
    if (ctx_.store.favourite_action().serial != favourite_serial_)
    {
        favourite_serial_ = ctx_.store.favourite_action().serial;
        if (ctx_.store.favourite_action().error.empty() && state.favourites.size() != favourite_count_)
        {
            show_toast(state.favourites.size() > favourite_count_ ? tr("Added to favourites") : tr("Removed from favourites"));
            toast_favourite_ = true;
        }
        favourite_waiting_ = false;
    }
    if (!favourite_waiting_)
        favourite_count_ = state.favourites.size();
    // An update for either part shows once, then waits under App settings.
    if (!update_told_ && update_badge() && !settings_open_)
    {
        update_told_ = true;
        show_toast(tr("An update is available in App settings"), 4.5f, true);
    }

    const InputFrame none{};
    if (controls_open_)
    {
        // Controls: Cross, Circle or Options closes them; the page behind still animates.
        if (input.is_pressed(Action::confirm) || input.is_pressed(Action::back) || input.is_pressed(Action::menu))
        {
            controls_open_ = false;
            feedback.play(hui::audio::Cue::modal_close);
        }
        if (settings_open_)
            settings_.update(none, dt, feedback, false);
        else if (game_open_)
            game_.update(none, dt, feedback, false);
        else
            screen().update(none, dt, feedback, false);
    }
    else if (input.is_pressed(Action::menu) &&
             !(settings_open_ ? settings_.modal() : game_open_ ? game_.modal() : screen().modal()) &&
             !(settings_open_ || game_open_ || content_blocked() ? false : screen().options_used()) &&
             [&]
             {
                 // Options with nothing using it here: every button, once.
                 for (const hui::ui::Hint &hint : current_hints())
                     if (hint.button == hui::ui::Button::options || hint.second == hui::ui::Button::options)
                         return false;
                 return true;
             }())
    {
        controls_open_ = true;
        feedback.play(hui::audio::Cue::modal_open);
    }
    else if (!game_open_ && update_section_nav(input, dt, feedback))
    {
        // The navbar owns its directions.
    }
    else if (!game_open_ && update_sections(input, feedback))
    {
        // A new section shows; it gets the controller from the next frame.
    }
    else if (settings_open_)
    {
        handle_intent(settings_.update(input, dt, feedback, true), feedback);
    }
    else if (game_open_)
    {
        game_in_.target = 1.0f;
        handle_intent(game_.update(input, dt, feedback, true), feedback);
    }
    else
    {
        if (content_blocked())
        {
            if (input.nav == Direction::up)
            {
                Intent intent;
                intent.kind = Intent::Kind::top_bar;
                handle_intent(intent, feedback);
            }
            else if (input.is_pressed(Action::confirm))
            {
                open_settings(SettingsScreen::Section::catalogue, true);
                feedback.play(hui::audio::Cue::modal_open);
            }
            screen().update(idle, dt, feedback, false);
        }
        else
        {
            handle_intent(screen().update(input, dt, feedback, true), feedback);
        }
    }


    // ---- animation ----
    const std::string wanted = game_open_ ? game_.game_id() : content_blocked() ? std::string() : screen().backdrop_game();
    // On Discover the art waits for the focus to rest for 300 ms, so holding
    // the D-pad doesn't fetch a banner for every cover it passes (main 0.5.1).
    // A game page shows its art at once.
    if (wanted != settling_)
    {
        settling_ = wanted;
        settled_for_ = 0.0f;
    }
    else
    {
        settled_for_ += dt;
    }
    const bool wait = !game_open_ && tab_ == tab::discover && !backdrop_.empty();
    if (wanted != backdrop_ && (!wait || settled_for_ >= 0.3f))
    {
        previous_backdrop_ = backdrop_;
        backdrop_ = wanted;
        backdrop_in_.snap(0.0f);
    }
    backdrop_in_.target = 1.0f;
    backdrop_in_.update(dt, 4.0f);
    game_in_.update(dt, 10.0f);
    for (int i = 0; i < kTopItems; ++i)
    {
        top_focus_[static_cast<std::size_t>(i)].target =
            area_ == Area::top && !game_open_ && !settings_open_ && i == top_index_ ? 1.0f : 0.0f;
        top_focus_[static_cast<std::size_t>(i)].update(dt, 16.0f);
    }
}

// Géode's opening screen: the app's sky, the cube drawn stroke by stroke and then held still,
// a breathing glow, the name and a sliding bar.
static void draw_geode_splash(hui::gfx::DrawList &list, const ui::Type &type, float clock, bool offline, float progress = -1.0f,
                              const std::string &note = {})
{
    using ui::Color;
    list.gradient_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, Color::rgb(0x14163a), Color::rgb(0x07081a));
    if (offline)
        clock = 10.0f; // the cube is drawn and still
    const float breathe = 0.5f + 0.5f * std::sin(clock * 1.6f);
    list.glow({510.0f, 40.0f, 900.0f, 900.0f}, 450.0f, 220.0f,
              Color::rgb(0x7a62d6, offline ? 0.18f : 0.30f + 0.16f * breathe));

    const float cx = 960.0f, cy = 475.0f, size = 340.0f, k = size / 512.0f;
    const float ox = cx - size * 0.5f, oy = cy - size * 0.5f;
    const float thick = 26.0f * k;
    const float lit = offline ? 0.0f : std::clamp((clock - 2.2f) / 0.8f, 0.0f, 1.0f);
    const float pulse = 0.5f + 0.5f * std::sin((clock - 2.2f) * 2.1f);
    list.glow({ox + 60.0f, oy + 60.0f, size - 120.0f, size - 120.0f}, size * 0.4f, 60.0f,
              Color::rgb(0xa08cff, lit * (0.10f + 0.28f * pulse)));

    struct Pt { float x, y; };
    auto path = [&](std::initializer_list<Pt> pts, float t0) {
        const std::vector<Pt> v(pts);
        float total = 0.0f;
        for (std::size_t i = 1; i < v.size(); ++i)
            total += std::hypot(v[i].x - v[i - 1].x, v[i].y - v[i - 1].y);
        float t = std::clamp((clock - t0) / 1.2f, 0.0f, 1.0f);
        if (t <= 0.0f)
            return;
        t = 1.0f - (1.0f - t) * (1.0f - t);
        float left = total * t;
        const Color white = offline ? Color::rgb(0x8f8ab4) : Color::rgb(0xffffff);
        list.circle(ox + v[0].x * k, oy + v[0].y * k, thick * 0.5f, white);
        for (std::size_t i = 1; i < v.size() && left > 0.0f; ++i)
        {
            const float len = std::hypot(v[i].x - v[i - 1].x, v[i].y - v[i - 1].y);
            const float f = std::min(1.0f, left / len);
            const float ex = v[i - 1].x + (v[i].x - v[i - 1].x) * f;
            const float ey = v[i - 1].y + (v[i].y - v[i - 1].y) * f;
            list.line(ox + v[i - 1].x * k, oy + v[i - 1].y * k, ox + ex * k, oy + ey * k, thick, white);
            list.circle(ox + ex * k, oy + ey * k, thick * 0.5f, white);
            left -= len;
        }
    };
    path({{256, 92}, {408, 172}, {408, 334}, {256, 418}, {112, 334}, {112, 172}, {256, 92}}, 0.0f);
    path({{112, 172}, {256, 250}, {408, 172}}, 0.5f);
    path({{256, 250}, {256, 418}}, 0.9f);
    if (offline)
        return;

    list.push_opacity(std::clamp((clock - 1.2f) / 1.2f, 0.0f, 1.0f));
    ui::text(list, type.light, "PS5 PKG", 960.0f, 770.0f, 56.0f, ui::color::text, ui::Align::center);
    list.pop_opacity();
    const float bx = 760.0f, bw = 400.0f;
    list.rounded_rect({bx, 830.0f, bw, 4.0f}, 2.0f, Color::rgb(0xffffff, 0.14f));
    if (progress < 0.0f)
    {
        list.push_clip({bx, 826.0f, bw, 12.0f});
        const float run = std::fmod(clock / 1.8f, 1.0f);
        list.rounded_rect({bx - bw * 0.4f + (bw * 1.4f) * run, 830.0f, bw * 0.4f, 4.0f}, 2.0f, Color::rgb(0x5fe0c8));
        list.pop_clip();
    }
    if (progress >= 0.0f)
        list.rounded_rect({bx, 830.0f, bw * std::clamp(progress, 0.0f, 1.0f), 4.0f}, 2.0f, Color::rgb(0x5fe0c8));
    list.push_opacity(std::clamp((clock - 1.6f) / 1.0f, 0.0f, 1.0f));
    ui::text(list, type.regular, note.empty() ? std::string(tr("Starting\xE2\x80\xA6")) : note, 960.0f, 880.0f, 20.0f, ui::color::text2,
             ui::Align::center);
    if (progress >= 0.0f)
        ui::text(list, type.regular, tr("Press X to skip"), 960.0f, 920.0f, 18.0f, ui::color::text3, ui::Align::center);
    list.pop_opacity();
}

// The offline screen shows once Orbit has had time to answer, or as soon as an
// attempt to start it has ended.
// The service is still saving the covers and backgrounds of every game on the console.
bool App::art_waiting(const Snapshot &state) const
{
    return !art_skipped_ && state.link == Link::online && state.system.art_reported && !state.system.art_ready;
}

bool App::status_offline(const Snapshot &state) const
{
    return state.link == Link::offline && !starting_now(state) &&
           (status_age_ > kOpeningGrace || state.starting != Starting::idle);
}

void App::draw_status(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    const Snapshot &state = ctx_.store.state();
    const bool offline = status_offline(state);
    float progress = -1.0f;
    std::string note;
    if (!offline && art_waiting(state))
    {
        // Only the pictures missing from the console are fetched: the bar counts those.
        const System &system = state.system;
        progress = system.art_total > 0 ? static_cast<float>(system.art_done) / static_cast<float>(system.art_total) : 0.0f;
        note = system.art_total > 0 ? tr("Downloading pictures {done} / {total}",
                                         {{"done", std::to_string(system.art_done)}, {"total", std::to_string(system.art_total)}})
                                    : std::string(tr("Preparing the pictures\xE2\x80\xA6"));
    }
    else if (!offline && state.have_system && state.link == Link::online && !state.have_catalog)
        note = tr("Loading the catalogue\xE2\x80\xA6");
    if (!offline)
    {
        const int step = progress >= 0.0f ? 2 : state.have_system && state.link == Link::online ? 1 : 0;
        draw_startup_screen(list, type, step, progress, note);
        return;
    }
    draw_geode_splash(list, type, ctx_.clock, offline, progress, note);
    const float dy = 180.0f; // the cube sits higher, its texts lower
    // The same messages, worded generically: no service is named.
    const char *title = state.starting == Starting::failed ? tr("The service didn\xE2\x80\x99t start")
                                                           : tr("Can\xE2\x80\x99t reach the service");
    const char *body = tr("Make sure it is running on your console. This screen reconnects by itself.");
    if (state.starting == Starting::no_loader)
        body = tr("Run your jailbreak again so the service can start. This screen reconnects by itself.");
    else if (state.starting == Starting::failed)
        body = tr("Check that the service is set up, then try again.");
    ui::text(list, type.light, title, 960.0f, 590.0f + dy, 52.0f, ui::color::text, ui::Align::center);
    ui::text(list, type.regular, body, 960.0f, 646.0f + dy, 26.0f, ui::color::text2, ui::Align::center);
    // The connection error itself stays as the system reports it.
    const std::string detail =
        !state.start_detail.empty()
            ? state.start_detail
            : tr("Waiting for the service ({detail})",
                 {{"detail", state.link_error.empty() ? std::string(tr("no answer"))
                                                      : state.link_error}});
    ui::text(list, type.regular, detail, 960.0f, 694.0f + dy, 21.0f, ui::color::text3,
             ui::Align::center);
    if (ctx_.store.can_start())
    {
        const char *label = tr("Try again");
        const float width = ui::button_width(type, label);
        ui::button(list, type, {960.0f - width * 0.5f, 760.0f + dy, width, ui::kButtonHeight}, label,
                   ui::ButtonKind::primary, 1.0f);
    }
}

void App::draw_blocked(hui::gfx::DrawList &list) const
{
    const Snapshot &state = ctx_.store.state();
    const bool setup = state.setup_needed() && !state.sources.acknowledged;
    const char *title = setup                           ? tr("Finish setting up")
                        : state.sources.enabled.empty() ? tr("No sources enabled")
                                                        : tr("No games from your selected sources");
    const char *body = setup ? tr("Choose where the service gets your downloads and accept the download notice. It takes a moment, and you can change it anytime.")
                             : tr("Choose another source in App settings. This screen updates by "
                               "itself.");
    {
        // A title card asks.
        cn::backdrop(ctx_, list, nullptr, cn::Veil::dark);
        cn::Title card;
        card.kicker = setup ? tr("Welcome") : std::string();
        card.title = title;
        card.body = body;
        cn::Button choose;
        choose.label = tr("Choose sources");
        choose.primary = true;
        choose.focus = area_ == Area::content;
        card.buttons = {choose};
        cn::draw_title(ctx_, list, card, 1.0f);
    }
}

void App::draw_backdrop_look(Frame &frame) const
{
    frame.backdrop.mode = hui::gfx::BackdropMode::gradient;
    frame.backdrop.params[2] = 0.0f;
    frame.backdrop.time = ctx_.clock;
    // Black; each screen lays its game's art over it.
    frame.backdrop.colors[0] = ui::Color::rgb(0x000000);
    frame.backdrop.colors[1] = ui::Color::rgb(0x000000);
    if (ctx_.appearance != 0)
        frame.backdrop = appearance::backdrop(ctx_.appearance, ctx_.clock);
}

std::vector<hui::ui::Hint> App::current_hints() const
{
    std::vector<hui::ui::Hint> items;
    if (area_ == Area::top && !game_open_)
        items = {{hui::ui::Button::cross, tr("Select")}, {hui::ui::Button::circle, tr("Back")},
                 {hui::ui::Button::l1, tr("Tabs"), hui::ui::Button::r1}};
    else if (settings_open_)
        items = settings_.hints();
    else if (game_open_)
        items = game_.hints();
    else if (content_blocked())
        items = {{hui::ui::Button::cross, tr("Choose sources")}};
    else
        items = screen().hints();
    return items;
}

void App::draw_controls(Frame &frame) const
{
    // Every button, once, in a title card.
    hui::gfx::DrawList &list = frame.overlay;
    const float in = controls_in_.value;
    using hui::ui::Button;
    cn::Title card;
    card.kicker = tr("Controls");
    card.title = tr("Every button, once");
    card.controls = {{Button::l1, tr("Change chapter or collection"), Button::r1}, {Button::cross, tr("The main action")},
                     {Button::circle, tr("Back, one level at a time")},           {Button::square, tr("Details, filters or delete")},
                     {Button::triangle, tr("Favourite")},                         {Button::options, tr("Every action for this item")},
                     {Button::l2, tr("Jump a letter or a page"), Button::r2}};
    cn::Button close;
    close.label = tr("Close");
    close.primary = true;
    close.focus = true;
    card.buttons = {close};
    cn::draw_title(ctx_, list, card, in);
}

void App::draw(Frame &frame) const
{
    // Cinema draws Store's Library, Files and Downloads in its own palette.
    ui::color::use_cinema(true, true);
    cn::use_atlas(true);
    const Snapshot &state = ctx_.store.state();
    // The browser's body: navy to near-black, lit from the top left towards
    // #133070 (the shader adds its highlight, so it gets the difference).
    frame.backdrop.mode = hui::gfx::BackdropMode::gradient;
    frame.backdrop.colors[0] = ui::color::night1;
    frame.backdrop.colors[1] = ui::color::night0;
    frame.backdrop.colors[2] = ui::Color::rgb(0x101010);
    frame.backdrop.params[0] = 0.08f;
    frame.backdrop.params[1] = 0.0f;
    frame.backdrop.params[2] = 1.0f;
    frame.backdrop.time = ctx_.clock;

    hui::gfx::DrawList &scene = frame.scene;
    const bool ready = state.have_system && state.link != Link::connecting &&
                       (state.have_catalog || state.setup_needed()) && !art_waiting(state);
    if (!ready)
    {
        // The opening and offline screens always show the aurora, whatever the look: the chosen
        // background is only known once the download service has answered.
        static const std::size_t aurora = appearance::find("aurora");
        frame.backdrop = appearance::backdrop(aurora, ctx_.clock);
        draw_status(frame);
        return;
    }

    draw_backdrop_look(frame);
    if (settings_open_)
        settings_.draw(frame, true);
    else if (game_open_)
        game_.draw(frame, true);
    else if (content_blocked())
        draw_blocked(scene);
    else
        screen().draw(frame, true);
    if (!game_open_ && !(section() == section::discover && screen().modal()))
        cn::chapters(ctx_, scene, section(), update_badge(), settings_open_ || game_open_ || !screen().hints_high(),
                     area_ == Area::top && !game_open_ && !controls_open_,
                     gear_focus_ && area_ == Area::top && !game_open_ && !controls_open_);

    hui::gfx::DrawList &overlay = frame.overlay;

    // ---- banners and the toast ----
    const ui::Type &type = ctx_.type;
    const char *banner = nullptr;
    const bool restarting =
        state.restart == Restart::stopping || state.restart == Restart::starting;
    // A restart that gave up (no loader to send the ELF to, or it never answered)
    // must not keep reporting "Reconnecting…" forever: that reads as still in
    // progress when it has stopped trying. Settings has the full notice and a
    // retry button (settings.cpp/settings_looks.cpp); this banner only points there.
    const bool restart_stuck =
        state.restart == Restart::manual || state.restart == Restart::failed;
    if (restarting && !settings_open_)
        banner = tr("Restarting the download service\xE2\x80\xA6");
    else if (restart_stuck && !settings_open_)
        banner = state.restart == Restart::manual
                     ? tr("The service didn’t restart. Open Settings to start it from your payload manager.")
                     : tr("The service didn’t restart. Open Settings and try again.");
    else if (state.link == Link::offline && !restarting && !restart_stuck)
        banner = tr("Connection lost. Reconnecting to the service…");
    else if (!state.system.state_healthy)
        banner = tr("The service cannot save its queue. Check free space on the console’s internal storage.");
    {
        // Cinema's notices grow out of the capsule; a lost connection is a
        // capsule of its own across the top.
        float top = 120.0f;
        if (banner != nullptr && state.link == Link::offline && !restarting)
        {
            const float w = 26.0f + 24.0f + 14.0f + type.regular.measure(banner, 22.0f) + 26.0f;
            const ui::Rect pill{960.0f - w * 0.5f, 120.0f, w, 56.0f};
            overlay.bordered_rect(pill, 28.0f, ui::Color::rgb(0x000000, 0.5f), 1.0f, ui::Color::rgb(0xffffff, 0.14f));
            cn::spinner(ctx_, overlay, pill.x + 26.0f + 12.0f, pill.cy(), 24.0f, 3.0f);
            ui::text(overlay, type.regular, banner, pill.x + 26.0f + 24.0f + 14.0f, pill.cy() + 22.0f * 0.35f, 22.0f, cn::kInk);
            top += 56.0f + 18.0f;
        }
        else if (banner != nullptr)
            top += cn::draw_notice(ctx_, overlay, top, restarting ? icons::Icon::info : icons::Icon::warn, restarting ? cn::kInk : cn::kWarn,
                                   banner) +
                   18.0f;
        if (toast_time_ > 0.0f && !toast_.empty())
        {
            const float alpha = std::min(1.0f, toast_time_ / 0.3f) * std::min(1.0f, (toast_length_ - toast_time_) / 0.2f);
            const bool failed = toast_ == tr("The browser could not be opened.");
            overlay.push_opacity(std::clamp(alpha, 0.0f, 1.0f));
            cn::draw_notice(ctx_, overlay, top,
                            toast_update_      ? icons::Icon::update
                            : toast_favourite_ ? icons::Icon::heart_fill
                            : failed           ? icons::Icon::warn
                                               : icons::Icon::check,
                            toast_update_ || toast_favourite_ ? cn::kInk : failed ? cn::kWarn : cn::kOk, toast_);
            overlay.pop_opacity();
        }
    }

    if (controls_in_.value > 0.01f)
        draw_controls(frame);

    // ---- controller hints, over a fade that lets content scroll beneath ----
    const std::vector<hui::ui::Hint> items = controls_open_ ? std::vector<hui::ui::Hint>{} : current_hints();
    if (items.empty())
        return;
    ui::HintStyle style = cn::hint_style(!settings_open_ && !game_open_ && screen().hints_high() ? 450.0f : 34.0f);
    ui::hints(overlay, type, items, style);
}

} // namespace orbit
