// Orbit Store TV app - Browse and Search in Crossbar: Filters and sort,
// Favourites as a folder, then the games; Search leads with the query.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/i18n.hpp"
#include "orbit/themes/geode/look.hpp"
#include "orbit/themes/geode/screens.hpp"

#include <algorithm>

namespace orbit::geode
{

namespace
{

// A filter's name and icon, by filter_options() index; filter_order() has the
// design's order, then Reset filters.
constexpr const char *kLabels[] = {/* i18n */ "Source", /* i18n */ "Format", /* i18n */ "Region",
                                   /* i18n */ "Download size", /* i18n */ "Sort by", /* i18n */ "Platform",
                                   /* i18n */ "Installed games", /* i18n */ "Tags"};
constexpr icons::Icon kIcons[] = {icons::Icon::cloud, icons::Icon::archive, icons::Icon::globe, icons::Icon::drive,
                                  icons::Icon::sort,  icons::Icon::ps,      icons::Icon::books, icons::Icon::spark};

// How many games have an option matching, for the Platform and Source menus.
template <typename Match> long games_with(const std::vector<Game> &games, Match match)
{
    return static_cast<long>(std::count_if(games.begin(), games.end(), [&](const Game &game)
                                           { return std::any_of(game.releases.begin(), game.releases.end(), match); }));
}

} // namespace

std::string BrowseScreen::saved_summary(const BrowseFilters &f) const
{
    std::vector<std::string> parts;
    if (!f.query.empty())
        parts.push_back("\xE2\x80\x9C" + f.query + "\xE2\x80\x9D");
    if (f.favourites)
        parts.push_back(tr("Favourites"));
    if (!f.platform.empty())
        parts.push_back(f.platform == "ps4" ? "PS4" : "PS5");
    ensure_choices_cache();
    const auto &sources = source_choices_cache_;
    for (const std::string &id : f.sources)
    {
        const auto at = std::find_if(sources.begin(), sources.end(), [&](const auto &s) { return s.first == id; });
        parts.push_back(at != sources.end() ? at->second : id);
    }
    parts.insert(parts.end(), f.formats.begin(), f.formats.end());
    for (const std::string &tag : f.tags)
        parts.push_back(tag_label(tag) != nullptr ? std::string(tr(tag_label(tag))) : tag);
    if (!f.addon_type.empty())
        parts.push_back(addon_type_label(f.addon_type));
    if (f.hide_installed)
        parts.push_back(tr("Hide installed"));
    if (!f.region.empty())
        parts.push_back(f.region == "unknown" ? std::string(tr("Unknown region")) : f.region);
    if (f.size != SizeFilter::any)
        parts.push_back(size_label(f.size));
    if (f.sort != Sort::release)
        parts.push_back(sort_label(f.sort));
    std::string out;
    for (const std::string &part : parts)
        out += (out.empty() ? "" : " \xC2\xB7 ") + part;
    return out.empty() ? std::string(tr("No filters")) : out;
}

// ---------------------------------------------------------------- Cinema

bool BrowseScreen::hints_high() const
{
    return keyboard_open_;
}

bool BrowseScreen::page(int step)
{
    // L1 and R1: All games and Favourites, then the next chapter.
    if (addons_ || search_mode_ || keyboard_open_ || cn_sheet_)
        return false;
    const bool favourites = step > 0;
    if (favourites == filters_.favourites || (favourites && !ctx_.store.state().paired))
        return false;
    filters_.favourites = favourites;
    index_ = 0;
    cn_at_ = 0;
    refilter();
    return true;
}

namespace
{
// The stage sits under the collection line and the filter line (higher in
// Search, which has no filters); the rows under it stop above the hints.
float cinema_stage_y(bool search)
{
    // Géode's Search sits lower, so the keyboard floats over a calmer screen.
    return search ? 330.0f : 300.0f; // under the filter line, which sits under the top bar
}
float cinema_rows_top(bool search)
{
    return cinema_stage_y(search) + cn::stage_height(cn::Stage{}.size) + 24.0f;
}
constexpr float kRowsBottom = 1000.0f;
// Géode's Browse: round filters, then a grid of eight squares and their names.
constexpr int kGridCols = 8;
constexpr float kGridTop = 625.0f, kGridGap = 24.0f, kGridTile = 194.0f;
constexpr float kGridPitch = kGridTile + 14.0f + 26.0f + 40.0f;
constexpr int kChips = 5; // All, PS5, PS4, Genre, Sort
} // namespace

bool BrowseScreen::atlas_grid() const
{
    return !search_mode_ && !addons_;
}

bool BrowseScreen::atlas_chip_on(int chip) const
{
    switch (chip)
    {
    case 0:
        return filters_.platform.empty();
    case 1:
        return filters_.platform == "ps5";
    case 2:
        return filters_.platform == "ps4";
    case 3:
        return !filters_.tags.empty();
    default:
        return filters_.sort != Sort::release;
    }
}

void BrowseScreen::atlas_chip(int chip, Intent &intent, Feedback &feedback)
{
    (void)intent;
    const auto open_values = [&](int filter)
    {
        const std::vector<int> order = filter_order();
        const auto at = std::find(order.begin(), order.end(), filter);
        if (at == order.end())
            return refuse(feedback, InputFrame{});
        cn_sheet_ = true;
        cn_row_ = static_cast<int>(at - order.begin());
        open_filter_ = filter;
        int selected = 0;
        filter_options(filter, &selected);
        cn_value_ = selected;
        cn_values_ = true;
        feedback.play(hui::audio::Cue::modal_open);
    };
    switch (chip)
    {
    case 0:
    case 1:
    case 2:
        filters_.platform = chip == 1 ? (filters_.platform == "ps5" ? "" : "ps5") : chip == 2 ? (filters_.platform == "ps4" ? "" : "ps4") : "";
        if (chip == 0)
            filters_ = BrowseFilters{};
        index_ = 0;
        cn_at_ = 0;
        refilter();
        feedback.play(hui::audio::Cue::select);
        break;
    case 3:
        open_values(!catalogue_tags(catalogue_games()).empty() ? 7 : 0);
        break;
    default:
        open_values(4);
        break;
    }
}

CinemaShelf BrowseScreen::cinema_shelf() const
{
    // The results as a grid, named as the collection line names them.
    CinemaShelf shelf;
    shelf.label = search_mode_ ? tr("Results") : filters_.favourites ? tr("Favourites") : filters_.narrowed() ? tr("Filtered") : tr(addons_ ? "All add-ons" : "All games");
    shelf.games = &results_;
    shelf.catalogue = &catalogue_games();
    shelf.grid = true;
    shelf.at = std::clamp(cn_at_, 0, std::max(0, static_cast<int>(results_.size()) - 1));
    return shelf;
}

Intent BrowseScreen::update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    cn_focused_ = focused;
    Intent intent;
    const Snapshot &state = ctx_.store.state();
    const bool floating = search_mode_ && !naming_;
    if (floating)
        xb::keyboard_look(keyboard_.style, true); // Crossbar's floating keys
    else
        cn::keyboard_look(keyboard_.style);
    keyboard_.set_azerty(ctx_.azerty);
    keyboard_.set_bounds(floating ? xb::keyboard_keys() : cn::keyboard_keys());
    const int count = static_cast<int>(results_.size());
    cn_at_ = std::clamp(cn_at_, 0, std::max(0, count - 1));
    const auto reset = [&]
    {
        // As Store's Reset filters.
        filters_ = BrowseFilters{};
        index_ = 0;
        cn_at_ = 0;
        refilter();
        feedback.play(hui::audio::Cue::select);
    };
    if (focused && keyboard_open_ && naming_)
        update_keyboard(input, feedback);
    else if (focused && keyboard_open_)
    {
        update_keyboard(input, feedback);
        if (!keyboard_open_)
            cn_at_ = 0;
    }
    else if (focused && cn_values_ && open_filter_ == kSavedFilters && input.is_pressed(Action::west))
    {
        if (delete_saved(cn_value_, feedback))
            cn_value_ = std::max(0, std::min(cn_value_, static_cast<int>(saved_here().size()) - 1));
        else
            refuse(feedback, input);
    }
    else if (focused && cn_values_)
    {
        // A filter's values, beside the rows.
        const int filter = open_filter_;
        int selected = 0;
        const int options = static_cast<int>(filter_options(filter, &selected).size());
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int to = cn_value_ + (input.nav == Direction::down ? 1 : -1);
            if (to >= 0 && to < options)
            {
                cn_value_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (filter == kSavedFilters && cn_value_ == 0 && !crossbar_values(filter).front().enabled)
            {
                refuse(feedback, input);
                return intent;
            }
            choose(filter, cn_value_);
            // Source and Format stay open for the next tick; an applied saved filter shows its results.
            cn_values_ = multiple(filter);
            if (filter == kSavedFilters && cn_value_ > 0)
                cn_sheet_ = false;
            cn_at_ = 0;
            feedback.play(multiple(filter) ? hui::audio::Cue::toggle : hui::audio::Cue::select);
        }
        else if (input.is_pressed(Action::back) || input.nav == Direction::left)
        {
            cn_values_ = false;
            feedback.play(hui::audio::Cue::back);
        }
    }
    else if (focused && cn_sheet_)
    {
        // Filters and sort, reset, and search without a separate chapter.
        const std::vector<int> order = filter_order();
        const int filters = static_cast<int>(order.size());
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int to = cn_row_ + (input.nav == Direction::down ? 1 : -1);
            if (to >= 0 && to < filters + 3)
            {
                cn_row_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm) || (input.nav == Direction::right && (cn_row_ < filters || cn_row_ == filters + 1)))
        {
            if (cn_row_ < filters)
            {
                int selected = 0;
                open_filter_ = order[static_cast<std::size_t>(cn_row_)];
                filter_options(open_filter_, &selected);
                cn_value_ = selected;
                cn_values_ = true;
                feedback.play(hui::audio::Cue::modal_open);
            }
            else if (cn_row_ == filters + 1)
            {
                if (!state.paired)
                    refuse(feedback, input);
                else
                {
                    open_filter_ = kSavedFilters;
                    cn_value_ = 0;
                    cn_values_ = true;
                    feedback.play(hui::audio::Cue::modal_open);
                }
            }
            else if (cn_row_ == filters + 2)
            {
                cn_sheet_ = false;
                start_search();
                feedback.play(hui::audio::Cue::modal_open);
            }
            else if (filters_.narrowed() || filters_.favourites || !filters_.query.empty())
                reset();
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::back) || input.is_pressed(Action::west))
        {
            cn_sheet_ = false;
            feedback.play(hui::audio::Cue::modal_close);
        }
    }
    else if (focused && atlas_grid())
    {
        // Géode's Browse: the round filters, then the grid of eight.
        if (count == 0)
            at_chips_ = true;
        const int at = std::clamp(cn_at_, 0, std::max(0, count - 1));
        if (at_chips_)
        {
            if (input.nav == Direction::left || input.nav == Direction::right)
            {
                const int to = chip_ + (input.nav == Direction::right ? 1 : -1);
                if (to >= 0 && to < kChips)
                {
                    chip_ = to;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.nav == Direction::down)
            {
                if (count > 0)
                {
                    at_chips_ = false;
                    cn_at_ = std::min(at, kGridCols - 1);
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.nav == Direction::up)
                intent.kind = Intent::Kind::top_bar;
            else if (input.is_pressed(Action::confirm))
                atlas_chip(chip_, intent, feedback);
            else if (input.is_pressed(Action::west))
            {
                cn_sheet_ = true;
                cn_row_ = 0;
                feedback.play(hui::audio::Cue::modal_open);
            }
        }
        else
        {
            const Game &game = catalogue_games()[static_cast<std::size_t>(results_[static_cast<std::size_t>(at)])];
            if (input.is_pressed(Action::west))
            {
                cn_sheet_ = true;
                cn_row_ = 0;
                feedback.play(hui::audio::Cue::modal_open);
            }
            else if (input.nav == Direction::left || input.nav == Direction::right)
            {
                const int to = at + (input.nav == Direction::right ? 1 : -1);
                if (to >= 0 && to < count && to / kGridCols == at / kGridCols)
                {
                    cn_at_ = to;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.nav == Direction::down)
            {
                if (at / kGridCols < (count - 1) / kGridCols)
                {
                    cn_at_ = std::min(count - 1, at + kGridCols);
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.nav == Direction::up)
            {
                if (at >= kGridCols)
                {
                    cn_at_ = at - kGridCols;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                {
                    at_chips_ = true;
                    feedback.play(hui::audio::Cue::focus);
                }
            }
            else if (input.is_pressed(Action::confirm))
            {
                feedback.play(hui::audio::Cue::select);
                intent.kind = Intent::Kind::open_game;
                intent.id = game.id;
            }
            else if (input.is_pressed(Action::north))
            {
                if (!apps_ && state.paired && state.link == Link::online && !ctx_.store.favourite_action().busy)
                {
                    ctx_.store.set_favourite(game.id, !state.favourite(game.id));
                    feedback.play(hui::audio::Cue::toggle);
                }
                else
                    refuse(feedback, input);
            }
        }
    }
    else if (focused)
    {
        const Game *game = count > 0 ? &catalogue_games()[static_cast<std::size_t>(results_[static_cast<std::size_t>(cn_at_)])] : nullptr;
        if (input.is_pressed(Action::west) || (game == nullptr && input.is_pressed(Action::confirm)))
        {
            // Square: the filters (Browse) or the keyboard (Search); with no
            // results, Cross does the same as the screen's button.
            if (search_mode_)
            {
                feedback.play(hui::audio::Cue::modal_open);
                start_search();
            }
            else if (game == nullptr && input.is_pressed(Action::confirm))
            {
                if (filters_.narrowed())
                    reset();
                else
                    refuse(feedback, input);
            }
            else
            {
                cn_sheet_ = true;
                cn_row_ = 0;
                feedback.play(hui::audio::Cue::modal_open);
            }
        }
        else if (game != nullptr && input.nav != Direction::none)
        {
            // Along a line of results, or to the line above or below.
            std::vector<CinemaShelf> shelves{cinema_shelf()};
            int shelf = 0;
            if (cinema_rows_move(shelves, shelf, input.nav))
            {
                cn_at_ = shelves.front().at;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (input.nav == Direction::up)
                intent.kind = Intent::Kind::top_bar;
            else
                refuse(feedback, input);
        }
        else if (game == nullptr && input.nav == Direction::up)
            intent.kind = Intent::Kind::top_bar;
        else if (game != nullptr && input.is_pressed(Action::confirm))
        {
            feedback.play(hui::audio::Cue::select);
            intent.kind = Intent::Kind::open_game;
            intent.id = game->id;
        }
        else if (game != nullptr && input.is_pressed(Action::north))
        {
            if (!addons_ && state.paired && state.link == Link::online && !ctx_.store.favourite_action().busy)
            {
                ctx_.store.set_favourite(game->id, !state.favourite(game->id));
                feedback.play(hui::audio::Cue::toggle);
            }
            else
                refuse(feedback, input);
        }
    }
    keyboard_.set_active(keyboard_open_);
    keyboard_.update(dt);
    keyboard_in_.target = keyboard_open_ ? 1.0f : 0.0f;
    keyboard_in_.update(dt, 14.0f);
    cn_sheet_in_.target = cn_sheet_ ? 1.0f : 0.0f;
    cn_sheet_in_.update(dt, 16.0f);
    if (!results_.empty() && atlas_grid())
        cn_offset_.target = static_cast<float>(std::clamp(cn_at_, 0, static_cast<int>(results_.size()) - 1) / kGridCols) * kGridPitch;
    else if (!results_.empty())
        cn_offset_.target = cinema_rows_offset({cinema_shelf()}, 0, kRowsBottom - cinema_rows_top(search_mode_));
    cn_offset_.update(dt, 14.0f);
    return intent;
}

void BrowseScreen::draw_cinema(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const ui::Type &type = ctx_.type;
    const int count = static_cast<int>(results_.size());
    const std::string games = trn(static_cast<long>(count), addons_ && !grouped() ? "{count} add-on" : "{count} game", addons_ && !grouped() ? "{count} add-ons" : "{count} games");
    if (naming_ && keyboard_open_)
    {
        // Naming the filters to save: the name written large over the keys.
        cn::backdrop(ctx_, list, nullptr, cn::Veil::dark);
        cn::draw_keyboard(ctx_, frame, keyboard_, tr("Name these filters"), saved_name_, tr("type a name"), false);
        return;
    }
    const bool floating_keys = search_mode_;
    if (search_mode_ && keyboard_open_ && !floating_keys)
    {
        // Search: the query written large, the results strip under it, the keys below.
        cn::backdrop(ctx_, list, nullptr, cn::Veil::dark);
        if (count > 0 && !filters_.query.empty())
            cinema_strip(ctx_, list, results_, -1, tr("Results"), &catalogue_games());
        cn::draw_keyboard(ctx_, frame, keyboard_,
                          filters_.query.empty() ? std::string(tr(addons_ ? "Search add-ons or base games" : "Search games or title ID")) : std::string(tr("Search")) + " \xC2\xB7 " + games,
                          filters_.query, tr(addons_ ? "Search add-ons or base games" : "Search games or title ID"), false);
        return;
    }
    const Game *game = count > 0 ? &catalogue_games()[static_cast<std::size_t>(results_[static_cast<std::size_t>(std::clamp(cn_at_, 0, count - 1))])] : nullptr;
    const bool grid = atlas_grid();
    cn::backdrop(ctx_, list, grid ? nullptr : game, grid ? cn::Veil::plain : game != nullptr ? cn::Veil::hero : cn::Veil::dark);
    // The collection: the search, or All games / Favourites (filtered or not).
    std::string name;
    if (search_mode_)
        name = (filters_.query.empty() ? std::string(tr("Search")) : "\xE2\x80\x9C" + filters_.query + "\xE2\x80\x9D") + " \xC2\xB7 " + games;
    else if (filters_.favourites)
        name = std::string(tr("Favourites")) + " \xC2\xB7 " + i18n::count(count);
    else
        name = std::string(filters_.narrowed() ? tr("Filtered") : tr(addons_ ? "All add-ons" : "All games")) + " \xC2\xB7 " + i18n::count(count);
    if (!grid && search_mode_)
        cn::collection(ctx_, list, name, 0, 1, 254.0f);
    if (!search_mode_ && !grid)
    {
        // The filter line: what's applied, and Reset filters beside it.
        const auto chip = [&](float x, icons::Icon icon, std::string_view text)
        {
            const float w = 18.0f + 20.0f + 10.0f + type.regular.measure(text, 19.0f) + 18.0f;
            list.rounded_rect({x, 214.0f, w, 48.4f}, 24.2f, ui::Color::rgb(0xf7f3ec, 0.1f));
            icons::draw(list, icon, x + 18.0f + 10.0f, 214.0f + 24.2f, 20.0f, cn::kInk, 1.8f);
            ui::text(list, type.regular, text, x + 18.0f + 20.0f + 10.0f, 214.0f + 24.2f + 19.0f * 0.35f, 19.0f, cn::kInk);
            return w;
        };
        const float w = chip(100.0f, icons::Icon::filter, crossbar_summary());
        if (filters_.narrowed())
            chip(100.0f + w + 12.0f, icons::Icon::refresh, tr("Reset filters"));
    }
    if (grid)
        draw_atlas_grid(frame);
    else if (game == nullptr)
    {
        // Nothing to show: say why, and offer the way out.
        cn::Hero empty;
        empty.kicker = name;
        empty.size = 110.0f;
        empty.y = 380.0f;
        if (filters_.favourites && state.favourites.empty())
        {
            empty.title = tr("No favourites yet");
            empty.body = tr("Add favourites from a game\xE2\x80\x99s page.");
        }
        else
        {
            empty.title = tr(addons_ ? "No add-ons match these filters." : "No games found");
            empty.body = tr("Try another name, title ID or filter.");
            if (search_mode_)
                empty.buttons = {cn::button(tr("Edit search"), icons::Icon::search, true)};
            else if (filters_.narrowed())
                empty.buttons = {cn::button(tr("Reset filters"), icons::Icon::refresh, true)};
            for (cn::Button &b : empty.buttons)
                b.focus = true;
        }
        cn::draw_hero(ctx_, list, empty);
    }
    else
    {
        // The stage names the focused result; the results run under it in rows.
        list.push_opacity(1.0f - cn_sheet_in_.value);
        cn::draw_stage(ctx_, list, cinema_stage(*game, false, cinema_stage_y(search_mode_)));
        list.pop_opacity();
        draw_cinema_rows(ctx_, list, {cinema_shelf()}, 0, cinema_rows_top(search_mode_), kRowsBottom, cn_offset_.value, cn_focused_ && !cn_sheet_);
    }
    if (cn_sheet_in_.value > 0.01f)
    {
        // Filters and sort: the rows on the left, a filter's values on the right.
        hui::gfx::DrawList &over = frame.overlay;
        over.push_opacity(cn_sheet_in_.value);
        const float top = cn::draw_sheet(over, 850.0f) + 44.0f;
        cn::kick(ctx_, over, 100.0f, top, std::string(tr("Filters and sort")) + " \xC2\xB7 " + games);
        std::vector<cn::Row> rows;
        const std::vector<int> order = filter_order();
        for (int filter : order)
        {
            cn::Row row;
            row.icon = kIcons[filter];
            row.title = tr(addons_ && filter == 1 ? "Type" : kLabels[filter]);
            row.value = filter == 4 && filters_.sort == Sort::release ? std::string(tr(addons_ ? "By game" : "Newest first")) : filter_value(filter);
            rows.push_back(std::move(row));
        }
        cn::Row reset;
        reset.icon = icons::Icon::refresh;
        reset.title = tr("Reset filters");
        reset.off = !(filters_.narrowed() || filters_.favourites || !filters_.query.empty());
        rows.push_back(reset);
        cn::Row saved;
        saved.icon = icons::Icon::star;
        saved.title = tr("Saved filters");
        saved.value = filter_value(kSavedFilters);
        saved.off = !state.paired;
        rows.push_back(saved);
        cn::Row search;
        search.icon = icons::Icon::search;
        search.title = tr("Search");
        search.value = filters_.query;
        rows.push_back(search);
        // Tags and Installed games make the sheet longer than the screen: it
        // scrolls to keep the focused row above the hints, as Settings' rows do.
        const float rows_top = top + 25.6f + 10.0f;
        const std::vector<cn::Row> before(rows.begin(), rows.begin() + std::min<int>(cn_row_ + 1, static_cast<int>(rows.size())));
        const float shift = std::max(0.0f, cn::draw_rows(ctx_, nullptr, 100.0f, rows_top, 700.0f, before, -1) - 1000.0f);
        over.push_clip({0.0f, rows_top - 4.0f, 840.0f, 1004.0f - rows_top});
        cn::draw_rows(ctx_, &over, 100.0f, rows_top - shift, 700.0f, rows, cn_row_);
        over.pop_clip();
        if (cn_values_ && open_filter_ >= 0)
        {
            const int filter = open_filter_;
            const std::vector<xb::MenuItem> values = crossbar_values(filter);
            std::vector<cn::Card> cards;
            for (int i = 0; i < static_cast<int>(values.size()); ++i)
            {
                cn::Card card;
                card.title = values[static_cast<std::size_t>(i)].label;
                card.sub = values[static_cast<std::size_t>(i)].sub;
                card.chosen = values[static_cast<std::size_t>(i)].checked;
                card.focus = i == cn_value_;
                cards.push_back(std::move(card));
            }
            // A long list shows the part round the focus.
            const int first = std::clamp(cn_value_ - 3, 0, std::max(0, static_cast<int>(cards.size()) - 6));
            std::vector<cn::Card> shown(cards.begin() + first, cards.begin() + std::min<int>(static_cast<int>(cards.size()), first + 6));
            cn::kick(ctx_, over, 860.0f, top, filter == kSavedFilters ? tr("Saved filters") : tr(addons_ && filter == 1 ? "Type" : kLabels[filter]));
            cn::draw_cards(ctx_, &over, 860.0f, top + 25.6f + 18.0f, 960.0f, shown, 1);
        }
        over.pop_opacity();
    }
    if (floating_keys && keyboard_open_)
        xb::draw_keyboard(ctx_, frame, keyboard_, tr("Search"), filters_.query, false, keyboard_in_.value);
}

void BrowseScreen::draw_atlas_grid(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const ui::Type &type = ctx_.type;
    const int count = static_cast<int>(results_.size());
    const bool live = cn_focused_ && !cn_sheet_ && !keyboard_open_;
    list.push_opacity(1.0f - cn_sheet_in_.value); // the filters' sheet covers the grid
    struct Chip
    {
        const char *label;
        icons::Icon icon;
        const char *text;
    };
    const Chip chips[kChips] = {{"All", icons::Icon::grid, nullptr},   {"PS5", icons::Icon::ps, "PS5"},
                                {"PS4", icons::Icon::ps, "PS4"},
                                {"Genre", icons::Icon::layers, nullptr}, {"Sort", icons::Icon::sort, nullptr}};
    const float x0 = 100.0f + (1720.0f - (kChips * 100.0f + (kChips - 1) * 50.0f)) * 0.5f;
    for (int i = 0; i < kChips; ++i)
    {
        const float cx = x0 + static_cast<float>(i) * 150.0f + 50.0f, cy = 363.0f;
        const bool on = atlas_chip_on(i);
        const bool focus = live && at_chips_ && i == chip_;
        list.push_opacity(1.0f);
        list.circle(cx, cy, 44.0f, ui::Color::rgb(0xffffff, on ? 0.16f : 0.1f));
        if (focus)
            list.bordered_rect({cx - 44.0f, cy - 44.0f, 88.0f, 88.0f}, 44.0f, ui::Color{0, 0, 0, 0}, 3.0f, ui::Color::rgb(0x5fe0c8));
        if (chips[i].text != nullptr)
            ui::text(list, type.semibold, chips[i].text, cx, cy + 24.0f * 0.35f, 24.0f, cn::kInk, ui::Align::center);
        else
            icons::draw(list, chips[i].icon, cx, cy, 40.0f, cn::kInk, 1.8f);
        ui::text(list, on || focus ? type.semibold : type.regular, tr(chips[i].label), cx, 437.0f, 20.0f,
                 on || focus ? cn::kInk : cn::kInk.with_alpha(0.75f), ui::Align::center);
        list.pop_opacity();
    }
    const std::string total = apps_ ? i18n::count(count) + " " + std::string(tr("Apps")) : trn(static_cast<long>(count), "{count} game", "{count} games");
    hui::ui::text(list, type.semibold, hui::ui::upper(total), 1820.0f, 436.0f, 18.0f, cn::kInk.with_alpha(0.55f), ui::Align::right, 18.0f * 0.14f);
    if (count == 0)
    {
        ui::text(list, type.semibold, tr(apps_ ? "No apps yet" : "No games found"), 960.0f, 700.0f, 34.0f, cn::kInk, ui::Align::center);
        ui::text(list, type.regular, tr("Try another name, title ID or filter."), 960.0f, 750.0f, 22.0f, cn::kInk.with_alpha(0.6f), ui::Align::center);
        list.pop_opacity();
        return;
    }
    const float off = cn_offset_.value;
    list.push_clip({0.0f, 560.0f, 1920.0f, 520.0f});
    const int at = std::clamp(cn_at_, 0, count - 1);
    for (int g = 0; g < count; ++g)
    {
        const float y = kGridTop + static_cast<float>(g / kGridCols) * kGridPitch - off;
        if (y + kGridPitch < 560.0f)
            continue;
        if (y > 1080.0f)
            break;
        const float x = 100.0f + static_cast<float>(g % kGridCols) * (kGridTile + kGridGap);
        const Game &game = catalogue_games()[static_cast<std::size_t>(results_[static_cast<std::size_t>(g)])];
        cn::Still still;
        still.game = &game;
        still.cover = true;
        const CollectionState gs = game_state(game, state.jobs, state.library_games());
        if (gs.kind == CollectionState::Kind::library || gs.kind == CollectionState::Kind::related)
            still.installed = true;
        else if (gs.label != nullptr && gs.label[0] != '\0')
            still.badge = tr(gs.label);
        const ui::Rect r{x, y, kGridTile, kGridTile};
        cn::draw_tile(ctx_, list, still, r);
        const bool focus = live && !at_chips_ && g == at;
        if (focus)
            list.bordered_rect(r.inset(-5.0f), 29.0f, ui::Color{0, 0, 0, 0}, 3.0f, cn::kInk); // the art's 24 px corner + the 5 px gap
        ui::text_fit(list, focus ? type.semibold : type.regular, game.title, x, y + kGridTile + 14.0f + 20.0f, 20.0f, kGridTile,
                     focus ? cn::kInk : cn::kInk.with_alpha(0.75f));
    }
    list.pop_clip();
    // The bottom fades under the hints; a thin bar tells where the grid is.
    list.gradient_rect({0.0f, 910.0f, 1920.0f, 170.0f}, 0.0f, ui::Color::rgb(0x07081a, 0.0f), ui::Color::rgb(0x07081a, 0.96f));
    const int lines = (count + kGridCols - 1) / kGridCols;
    if (lines > 1)
    {
        const float track = 234.0f, thumb = std::max(40.0f, track * 1.3f / static_cast<float>(lines));
        const float t = static_cast<float>(at / kGridCols) / static_cast<float>(lines - 1);
        list.rounded_rect({1858.0f, kGridTop, 6.0f, track}, 3.0f, ui::Color::rgb(0xffffff, 0.12f));
        list.rounded_rect({1858.0f, kGridTop + (track - thumb) * t, 6.0f, thumb}, 3.0f, ui::Color::rgb(0xffffff, 0.7f));
    }
    list.pop_opacity();
}

std::vector<hui::ui::Hint> BrowseScreen::cinema_hints() const
{
    if (keyboard_open_)
        return {{hui::ui::Button::square, tr("Delete")}, {hui::ui::Button::triangle, tr("Space")}, {hui::ui::Button::circle, tr("Close")}};
    if (cn_values_ && open_filter_ == kSavedFilters && cn_value_ > 0)
        return {{hui::ui::Button::cross, tr("Apply")}, {hui::ui::Button::square, tr("Delete")}, {hui::ui::Button::circle, tr("Back")}};
    if (cn_values_)
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Back")}};
    if (cn_sheet_)
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Close")}};
    const Snapshot &state = ctx_.store.state();
    if (atlas_grid() && (at_chips_ || results_.empty()))
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::square, tr("Filters and sort")}};
    if (results_.empty())
        return search_mode_ ? std::vector<hui::ui::Hint>{{hui::ui::Button::square, tr("Edit search")}}
                            : std::vector<hui::ui::Hint>{{hui::ui::Button::square, tr("Filters and sort")},
                                                         {hui::ui::Button::l1, tr("Sections"), hui::ui::Button::r1}};
    const Game &game = catalogue_games()[static_cast<std::size_t>(results_[static_cast<std::size_t>(std::clamp(cn_at_, 0, static_cast<int>(results_.size()) - 1))])];
    std::vector<hui::ui::Hint> hints{{hui::ui::Button::cross, tr(addons_ ? "Open" : "Open game")},
                                     {hui::ui::Button::square, search_mode_ ? tr("Edit search") : tr("Filters and sort")}};
    if (state.paired && !addons_)
        hints.push_back({hui::ui::Button::triangle, state.favourite(game.id) ? tr("Remove from favourites") : tr("Favourite")});
    if (!search_mode_)
        hints.push_back({hui::ui::Button::l1, tr("Sections"), hui::ui::Button::r1});
    return hints;
}

std::string BrowseScreen::crossbar_summary() const
{
    // The Filters and sort row: the platform, source and order, or what is
    // applied and how many games match.
    const std::string sort = filters_.sort == Sort::release ? std::string(tr(addons_ ? "By game" : "Newest first")) : filter_value(4);
    if (!filters_.narrowed())
        return filter_value(5) + " \xC2\xB7 " + filter_value(0) + " \xC2\xB7 " + sort;
    std::string out;
    for (int filter : filter_order())
    {
        int selected = 0;
        const std::vector<std::string> options = filter_options(filter, &selected);
        if (filter != 4 && selected > 0 && selected < static_cast<int>(options.size()))
            out += (filter == 6 ? std::string(tr("Installed games hidden")) : filter_value(filter)) + " \xC2\xB7 ";
    }
    return out + sort + " \xC2\xB7 " + trn(static_cast<long>(results_.size()), addons_ && !grouped() ? "{count} add-on" : "{count} game", addons_ && !grouped() ? "{count} add-ons" : "{count} games");
}

std::vector<xb::MenuItem> BrowseScreen::crossbar_values(int filter) const
{
    if (filter == kSavedFilters)
    {
        // Save these filters (what is set now), then each saved one with what it keeps.
        std::vector<xb::MenuItem> items;
        const bool set = filters_.narrowed() || filters_.favourites || !filters_.query.empty();
        items.push_back(xb::action(icons::Icon::star, tr("Save these filters"), set && !ctx_.store.saved_filters_action().busy));
        items.back().sub = set ? saved_summary(filters_) : std::string(tr("Choose some filters or a search first."));
        for (const SavedFilter *saved : saved_here())
            items.push_back(xb::choice(saved->name, false, saved_summary(saved->filters)));
        return items;
    }
    int selected = 0;
    std::vector<bool> checked;
    const std::vector<std::string> options = filter_options(filter, &selected, &checked);
    const std::vector<Game> &games = catalogue_games();
    const auto &sources = source_choices_cache_; // filter_options() just refreshed it for catalog_serial_
    std::vector<xb::MenuItem> items;
    for (int i = 0; i < static_cast<int>(options.size()); ++i)
    {
        // Platform and Source say how many games each one has.
        std::string sub;
        if (i > 0 && filter == 5)
        {
            const std::string platform = i == 1 ? "ps5" : "ps4";
            sub = trn(games_with(games, [&](const Release &r) { return r.platform == platform; }), addons_ && !grouped() ? "{count} add-on" : "{count} game", addons_ && !grouped() ? "{count} add-ons" : "{count} games");
        }
        else if (i > 0 && filter == 0 && i <= static_cast<int>(sources.size()))
        {
            const std::string &id = sources[static_cast<std::size_t>(i - 1)].first;
            sub = trn(games_with(games, [&](const Release &r) { return r.source_id == id; }), addons_ && !grouped() ? "{count} add-on" : "{count} game", addons_ && !grouped() ? "{count} add-ons" : "{count} games");
        }
        // Source and Format tick several: boxes rather than radios.
        items.push_back(xb::choice(options[static_cast<std::size_t>(i)],
                                   multiple(filter) ? i < static_cast<int>(checked.size()) && checked[static_cast<std::size_t>(i)] : i == selected,
                                   sub));
        items.back().box = multiple(filter);
    }
    return items;
}

} // namespace orbit::geode
