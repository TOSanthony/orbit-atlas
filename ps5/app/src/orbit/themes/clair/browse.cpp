// Orbit Store TV app - Clair's Boutique: state/input (browse_looks.cpp owns drawing).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>

namespace orbit::clair
{
namespace
{
// Matches browse_looks.cpp's kSubTabs labels (kept in step by hand: both are the
// locked mockup's own 4 pill names).
const char *sub_tab_label(int id)
{
    switch (id)
    {
    case BrowseScreen::kExplorer:
        return "Explorer";
    case BrowseScreen::kParcourir:
        return "Browse";
    case BrowseScreen::kFavoris:
        return "Favourites";
    default:
        return "Search";
    }
}
} // namespace

Intent BrowseScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    (void)dt;
    if (!focused)
        return {};
    if (zone_ == Zone::pills)
    {
        if (input.nav == Direction::left)
        {
            if (sub_tab_ > 0)
                --sub_tab_;
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::right)
        {
            if (sub_tab_ < kSubTabCount - 1)
                ++sub_tab_;
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::down)
        {
            zone_ = Zone::content;
        }
        else if ((input.pressed & hui::action_bit(Action::confirm)) != 0)
        {
            feedback.play(hui::audio::Cue::select);
            // The mockup's own tiles carry no visible text; a name only shows as a
            // toast on selection (showToast in the reference HTML).
            Intent intent;
            intent.toast = tr(sub_tab_label(sub_tab_));
            return intent;
        }
        return {};
    }

    // Zone::content: only Explorer has anything to move across so far.
    if (sub_tab_ != kExplorer)
    {
        if (input.nav == Direction::up)
            zone_ = Zone::pills;
        return {};
    }
    const std::vector<ExplorerRow> rows = explorer_rows();
    if (rows.empty())
        return {};
    explorer_row_ = std::clamp(explorer_row_, 0, static_cast<int>(rows.size()) - 1);
    const int cols = static_cast<int>(rows[static_cast<std::size_t>(explorer_row_)].cells.size());
    explorer_col_ = std::clamp(explorer_col_, 0, std::max(0, cols - 1));
    if (input.nav == Direction::up)
    {
        if (explorer_row_ > 0)
        {
            --explorer_row_;
            const int new_cols = static_cast<int>(rows[static_cast<std::size_t>(explorer_row_)].cells.size());
            explorer_col_ = std::clamp(explorer_col_, 0, std::max(0, new_cols - 1));
        }
        else
            zone_ = Zone::pills;
    }
    else if (input.nav == Direction::down)
    {
        if (explorer_row_ < static_cast<int>(rows.size()) - 1)
        {
            ++explorer_row_;
            const int new_cols = static_cast<int>(rows[static_cast<std::size_t>(explorer_row_)].cells.size());
            explorer_col_ = std::clamp(explorer_col_, 0, std::max(0, new_cols - 1));
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::left)
    {
        if (explorer_col_ > 0)
            --explorer_col_;
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::right)
    {
        if (explorer_col_ < cols - 1)
            ++explorer_col_;
        else
            refuse(feedback, input);
    }
    else if ((input.pressed & hui::action_bit(Action::confirm)) != 0)
    {
        // The catalogue tiles don't open a filtered "Voir tout" view yet (pending);
        // as in the mockup, the tile carries no visible text, so its name only
        // shows here, as a toast, once it's actually selected.
        feedback.play(hui::audio::Cue::select);
        Intent intent;
        const ExplorerCell &cell = rows[static_cast<std::size_t>(explorer_row_)]
                                       .cells[static_cast<std::size_t>(explorer_col_)];
        intent.toast = cell.label;
        return intent;
    }
    return {};
}

std::vector<hui::ui::Hint> BrowseScreen::hints() const
{
    using hui::ui::Button;
    if (zone_ == Zone::pills || sub_tab_ == kExplorer)
        return {{Button::cross, tr("Select")}, {Button::l1, tr("Tabs"), Button::r1}};
    return {{Button::circle, tr("Back")}, {Button::l1, tr("Tabs"), Button::r1}};
}

} // namespace orbit::clair
