// Orbit Store TV app - Clair's Accueil: a carousel of the newest games, a
// static detail cell and 3 pages of 4 decorative stat cards.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>
#include <cctype>

namespace orbit::clair
{

namespace
{

// Same convention as Géode's own pack_list()/tagged() (its discover_looks.cpp):
// the server tags a release by repurposing its tagline as one of a few fixed
// words, trimmed and upper-cased.
bool release_tagged(const Release &r, const char *tag)
{
    std::string t;
    for (const char c : r.tagline)
        if (c != ' ' && c != '\t')
            t.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return t == tag;
}

// The game's own installable file: the first release that isn't a DLC, an
// update pack or an Application (same rule as Géode's own game_file()).
const Release *primary_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (!release_tagged(r, "DLC") && !release_tagged(r, "UPDATES") && !release_tagged(r, "APPS"))
            return &r;
    return game.releases.empty() ? nullptr : &game.releases.front();
}

// A catalogue file that is this game's own patch, if the server has one
// (tagged UPDATES) - distinct from a Sony system patch, which has no
// release/id of its own and goes through Store::game_update_job() instead.
const Release *update_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (release_tagged(r, "UPDATES"))
            return &r;
    return nullptr;
}

// Every DLC file for this game: its own catalogue releases tagged DLC, plus
// any add-on game's own releases (same games Géode's "Install all" lists,
// trimmed to just the release ids "Installer les DLC" needs to queue).
std::vector<const Release *> dlc_releases(const Snapshot &state, const Game &game)
{
    std::vector<const Release *> out;
    for (const Release &r : game.releases)
        if (release_tagged(r, "DLC"))
            out.push_back(&r);
    for (const Game &addon : state.addons)
        if (addon.base_game_id == game.id)
            for (const Release &r : addon.releases)
                out.push_back(&r);
    return out;
}

} // namespace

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

bool DiscoverScreen::install_button_enabled(int btn) const
{
    const Game *game = current_game();
    if (game == nullptr)
        return false;
    const Snapshot &state = ctx_.store.state();
    const CollectionState owned = game_state(*game, state.jobs, state.library_games());
    const bool installed = owned.kind == CollectionState::Kind::library;
    if (btn == 0) // Install
        return !installed && primary_release(*game) != nullptr;
    if (btn == 1) // Update
    {
        if (!installed)
            return false;
        if (update_release(*game) != nullptr)
            return true;
        const std::string title_id = game->releases.empty() ? game->id : game->releases.front().title_id;
        for (const GameUpdateItem &item : state.game_update_status.games)
            if (item.title_id == title_id)
                return true;
        return false;
    }
    return !dlc_releases(state, *game).empty(); // Install every DLC
}

std::string DiscoverScreen::install_button_label(int btn) const
{
    switch (btn)
    {
    case 0:
        return tr("Install the game");
    case 1:
        return tr("Update the game");
    default:
        return tr("Install all DLC");
    }
}

void DiscoverScreen::activate_install_button(int btn, Feedback &feedback)
{
    const Game *game = current_game();
    if (game == nullptr || !install_button_enabled(btn))
    {
        refuse(feedback, {});
        return;
    }
    const Snapshot &state = ctx_.store.state();
    const int drive_at = default_drive(state.drives, state.system.preferred_storage);
    if (drive_at < 0)
    {
        refuse(feedback, {});
        return;
    }
    const std::string &drive_id = state.drives[static_cast<std::size_t>(drive_at)].id;
    if (btn == 0)
    {
        if (const Release *release = primary_release(*game))
            ctx_.store.download(release->id, drive_id);
    }
    else if (btn == 1)
    {
        if (const Release *release = update_release(*game))
            ctx_.store.download(release->id, drive_id);
        else
        {
            const std::string title_id = game->releases.empty() ? game->id : game->releases.front().title_id;
            for (const GameUpdateItem &item : state.game_update_status.games)
                if (item.title_id == title_id)
                {
                    ctx_.store.game_update_job("download", item.title_id);
                    break;
                }
        }
    }
    else
    {
        for (const Release *release : dlc_releases(state, *game))
            if (!release->id.empty())
                ctx_.store.download(release->id, drive_id);
    }
    feedback.play(hui::audio::Cue::select);
}

Intent DiscoverScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    if (catalog_serial_ != ctx_.store.state().catalog_serial)
        rebuild();
    reveal_.update(dt);
    if (!focused)
        return {};
    Intent intent;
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
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            if (input.nav == Direction::right)
            {
                if (card_idx_ < kCardCount - 1)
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
                else if (card_idx_ == 0)
                {
                    // Enter the install/update/DLC column (owner, 2026-12-30).
                    card_idx_ = -1;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input); // already in the install column: nothing further left
            }
        }
        else if (card_idx_ == -1)
        {
            // The install/update/DLC column: its own 3 buttons, independent
            // of the real cards' row-paging (there's only ever 3 of them).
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
                if (install_btn_ < 2)
                {
                    ++install_btn_;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.is_pressed(Action::confirm))
                activate_install_button(install_btn_, feedback);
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
    // Store's own L1/R1 pill glyphs now (orbit::clair::ui::hints()), in place
    // of the vitrine images this screen drew by hand before, plus a Triangle
    // Favoris entry (owner, 2026-12-30).
    const char *cross = zone_ == Zone::cards ? "Select" : (expanded_ ? "Collapse" : "Expand");
    return {{Button::cross, tr(cross)}, {Button::triangle, tr("Favourite")}, {Button::l1, tr("Tabs"), Button::r1}};
}

} // namespace orbit::clair
