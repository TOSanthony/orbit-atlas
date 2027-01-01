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
    tick_media_viewer(ctx_, viewer_, dt);
    if (!focused)
        return {};
    Intent intent;
    if (viewer_.open)
    {
        if (const Game *game = current_game())
            update_media_viewer(ctx_, viewer_, *game, input, feedback);
        else
            viewer_.open = false;
        return intent;
    }
    // Circle does nothing on this screen any more (the owner's 2026-12-30
    // request): no more collapse-then-leave here, and nothing else to go
    // back to (Accueil is the root).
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
                feedback.play(hui::audio::Cue::focus);
            }
        }
        else if (input.is_pressed(Action::confirm))
        {
            // Cross just folds/unfolds the card row now (the owner's
            // 2026-12-30 request): opening a game is no longer its job here.
            expanded_ = !expanded_;
            reveal_.target = expanded_ ? 1.0f : 0.0f;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.is_pressed(Action::north))
        {
            // Triangle: Favoris (owner, 2026-12-30), on the carousel's
            // currently selected game.
            if (const Game *game = current_game())
            {
                if (!ctx_.store.favourite_action().busy)
                {
                    ctx_.store.set_favourite(game->id, !ctx_.store.state().favourite(game->id));
                    feedback.play(hui::audio::Cue::select);
                }
                else
                    refuse(feedback, input);
            }
        }
    }
    else // Zone::cards
    {
        // The row's own item count varies by page now (install/info/summary
        // has just the one card; media/DLC have as many as the game has) -
        // owner's 2026-12-31 request, replacing the old fixed kCardCount loop.
        const int row_count = grid_row_count(ctx_, card_row_, current_game());
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            if (input.nav == Direction::right)
            {
                if (card_idx_ < row_count - 1)
                {
                    ++card_idx_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else // left
            {
                if (card_idx_ > 0)
                {
                    --card_idx_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else if (card_idx_ == 0 && card_row_ == 0)
                {
                    // Enter the install/update/DLC column (owner, 2026-12-30):
                    // only page 0 has one - the media/DLC rows' own first
                    // slot stays empty, same as the mockup.
                    card_idx_ = -1;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input); // already at the row's own left edge
            }
        }
        else if (card_idx_ == -1)
        {
            // The install/update/DLC column: its own buttons (1 or 3,
            // install_button_count), independent of the real cards' own
            // row-paging.
            const Game *btn_game = current_game();
            const int btn_count = btn_game != nullptr ? install_button_count(ctx_, *btn_game) : 1;
            if (input.nav == Direction::up)
            {
                if (install_btn_ > 0)
                {
                    --install_btn_;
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
                if (install_btn_ < btn_count - 1)
                {
                    ++install_btn_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.is_pressed(Action::confirm))
            {
                if (const Game *game = current_game())
                    activate_install_button(ctx_, *game, install_btn_, feedback);
                else
                    refuse(feedback, input);
            }
        }
        else if (input.nav == Direction::up)
        {
            if (card_row_ > 0)
            {
                --card_row_;
                card_idx_ = 0; // the previous row may have fewer/more items (owner, 2026-12-31)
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
                card_idx_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm))
        {
            // Page 1 (media): Confirm opens the screenshot/trailer viewer on
            // the focused tile (owner, 2026-12-31). Page 2 (DLC): downloads
            // the focused one. Page 0 (info card) stays decorative.
            if (card_row_ == 1)
            {
                if (const Game *game = current_game())
                    open_media_viewer(ctx_, viewer_, *game, card_idx_, feedback);
                else
                    refuse(feedback, input);
            }
            else if (card_row_ == 2)
            {
                if (const Game *game = current_game())
                    activate_dlc_tile(ctx_, *game, card_idx_, feedback);
                else
                    refuse(feedback, input);
            }
            else
                feedback.play(hui::audio::Cue::select);
        }
    }
    return intent;
}

std::vector<hui::ui::Hint> DiscoverScreen::hints() const
{
    using hui::ui::Button;
    if (viewer_.open)
        return {{Button::circle, tr("Close")}, {Button::triangle, tr(viewer_.full ? "Reduce" : "Full screen")}};
    // Store's own L1/R1 pill glyphs now (orbit::clair::ui::hints()), in place
    // of the vitrine images this screen drew by hand before, plus a Triangle
    // Favoris entry (owner, 2026-12-30).
    const char *cross = zone_ == Zone::cards ? "Select" : (expanded_ ? "Collapse" : "Expand");
    return {{Button::cross, tr(cross)}, {Button::triangle, tr("Favourite")}, {Button::l1, tr("Tabs"), Button::r1}};
}

} // namespace orbit::clair
