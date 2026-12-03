// Orbit Store TV app - Discover: featured art, latest releases and the full game grid.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/look.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace orbit
{

namespace
{

// Refined Discover: a fixed hero above six covers, with 22px gutters.
constexpr int kColumns = 6;
constexpr float kGridRowStep = 338.0f;
constexpr float kFirstRail = 615.0f;  // first rail's heading baseline
constexpr float kRailPitch = 420.0f;  // heading to heading
constexpr float kCoversBelow = 27.0f; // heading baseline to the covers

} // namespace

std::vector<std::string> discover_first_games(const Snapshot &state, std::string_view today)
{
    constexpr std::size_t kVisible = 7; // six covers and the edge of the next
    std::vector<int> first = newly_added_games(state.games);
    if (first.empty())
        first = latest_games(state.games, today);
    if (first.empty())
    {
        BrowseFilters all;
        all.sort = Sort::size_desc;
        all.with_apps = true;
        first = browse(state.games, all, {});
    }
    std::vector<std::string> ids;
    for (std::size_t i = 0; i < first.size() && i < kVisible; ++i)
        ids.push_back(state.games[static_cast<std::size_t>(first[i])].id);
    return ids;
}

DiscoverScreen::DiscoverScreen(Context &context) : Screen(context)
{
    hero_in_.snap(1.0f);
}

void DiscoverScreen::rebuild()
{
    const Snapshot &state = ctx_.store.state();
    catalog_serial_ = state.catalog_serial;
    rails_.clear();
    Rail added;
    added.title = tr("New");
    added.games = newly_added_games(state.games);
    if (!added.games.empty())
        rails_.push_back(std::move(added));
    Rail latest;
    latest.title = tr("Latest releases");
    latest.note = tr("Newest first");
    latest.games = latest_games(state.games, ctx_.today);
    if (!latest.games.empty())
        rails_.push_back(std::move(latest));
    Rail all;
    all.title = tr("All games");
    all.grid = true;
    BrowseFilters all_filters;
    all_filters.sort = Sort::size_desc;
    all.games = browse(state.games, all_filters, {});
    all_games_ = all.games;
    if (!all.games.empty())
        rails_.push_back(std::move(all));

    columns_.resize(rails_.size(), 0);
    rail_scroll_.resize(rails_.size());
    tile_focus_.resize(rails_.size());
    for (std::size_t r = 0; r < rails_.size(); ++r)
    {
        columns_[r] =
            std::clamp(columns_[r], 0, std::max(0, static_cast<int>(rails_[r].games.size()) - 1));
        tile_focus_[r].assign(rails_[r].games.size(), 0.0f);
    }
    row_ = std::min(row_, static_cast<int>(rails_.size()));
    if (state.game(featured_) == nullptr)
    {
        featured_ = rails_.empty() || rails_[0].games.empty()
                        ? std::string()
                        : state.games[static_cast<std::size_t>(rails_[0].games[0])].id;
        hero_in_.snap(1.0f);
    }
}

const Game *DiscoverScreen::game_at(int row, int column) const
{
    if (row < 1 || row > static_cast<int>(rails_.size()))
        return nullptr;
    const Rail &rail = rails_[static_cast<std::size_t>(row - 1)];
    if (column < 0 || column >= static_cast<int>(rail.games.size()))
        return nullptr;
    const std::vector<Game> &games = ctx_.store.state().games;
    const int index = rail.games[static_cast<std::size_t>(column)];
    return index >= 0 && index < static_cast<int>(games.size())
               ? &games[static_cast<std::size_t>(index)]
               : nullptr;
}

float DiscoverScreen::row_top(int row) const
{
    if (rails_.empty() || row <= 0)
        return 0.0f;
    if (row < static_cast<int>(rails_.size()))
        return kRailPitch * static_cast<float>(row - 1);
    const float top = kFirstRail + kRailPitch * static_cast<float>(rails_.size() - 1) + kCoversBelow;
    const int rows = (static_cast<int>(rails_.back().games.size()) + kColumns - 1) / kColumns;
    const float bottom = top + static_cast<float>(rows) * kGridRowStep;
    const float wanted = top + static_cast<float>(columns_.back() / kColumns) * kGridRowStep - 308.0f;
    return std::clamp(wanted, 0.0f, std::max(0.0f, bottom - 980.0f));
}

void DiscoverScreen::focus()
{
    if (catalog_serial_ != ctx_.store.state().catalog_serial)
        rebuild();
}

void DiscoverScreen::return_to(const std::string &)
{
    // The focus stays where the game was opened from.
}

Intent DiscoverScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    return update_geode(input, dt, feedback, focused);
}

void DiscoverScreen::draw(Frame &frame, bool) const
{
    draw_geode(frame);
}

std::vector<hui::ui::Hint> DiscoverScreen::hints() const
{
    return geode_hints();
}

} // namespace orbit
