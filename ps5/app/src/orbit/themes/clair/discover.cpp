// Orbit Store TV app - Clair's Accueil: a carousel of the newest games, a
// static detail cell and 3 pages of 4 decorative stat cards.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>

namespace orbit::clair
{

DiscoverScreen::DiscoverScreen(Context &context) : DiscoverScreenIface(context)
{
}

void DiscoverScreen::rebuild()
{
    const Snapshot &state = ctx_.store.state();
    catalog_serial_ = state.catalog_serial;
    std::vector<std::pair<std::string, int>> added;
    for (std::size_t i = 0; i < state.games.size(); ++i)
    {
        const Game &game = state.games[i];
        if (game_category(game) != Category::game)
            continue; // Applications (homebrew) aren't in the carousel
        if (game.platform == "ps4" && state.system.ps4_hidden)
            continue;
        std::string when;
        for (const Release &release : game.releases)
            when = std::max(when, release.added_at);
        added.emplace_back(when, static_cast<int>(i));
    }
    std::stable_sort(added.begin(), added.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    covers_.clear();
    for (std::size_t i = 0; i < added.size() && i < static_cast<std::size_t>(kCoverCount); ++i)
        covers_.push_back(added[i].second);
    cover_idx_ = covers_.empty() ? 0 : std::clamp(cover_idx_, 0, static_cast<int>(covers_.size()) - 1);
}

void DiscoverScreen::focus()
{
    if (catalog_serial_ != ctx_.store.state().catalog_serial)
        rebuild();
}

const Game *DiscoverScreen::current_game() const
{
    if (cover_idx_ < 0 || static_cast<std::size_t>(cover_idx_) >= covers_.size())
        return nullptr;
    const Snapshot &state = ctx_.store.state();
    const std::size_t index = static_cast<std::size_t>(covers_[static_cast<std::size_t>(cover_idx_)]);
    return index < state.games.size() ? &state.games[index] : nullptr;
}

void DiscoverScreen::return_to(const std::string &)
{
    // The focus stays on the carousel's current cover.
}

Intent DiscoverScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    if (catalog_serial_ != ctx_.store.state().catalog_serial)
        rebuild();
    reveal_.update(dt);
    if (!focused)
        return {};
    Intent intent;
    // Circle collapses back to reduced mode from anywhere in this screen,
    // ahead of the two zones' own handling (Back has no other meaning here).
    if (expanded_ && input.is_pressed(Action::back))
    {
        expanded_ = false;
        reveal_.target = 0.0f;
        zone_ = Zone::carousel;
        feedback.play(hui::audio::Cue::focus);
        return intent;
    }
    if (zone_ == Zone::carousel)
    {
        if (covers_.empty())
            return intent;
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int to = cover_idx_ + (input.nav == Direction::right ? 1 : -1);
            if (to >= 0 && to < static_cast<int>(covers_.size()))
            {
                cover_idx_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::down)
        {
            if (!expanded_)
                refuse(feedback, input); // the card row is hidden in reduced mode
            else
            {
                zone_ = Zone::cards;
                card_row_ = 0;
                card_idx_ = std::clamp(card_idx_, 0, kCardCount - 1);
                feedback.play(hui::audio::Cue::focus);
            }
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (!expanded_)
            {
                // Cross's first job in reduced mode is revealing the card row;
                // once expanded it goes back to opening the selected game.
                expanded_ = true;
                reveal_.target = 1.0f;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (const Game *game = current_game())
            {
                feedback.play(hui::audio::Cue::select);
                intent.kind = Intent::Kind::open_game;
                intent.id = game->id;
            }
        }
    }
    else // Zone::cards
    {
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int to = card_idx_ + (input.nav == Direction::right ? 1 : -1);
            if (to >= 0 && to < kCardCount)
            {
                card_idx_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::up)
        {
            if (card_row_ > 0)
            {
                --card_row_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
            {
                zone_ = Zone::carousel;
                feedback.play(hui::audio::Cue::focus);
            }
        }
        else if (input.nav == Direction::down)
        {
            if (card_row_ < kCardRows - 1)
            {
                ++card_row_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm))
            feedback.play(hui::audio::Cue::select); // decorative for now: no real action behind a stat card
    }
    return intent;
}

std::vector<hui::ui::Hint> DiscoverScreen::hints() const
{
    using hui::ui::Button;
    std::vector<hui::ui::Hint> out{{Button::cross, tr(expanded_ ? "Select" : "Expand")}};
    if (expanded_)
        out.push_back({Button::circle, tr("Collapse")});
    out.push_back({Button::l1, tr("Tabs"), Button::r1});
    return out;
}

} // namespace orbit::clair
