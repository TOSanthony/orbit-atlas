// Orbit Store TV app - Browse: search, filters and every game as a grid.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The browser storefront's Browse (src/App.tsx, src/browse.ts): a search by
// name or title ID, All games or Favourites, then Source, Format, Region, Download
// size and Sort by, and Reset filters. Each filter is a dropdown here too.

#include "orbit/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/json.hpp"
#include "orbit/look.hpp"

#include "core/save_file.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace orbit
{

namespace
{

// Shared 1920px geometry: six square covers and one compact toolbar.
constexpr int kColumns = 6;
constexpr float kTile = 268.333f;
constexpr float kColumnStep = (1920.0f - 2.0f * ui::kGutter - kTile) / (kColumns - 1);
constexpr float kRowStep = 338.0f;
constexpr float kFiltersY = 216.0f; // .browse-selects
constexpr float kResetWidth = 152.0f;
constexpr float kFilterGap = 14.0f;
constexpr float kFilterWidth = (1920.0f - ui::kGutter - 554.0f - 5.0f * kFilterGap) / 6.0f;
constexpr float kInstalledWidth = 200.0f; // Tags and Hide installed, left of Reset filters
constexpr int kReset = 99;                 // filter_rect()'s Reset filters
constexpr float kGridTop = 308.0f;
constexpr float kKeyboardTop = 560.0f;
constexpr const char *kRegions[] = {"", "EUR", "USA", "JPN", "ASIA", "unknown"};

// Removes the last UTF-8 character.
void pop_character(std::string &text)
{
    while (!text.empty())
    {
        const unsigned char c = static_cast<unsigned char>(text.back());
        text.pop_back();
        if ((c & 0xC0) != 0x80)
            break;
    }
}

} // namespace

BrowseScreen::BrowseScreen(Context &context, bool addons, bool apps) : Screen(context), addons_(addons), apps_(apps)
{
    xb::keyboard_look(keyboard_.style, false);
    keyboard_.set_azerty(ctx_.azerty);
    keyboard_.style.bindings = hui::ui::KeyboardBindings::standard();
    keyboard_.style.max_length = 40;
    keyboard_.style.done_label = tr("Done");
    keyboard_.set_bounds({ui::kGutter + 220.0f, kKeyboardTop + 40.0f, 1280.0f, 400.0f});
}

namespace
{
std::string &prefs_path()
{
    static std::string path;
    return path;
}
} // namespace

void BrowseScreen::set_prefs_path(const std::string &path)
{
    prefs_path() = path;
}

// One file, one entry per page: "games" (Browse), "apps" and "addons".
void BrowseScreen::load_prefs()
{
    if (prefs_loaded_)
        return;
    prefs_loaded_ = true;
    std::string text;
    if (prefs_path().empty() || !hui::save::read_file(prefs_path(), &text, 64u << 10))
        return;
    json::Value doc;
    if (!json::parse(text, &doc) || !doc.is_object())
        return;
    browse_filters_apply(doc[apps_ ? "apps" : addons_ ? "addons" : "games"], &filters_);
    prefs_saved_ = browse_filters_json(filters_);
}

void BrowseScreen::save_prefs()
{
    // A game's add-ons open with fresh filters; the ones kept stay as they were.
    if (prefs_path().empty() || !filters_.addon_base.empty())
        return;
    const std::string mine = browse_filters_json(filters_);
    if (mine == prefs_saved_)
        return;
    const char *const keys[] = {"games", "apps", "addons"};
    const char *const own = apps_ ? "apps" : addons_ ? "addons" : "games";
    std::string text, out = "{";
    json::Value doc;
    const bool have = hui::save::read_file(prefs_path(), &text, 64u << 10) && json::parse(text, &doc) && doc.is_object();
    for (const char *key : keys)
    {
        std::string entry;
        if (!std::strcmp(key, own))
            entry = mine;
        else if (have && doc[key].is_object())
        {
            BrowseFilters other;
            browse_filters_apply(doc[key], &other);
            entry = browse_filters_json(other);
        }
        if (entry.empty())
            continue;
        if (out.size() > 1)
            out += ",";
        out += "\"" + std::string(key) + "\":" + entry;
    }
    out += "}\n";
    const std::size_t slash = prefs_path().rfind('/');
    if (slash != std::string::npos && slash > 0)
        (void)hui::save::ensure_directory(prefs_path().substr(0, slash));
    const std::string error = hui::save::write_atomic(prefs_path(), out);
    if (!error.empty())
        std::fprintf(stderr, "[ORBIT] browse filters save failed: %s\n", error.c_str());
    else
        prefs_saved_ = mine;
}

void BrowseScreen::retranslate()
{
    keyboard_.style.done_label = tr("Done");
}

void BrowseScreen::refilter()
{
    load_prefs();
    struct Keep // whichever way refiltering ends, what the player chose is kept
    {
        BrowseScreen *screen;
        ~Keep() { screen->save_prefs(); }
    } keep{this};
    const Snapshot &state = ctx_.store.state();
    catalog_serial_ = state.catalog_serial;
    favourites_serial_ = state.serial;
    BrowseFilters used = filters_;
    if (grouped())
    {
        // One tile per base game, made from its add-ons (those of the chosen type when one is set).
        groups_.clear();
        std::vector<int> counts;
        for (const Game &addon : state.addons)
        {
            if (addon.releases.empty() || addon.base_game_id.empty() ||
                (!filters_.addon_type.empty() && addon.addon_type != filters_.addon_type))
                continue;
            auto at = std::find_if(groups_.begin(), groups_.end(), [&](const Game &g) { return g.base_game_id == addon.base_game_id; });
            if (at == groups_.end())
            {
                Game group = addon;
                // The tile shows the game's own art when the catalogue has the game, else its first add-on's.
                // The game is found by its id, else by the title ID the add-on belongs to.
                const auto owns = [&](const Game &g)
                {
                    if (g.id == addon.base_game_id)
                        return true;
                    return std::any_of(g.releases.begin(), g.releases.end(), [&](const Release &r)
                    {
                        return !r.title_id.empty() && r.addon_id.empty() &&
                               (r.title_id == addon.releases.front().title_id ||
                                std::find(addon.required_title_ids.begin(), addon.required_title_ids.end(), r.title_id) !=
                                    addon.required_title_ids.end());
                    });
                };
                const auto owner = std::find_if(state.games.begin(), state.games.end(), owns);
                // Not in the catalogue: the NAS's own copy of the game's image ("base-<title ID>").
                group.id = owner != state.games.end() ? owner->id : "base-" + addon.releases.front().title_id;
                group.title = owner != state.games.end() ? owner->title : addon.base_title.empty() ? addon.title : addon.base_title;
                group.addon_type.clear();
                groups_.push_back(std::move(group));
                counts.push_back(0);
                at = groups_.end() - 1;
            }
            ++counts[static_cast<std::size_t>(at - groups_.begin())];
            // The newest add-on dates the group.
            if (addon.releases.front().added_at > at->releases.front().added_at)
                at->releases.front().added_at = addon.releases.front().added_at;
        }
        for (std::size_t i = 0; i < groups_.size(); ++i)
            groups_[i].base_title = trn(counts[i], "{count} add-on", "{count} add-ons");
        used.addon_type.clear();
    }
    std::vector<int> results = browse(catalogue_games(), used, state.favourites, state.library_games());
    if (!addons_)
    {
        // Apps, DLC and update packs from the NAS folders have their own places, never among the games.
        const Category wanted = apps_ ? Category::apps : Category::game;
        results.erase(std::remove_if(results.begin(), results.end(),
                                     [&](int i) { return game_category(catalogue_games()[static_cast<std::size_t>(i)]) != wanted; }),
                      results.end());
    }
    // Add-ons are grouped by their game, in the game's alphabetical order, newest first within a game.
    if (addons_) std::stable_sort(results.begin(), results.end(), [this](int a, int b) {
        const auto &x=catalogue_games()[a].releases.front(), &y=catalogue_games()[b].releases.front();
        std::string gx = x.base_title, gy = y.base_title;
        for (char &c : gx) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (char &c : gy) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (gx != gy)
            return gx < gy;
        // Within a game: newest first, unless another order was chosen (it already ordered them).
        return filters_.sort == Sort::release && x.added_at > y.added_at;
    });
    // Favourites and Hide installed refilter on every store change: the same
    // results keep their focus rings rather than fading them out and in.
    if (results != results_ || tile_focus_.size() != results.size())
        tile_focus_.assign(results.size(), 0.0f);
    results_ = std::move(results);
    index_ = std::clamp(index_, 0, std::max(0, static_cast<int>(results_.size()) - 1));
}

ui::Rect BrowseScreen::tile_rect(int index) const
{
    const int row = index / kColumns;
    const int column = index % kColumns;
    return {ui::kGutter + static_cast<float>(column) * kColumnStep,
            kGridTop + static_cast<float>(row) * (addons_ ? kRowStep + 56 : kRowStep), kTile, kTile};
}

void BrowseScreen::keep_filters_in_range()
{
    const std::vector<int> order = filter_order();
    const int filters = static_cast<int>(order.size());
    const auto at = std::find(order.begin(), order.end(), open_filter_);
    if (open_filter_ == kSavedFilters)
    {
        // Saved filters: the row after Reset filters.
        if (cn_values_)
            cn_row_ = filters + 1;
    }
    else if (at == order.end())
    {
        cn_values_ = false;
        open_filter_ = -1;
    }
    else if (cn_values_)
        cn_row_ = static_cast<int>(at - order.begin());
    cn_row_ = std::clamp(cn_row_, 0, filters + 2); // the filters, Reset filters, Saved filters, Search
}

std::vector<int> BrowseScreen::store_header() const
{
    if (addons_)
        return {};
    std::vector<int> out;
    if (!catalogue_tags(catalogue_games()).empty())
        out.push_back(7);
    out.push_back(6);
    return out;
}

int BrowseScreen::filter_columns() const
{
    return 6 + static_cast<int>(store_header().size());
}

int BrowseScreen::column_filter(int column) const
{
    if (column < 6)
        return column;
    const std::vector<int> header = store_header();
    if (column - 6 < static_cast<int>(header.size()))
        return header[static_cast<std::size_t>(column - 6)];
    return resettable() && column == filter_columns() ? -1 : kSavedFilters;
}

int BrowseScreen::store_columns() const
{
    return filter_columns() + (resettable() ? 1 : 0) + 1;
}

// By filter: the six dropdowns, the header's Tags and Hide installed, Saved
// filters, or kReset after it.
ui::Rect BrowseScreen::filter_rect(int index) const
{
    if (index == kSavedFilters)
        return {970.0f, 134.0f, kResetWidth, 44.0f};
    if (index == kReset)
        return {970.0f + kResetWidth + 16.0f, 134.0f, kResetWidth, 44.0f};
    if (index >= 6)
    {
        const std::vector<int> header = store_header();
        const auto at = std::find(header.begin(), header.end(), index);
        const float slots = static_cast<float>(header.end() - at);
        return {970.0f - slots * (kInstalledWidth + 16.0f), 134.0f, kInstalledWidth, 44.0f};
    }
    return {554.0f + static_cast<float>(index) * (kFilterWidth + kFilterGap), kFiltersY,
            kFilterWidth, ui::kFieldHeight};
}

std::vector<int> BrowseScreen::filter_order() const
{
    if (addons_)
        return {5, 0, 1, 2, 3, 4};
    if (!catalogue_tags(catalogue_games()).empty())
        return {5, 0, 1, 7, 6, 2, 3, 4};
    return {5, 0, 1, 6, 2, 3, 4};
}

std::vector<const SavedFilter *> BrowseScreen::saved_here() const
{
    std::vector<const SavedFilter *> out;
    for (const SavedFilter &saved : ctx_.store.state().saved_filters)
        if (saved.addons == addons_)
            out.push_back(&saved);
    std::sort(out.begin(), out.end(), [](const SavedFilter *a, const SavedFilter *b) { return a->name < b->name; });
    return out;
}

void BrowseScreen::apply_saved(const SavedFilter &saved)
{
    const std::string base = filters_.addon_base;
    filters_ = saved.filters;
    filters_.addon_base = base;
    index_ = 0;
    refilter();
}

void BrowseScreen::start_naming()
{
    naming_ = true;
    saved_name_.clear();
    keyboard_open_ = true;
    keyboard_.enter();
    keyboard_.set_length(0);
}

bool BrowseScreen::delete_saved(int option, Feedback &feedback)
{
    const std::vector<const SavedFilter *> saved = saved_here();
    if (option < 1 || option > static_cast<int>(saved.size()) || ctx_.store.saved_filters_action().busy)
        return false;
    ctx_.store.change_saved_filters("{\"action\":\"delete\",\"id\":" + json::quote(saved[static_cast<std::size_t>(option - 1)]->id) + "}");
    feedback.play(hui::audio::Cue::erase);
    return true;
}

std::vector<std::string> BrowseScreen::filter_options(int filter, int *selected, std::vector<bool> *checked) const
{
    const std::vector<Game> &games = catalogue_games();
    std::vector<std::string> options;
    *selected = 0;
    if (checked != nullptr)
        checked->clear();
    if (filter == kSavedFilters)
    {
        *selected = -1; // actions, not a choice that is current
        options.push_back(tr("Save these filters"));
        for (const SavedFilter *saved : saved_here())
            options.push_back(saved->name);
        return options;
    }
    if (addons_ && filter == 1) {
        const std::vector<std::string> ids{"", "expansion", "content-pack", "activation", "bundle"};
        options.push_back(tr("All types"));
        for (int i=1; i<5; ++i) { options.push_back(addon_type_label(ids[i])); if (ids[i]==filters_.addon_type) *selected=i; }
        return options;
    }
    switch (filter)
    {
    case 0:
    {
        options.push_back(tr("All sources"));
        if (checked != nullptr)
            checked->push_back(filters_.sources.empty());
        const auto sources = source_choices(games);
        for (std::size_t i = 0; i < sources.size(); ++i)
        {
            options.push_back(sources[i].second);
            const bool on = std::find(filters_.sources.begin(), filters_.sources.end(), sources[i].first) != filters_.sources.end();
            if (checked != nullptr)
                checked->push_back(on);
            if (on && *selected == 0)
                *selected = static_cast<int>(i) + 1;
        }
        break;
    }
    case 1:
    {
        options.push_back(tr("All formats"));
        if (checked != nullptr)
            checked->push_back(filters_.formats.empty());
        const auto formats = format_choices(games);
        for (std::size_t i = 0; i < formats.size(); ++i)
        {
            options.push_back(formats[i]);
            const bool on = std::find(filters_.formats.begin(), filters_.formats.end(), formats[i]) != filters_.formats.end();
            if (checked != nullptr)
                checked->push_back(on);
            if (on && *selected == 0)
                *selected = static_cast<int>(i) + 1;
        }
        break;
    }
    case 2:
        options = {tr("All regions"), "EUR", "USA", "JPN", "ASIA", tr("Unknown region")};
        for (int i = 0; i < 6; ++i)
            if (filters_.region == kRegions[i])
                *selected = i;
        break;
    case 3:
        for (int i = 0; i < static_cast<int>(SizeFilter::count); ++i)
            options.push_back(size_label(static_cast<SizeFilter>(i)));
        *selected = static_cast<int>(filters_.size);
        break;
    case 5:
        options = {tr("All platforms"), "PS5", "PS4"};
        *selected = filters_.platform == "ps4" ? 2 : filters_.platform == "ps5" ? 1 : 0;
        break;
    case 6:
        options = {tr("Show installed"), tr("Hide installed")};
        *selected = filters_.hide_installed ? 1 : 0;
        break;
    case 7:
    {
        options.push_back(tr("All tags"));
        if (checked != nullptr)
            checked->push_back(filters_.tags.empty());
        const std::vector<std::string> tags = catalogue_tags(games);
        for (std::size_t i = 0; i < tags.size(); ++i)
        {
            options.push_back(tr(tag_label(tags[i])));
            const bool on = std::find(filters_.tags.begin(), filters_.tags.end(), tags[i]) != filters_.tags.end();
            if (checked != nullptr)
                checked->push_back(on);
            if (on && *selected == 0)
                *selected = static_cast<int>(i) + 1;
        }
        break;
    }
    default:
        for (int i = 0; i < static_cast<int>(Sort::count); ++i)
            options.push_back(addons_ && i == static_cast<int>(Sort::release) ? tr("By game") : sort_label(static_cast<Sort>(i)));
        *selected = static_cast<int>(filters_.sort);
        break;
    }
    return options;
}

std::string BrowseScreen::filter_value(int filter) const
{
    if (filter == kSavedFilters)
    {
        const long count = static_cast<long>(saved_here().size());
        return count ? trn(count, "{count} saved", "{count} saved") : std::string(tr("None yet"));
    }
    int selected = 0;
    std::vector<bool> checked;
    const std::vector<std::string> options = filter_options(filter, &selected, &checked);
    if (multiple(filter) && !checked.empty() && !checked[0])
    {
        // The ticked ones, as the browser's Select lists them; a saved filter's
        // values this catalogue doesn't offer, as they were saved.
        std::string out;
        for (std::size_t i = 1; i < options.size() && i < checked.size(); ++i)
            if (checked[i])
                out += (out.empty() ? "" : ", ") + options[i];
        if (out.empty())
            for (const std::string &value : filter == 0 ? filters_.sources : filter == 1 ? filters_.formats : filters_.tags)
                out += (out.empty() ? "" : ", ") + value;
        return out;
    }
    return selected >= 0 && selected < static_cast<int>(options.size())
               ? options[static_cast<std::size_t>(selected)]
               : std::string();
}

void BrowseScreen::choose(int filter, int option)
{
    if (filter == kSavedFilters)
    {
        const std::vector<const SavedFilter *> saved = saved_here();
        if (option == 0)
            start_naming();
        else if (option <= static_cast<int>(saved.size()))
            apply_saved(*saved[static_cast<std::size_t>(option - 1)]);
        return;
    }
    const std::vector<Game> &games = catalogue_games();
    if (addons_ && filter == 1) {
        const std::vector<std::string> ids{"", "expansion", "content-pack", "activation", "bundle"};
        filters_.addon_type = ids[std::clamp(option,0,4)]; refilter(); return;
    }
    switch (filter)
    {
    case 0:
    case 1:
    case 7:
    {
        // Ticks or unticks one; the first choice (All …) clears them.
        std::vector<std::string> ids;
        if (filter == 0)
            for (const auto &source : source_choices(games))
                ids.push_back(source.first);
        else
            ids = filter == 1 ? format_choices(games) : catalogue_tags(games);
        std::vector<std::string> &list = filter == 0 ? filters_.sources : filter == 1 ? filters_.formats : filters_.tags;
        if (option <= 0 || option > static_cast<int>(ids.size()))
            list.clear();
        else
        {
            const std::string &id = ids[static_cast<std::size_t>(option - 1)];
            const auto at = std::find(list.begin(), list.end(), id);
            if (at == list.end())
                list.push_back(id);
            else
                list.erase(at);
        }
        break;
    }
    case 2:
        filters_.region = kRegions[std::clamp(option, 0, 5)];
        break;
    case 3:
        filters_.size =
            static_cast<SizeFilter>(std::clamp(option, 0, static_cast<int>(SizeFilter::count) - 1));
        break;
    case 5:
        filters_.platform = option == 2 ? "ps4" : option == 1 ? "ps5" : "";
        break;
    case 6:
        filters_.hide_installed = option == 1;
        break;
    default:
        filters_.sort = static_cast<Sort>(std::clamp(option, 0, static_cast<int>(Sort::count) - 1));
        break;
    }
    index_ = 0;
    refilter();
}

void BrowseScreen::focus()
{
    search_mode_ = false;
    const bool first = !prefs_loaded_;
    load_prefs();
    if (first || catalog_serial_ != ctx_.store.state().catalog_serial)
        refilter();
}

void BrowseScreen::open_search_section()
{
    search_mode_ = true;
    start_search();
}

void BrowseScreen::start_search()
{
    area_ = Area::field;
    keyboard_open_ = true;
    keyboard_.enter();
    keyboard_.set_length(static_cast<int>(filters_.query.size()));
}

void BrowseScreen::set_query(const std::string &query)
{
    filters_.query = query;
    index_ = 0;
    refilter();
    keyboard_.set_length(static_cast<int>(filters_.query.size()));
}

void BrowseScreen::show_saved_filters()
{
    const int filters = static_cast<int>(filter_order().size());
    open_filter_ = kSavedFilters;
    picking_ = kSavedFilters;
    cn_sheet_ = true;
    cn_row_ = filters + 1;
    cn_values_ = true;
    cn_value_ = 0;
}

void BrowseScreen::return_to(const std::string &game_id)
{
    const std::vector<Game> &games = catalogue_games();
    for (int i = 0; i < static_cast<int>(results_.size()); ++i)
    {
        if (games[static_cast<std::size_t>(results_[static_cast<std::size_t>(i)])].id == game_id)
        {
            index_ = i;
            area_ = Area::grid;
            return;
        }
    }
}

void BrowseScreen::update_keyboard(const InputFrame &input, Feedback &feedback)
{
    const hui::ui::Event event = keyboard_.handle(input, feedback);
    if (naming_)
    {
        // Naming the filters: Done saves them under the name; Close doesn't.
        for (int i = 0; i < keyboard_.erased(); ++i)
            pop_character(saved_name_);
        saved_name_ += keyboard_.typed();
        if (event == hui::ui::Event::activated || event == hui::ui::Event::cancelled)
        {
            const std::size_t first = saved_name_.find_first_not_of(' ');
            const std::string name = first == std::string::npos ? std::string()
                                     : saved_name_.substr(first, saved_name_.find_last_not_of(' ') - first + 1);
            if (event == hui::ui::Event::activated && !name.empty())
                ctx_.store.change_saved_filters(saved_filter_body(name, addons_, filters_));
            keyboard_open_ = false;
            naming_ = false;
            feedback.play(event == hui::ui::Event::activated && !name.empty() ? hui::audio::Cue::select
                                                                              : hui::audio::Cue::modal_close);
        }
        return;
    }
    bool changed = false;
    for (int i = 0; i < keyboard_.erased(); ++i)
    {
        pop_character(filters_.query);
        changed = true;
    }
    if (!keyboard_.typed().empty())
    {
        filters_.query += keyboard_.typed();
        changed = true;
    }
    if (changed)
    {
        index_ = 0;
        refilter();
    }
    if (event == hui::ui::Event::activated || event == hui::ui::Event::cancelled)
    {
        keyboard_open_ = false;
        // Done goes to the results; back returns to the field.
        area_ = event == hui::ui::Event::activated && !results_.empty() ? Area::grid : Area::field;
        feedback.play(hui::audio::Cue::modal_close);
    }
}

Intent BrowseScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    const Snapshot &state = ctx_.store.state();
    if (catalog_serial_ != state.catalog_serial ||
        ((filters_.favourites || filters_.hide_installed) && favourites_serial_ != state.serial))
        refilter();

    // Circle on one game's add-ons returns to the list of games.
    if (focused && addons_ && !grouped() && input.is_pressed(Action::back) && !modal() && filters_.query.empty())
    {
        feedback.play(hui::audio::Cue::modal_close);
        leave_base();
        index_ = 0;
        refilter();
        return Intent{};
    }
    keyboard_.set_azerty(ctx_.azerty);
    keep_filters_in_range();
    return update_cinema(input, dt, feedback, focused);
}

void BrowseScreen::draw(Frame &frame, bool) const
{
    draw_cinema(frame);
}

std::vector<hui::ui::Hint> BrowseScreen::hints() const
{
    return cinema_hints();
}

} // namespace orbit
