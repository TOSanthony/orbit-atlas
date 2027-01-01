// Orbit Store TV app - Clair's category browse: a carousel of one Genre/
// Éditeur/Collection tile's own games, opened from Boutique's Explorer (the
// owner's 2026-12-30 request). State and input; category_looks.cpp draws it.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace orbit::clair
{
namespace
{

// The first of a game's genres ("Shooter / Arcade" is a Shooter) - same cut
// as Géode's own first_genre() (discover_looks.cpp there).
std::string first_genre(const Game &game)
{
    std::string text = !game.genres.empty() ? game.genres : game.genre;
    const std::size_t cut = text.find(" / ");
    if (cut != std::string::npos)
        text.resize(cut);
    while (!text.empty() && text.back() == ' ')
        text.pop_back();
    return text;
}

// Buckets a genre by keyword, so an Explorer tile's own label ("RPG") and a
// game's own wording ("Role-playing (RPG)") land in the same bucket without
// an exact-text match. Copied from Géode's own genre_kind_of()
// (discover_looks.cpp there; internal linkage, so not reusable directly) -
// browse_looks.cpp already duplicates that file's fixed tiles the same way.
int genre_kind_of(const std::string &genre)
{
    std::string lower;
    lower.reserve(genre.size());
    for (const char c : genre)
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    const auto has = [&](const char *needle) { return lower.find(needle) != std::string::npos; };
    if (has("role") || has("rpg"))
        return 8;
    if (has("shoot") || has("fps"))
        return 9;
    if (has("rac") || has("driv"))
        return 2;
    if (has("fight") || has("beat"))
        return 3;
    if (has("horror"))
        return 4;
    if (has("famil") || has("kid"))
        return 5;
    if (has("party") || has("music") || has("dance") || has("rhythm"))
        return 6;
    if (has("platform"))
        return 7;
    if (has("sport"))
        return 11;
    if (has("simulat") || has("farm") || has("tycoon") || has("manage"))
        return 10;
    if (has("arcade"))
        return 1;
    return 0;
}

// Lowercases and drops apostrophes, so "Assassin's Creed" matches an
// "assassins creed" phrase (same as Géode's own normalized()).
std::string normalized(const std::string &text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\'')
        {
            ++i;
            continue;
        }
        if (c == 0xe2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x80 &&
            static_cast<unsigned char>(text[i + 2]) == 0x99)
        {
            i += 3; // U+2019 RIGHT SINGLE QUOTATION MARK, UTF-8
            continue;
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}

// key, as browse_looks.cpp's explorer_rows() builds an ExplorerCell's own
// category field: "genre:<label>", "publisher:<phrases, '|'-separated>" or
// "collection:<phrase>".
bool category_match(const Game &g, const std::string &key)
{
    const std::size_t colon = key.find(':');
    if (colon == std::string::npos)
        return false;
    const std::string kind = key.substr(0, colon);
    const std::string value = key.substr(colon + 1);
    if (kind == "genre")
        return genre_kind_of(first_genre(g)) == genre_kind_of(value);
    if (kind == "collection")
        return normalized(g.title).find(value) != std::string::npos;
    if (kind == "publisher")
    {
        const std::string hay = normalized(g.publisher + " " + g.publishers);
        std::string_view candidates = value;
        for (std::size_t start = 0; start <= candidates.size();)
        {
            const std::size_t bar = candidates.find('|', start);
            const std::string_view needle =
                candidates.substr(start, bar == std::string_view::npos ? std::string_view::npos : bar - start);
            if (!needle.empty() && hay.find(needle) != std::string::npos)
                return true;
            if (bar == std::string_view::npos)
                break;
            start = bar + 1;
        }
        return false;
    }
    return false;
}

} // namespace

void CategoryScreen::open(std::string title, std::string key)
{
    title_ = std::move(title);
    key_ = std::move(key);
    cover_idx_ = 0;
    zone_ = Zone::carousel;
    card_row_ = 0;
    card_idx_ = 0;
    expanded_ = false;
    reveal_.snap(0.0f);
    rebuild();
}

void CategoryScreen::rebuild()
{
    const Snapshot &state = ctx_.store.state();
    catalog_serial_ = state.catalog_serial;
    // Explorer's own "Applications" tile (browse_looks.cpp's explorer_rows(),
    // owner, 2027-01-01): "apps:all" lists every homebrew app on the server
    // (Category::apps) instead of filtering games by genre/publisher/collection,
    // the same way a publisher tile lists that publisher's games.
    const bool apps_category = key_.rfind("apps:", 0) == 0;
    // Alphabetical by title, not by date added (the owner's 2027-01-01 request) -
    // normalized() (above) so "Assassin's Creed" sorts the same way whichever
    // quote mark it uses, case-insensitive.
    std::vector<std::pair<std::string, int>> sorted;
    for (std::size_t i = 0; i < state.games.size(); ++i)
    {
        const Game &game = state.games[i];
        if (apps_category ? game_category(game) != Category::apps : game_category(game) != Category::game)
            continue;
        if (game.platform == "ps4" && state.system.ps4_hidden)
            continue;
        if (!apps_category && !category_match(game, key_))
            continue;
        sorted.emplace_back(normalized(game.title), static_cast<int>(i));
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    covers_.clear();
    covers_.reserve(sorted.size());
    for (const auto &entry : sorted)
        covers_.push_back(entry.second);
    cover_idx_ = covers_.empty() ? 0 : std::clamp(cover_idx_, 0, static_cast<int>(covers_.size()) - 1);
}

const Game *CategoryScreen::current_game() const
{
    if (cover_idx_ < 0 || static_cast<std::size_t>(cover_idx_) >= covers_.size())
        return nullptr;
    const Snapshot &state = ctx_.store.state();
    const std::size_t index = static_cast<std::size_t>(covers_[static_cast<std::size_t>(cover_idx_)]);
    return index < state.games.size() ? &state.games[index] : nullptr;
}

void CategoryScreen::return_to(const std::string &)
{
    // The focus stays on the carousel's current cover, same as Discover.
}

Intent CategoryScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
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
    // Circle collapses back to reduced mode first, same as Discover; only
    // once already collapsed does it leave the category, back to Explorer
    // (owner, 2026-12-30).
    if (input.is_pressed(Action::back))
    {
        if (expanded_)
        {
            expanded_ = false;
            reveal_.target = 0.0f;
            zone_ = Zone::carousel;
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            intent.kind = Intent::Kind::close; // App::handle_intent: back to the Explorer tile
            feedback.play(hui::audio::Cue::focus);
        }
        return intent;
    }
    if (covers_.empty())
        return intent;
    // Same carousel/cards zone split as Discover (discover.cpp), reduced mode
    // included (the owner's 2026-12-30 request).
    if (zone_ == Zone::carousel)
    {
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
                card_idx_ = std::clamp(card_idx_, -1, DiscoverScreen::kCardCount - 1);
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
            // Triangle: Favoris, same as Discover's own carousel (owner,
            // 2026-12-30), on the carousel's currently selected game.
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
                    // Enter the install/update/DLC column (owner, 2026-12-31,
                    // same as Discover's own): only page 0 has one.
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
            if (card_row_ < DiscoverScreen::kCardRows - 1)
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
            // Page 1 (media): opens the screenshot/trailer viewer. Page 2
            // (DLC): Confirm downloads the focused one, same as Discover's
            // own (owner, 2026-12-31). Page 0 stays decorative.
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

std::vector<hui::ui::Hint> CategoryScreen::hints() const
{
    using hui::ui::Button;
    if (viewer_.open)
        return {{Button::circle, tr("Close")}, {Button::triangle, tr(viewer_.full ? "Reduce" : "Full screen")}};
    // Store's own pill glyphs now (orbit::clair::ui::hints()), not the
    // hand-drawn row this screen used to draw itself. No L1/R1 here: this
    // screen is a single genre/editor/collection, not the Tabs row, so
    // Circle goes back instead (owner, 2026-12-30).
    const char *cross = zone_ == Zone::cards ? "Select" : (expanded_ ? "Collapse" : "Expand");
    return {{Button::cross, tr(cross)}, {Button::triangle, tr("Favourite")}, {Button::circle, tr("Back")}};
}

} // namespace orbit::clair
