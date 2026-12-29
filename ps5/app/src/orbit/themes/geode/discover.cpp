// Orbit Store TV app - Discover: featured art, latest releases and the full game grid.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/geode/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/geode/look.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace orbit::geode
{

namespace
{

// Refined Discover: a fixed hero above six covers, with 22px gutters.

} // namespace

DiscoverScreen::DiscoverScreen(Context &context) : DiscoverScreenIface(context)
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

} // namespace orbit::geode
