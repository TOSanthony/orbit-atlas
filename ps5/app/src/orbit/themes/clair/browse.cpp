// Orbit Store TV app - Clair's Boutique: state/input (browse_looks.cpp owns drawing).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>
#include <cctype>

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

// Rechercher's keypad: AZERTY + digits, 3 rows of 10, then Effacer/Espace/OK.
// Matches browse_looks.cpp's own copy (kept in step by hand, like sub_tab_label
// above) — that one draws the labels, this one types them.
const char *key_label(int row, int col)
{
    static const char *const kRows[3][10] = {
        {"A", "Z", "E", "R", "T", "Y", "U", "I", "O", "P"},
        {"Q", "S", "D", "F", "G", "H", "J", "K", "L", "M"},
        {"W", "X", "C", "V", "B", "N", "1", "2", "3", "0"},
    };
    if (row < 3)
        return kRows[row][col];
    static const char *const kAction[3] = {"\xE2\x8C\xAB", "Espace", "OK"}; // ⌫, Espace, OK
    return kAction[col];
}

bool contains_ci(const std::string &haystack, const std::string &needle)
{
    if (needle.empty())
        return false;
    const auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    std::string h(haystack.size(), '\0');
    std::string n(needle.size(), '\0');
    std::transform(haystack.begin(), haystack.end(), h.begin(), lower);
    std::transform(needle.begin(), needle.end(), n.begin(), lower);
    return h.find(n) != std::string::npos;
}
} // namespace

std::vector<const Game *> BrowseScreen::search_results() const
{
    std::vector<const Game *> out;
    if (query_.empty())
        return out; // nothing typed yet, nothing to show (as the locked mockup has it)
    const Snapshot &state = ctx_.store.state();
    for (const Game &game : state.games)
    {
        if (game_category(game) != Category::game)
            continue; // Applications aren't searched, same as the carousel
        if (game.platform == "ps4" && state.system.ps4_hidden)
            continue;
        if (contains_ci(game.title, query_))
            out.push_back(&game);
    }
    return out;
}

Intent BrowseScreen::update_search(const InputFrame &input, Feedback &feedback)
{
    Intent intent;
    std::vector<const Game *> results = search_results();
    if (search_grid_ && results.empty())
    {
        // The query changed (backspace emptied it, or a now-stricter query
        // dropped the focused result) out from under the grid's focus.
        search_grid_ = false;
        key_row_ = kKeyRows - 1;
        key_col_ = 2; // OK
    }

    if (!search_grid_)
    {
        key_row_ = std::clamp(key_row_, 0, kKeyRows - 1);
        key_col_ = std::clamp(key_col_, 0, key_cols(key_row_) - 1);
        if (input.nav == Direction::up)
        {
            if (key_row_ > 0)
            {
                --key_row_;
                key_col_ = std::clamp(key_col_, 0, key_cols(key_row_) - 1);
                feedback.play(hui::audio::Cue::focus);
            }
            else
                zone_ = Zone::pills;
        }
        else if (input.nav == Direction::down)
        {
            if (key_row_ < kKeyRows - 1)
            {
                ++key_row_;
                key_col_ = std::clamp(key_col_, 0, key_cols(key_row_) - 1);
                feedback.play(hui::audio::Cue::focus);
            }
            else if (!results.empty())
            {
                search_grid_ = true;
                search_row_ = 0;
                search_col_ = 0;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::left)
        {
            if (key_col_ > 0)
                --key_col_;
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::right)
        {
            if (key_col_ < key_cols(key_row_) - 1)
                ++key_col_;
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::confirm))
        {
            feedback.play(hui::audio::Cue::select);
            if (key_row_ < 3)
            {
                // The keys are drawn uppercase (AZERTY), but typed text shows
                // lowercase, like the query a person actually searches with.
                std::string ch = key_label(key_row_, key_col_);
                for (char &c : ch)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                query_ += ch;
            }
            else if (key_col_ == 0) // Effacer (⌫): one character
            {
                if (!query_.empty())
                {
                    // Drop one UTF-8 codepoint, not just one byte — the keys
                    // themselves only type ASCII, but query_ started from
                    // set_query() too (tests), which doesn't promise that.
                    std::size_t cut = query_.size() - 1;
                    while (cut > 0 && (static_cast<unsigned char>(query_[cut]) & 0xC0) == 0x80)
                        --cut;
                    query_.erase(cut);
                }
                else
                    refuse(feedback, input);
            }
            else if (key_col_ == 1) // Espace
                query_ += ' ';
            else if (!results.empty()) // OK: jump straight down to the results
            {
                search_grid_ = true;
                search_row_ = 0;
                search_col_ = 0;
            }
            else
                refuse(feedback, input);
        }
        return intent;
    }

    // ---- results grid ----
    const int rows = (static_cast<int>(results.size()) + kSearchCols - 1) / kSearchCols;
    search_row_ = std::clamp(search_row_, 0, std::max(0, rows - 1));
    const int cols_here =
        std::min(kSearchCols, static_cast<int>(results.size()) - search_row_ * kSearchCols);
    search_col_ = std::clamp(search_col_, 0, std::max(0, cols_here - 1));
    if (input.nav == Direction::up)
    {
        if (search_row_ > 0)
        {
            --search_row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            search_grid_ = false;
            key_row_ = kKeyRows - 1;
            key_col_ = 2; // OK: where this grid is reached from
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.nav == Direction::down)
    {
        if (search_row_ < rows - 1)
        {
            ++search_row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::left)
    {
        if (search_col_ > 0)
            --search_col_;
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::right)
    {
        if (search_col_ < cols_here - 1)
            ++search_col_;
        else
            refuse(feedback, input);
    }
    else if (input.is_pressed(Action::confirm))
    {
        const std::size_t index = static_cast<std::size_t>(search_row_ * kSearchCols + search_col_);
        if (index < results.size())
        {
            feedback.play(hui::audio::Cue::select);
            intent.kind = Intent::Kind::open_game;
            intent.id = results[index]->id;
        }
    }
    return intent;
}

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

    if (sub_tab_ == kRechercher)
        return update_search(input, feedback);

    // Zone::content: Parcourir/Favoris have nothing to move across yet.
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
        feedback.play(hui::audio::Cue::select);
        Intent intent;
        const ExplorerCell &cell = rows[static_cast<std::size_t>(explorer_row_)]
                                       .cells[static_cast<std::size_t>(explorer_col_)];
        const std::size_t colon = cell.category.find(':');
        const std::string kind = colon == std::string::npos ? std::string() : cell.category.substr(0, colon);
        if (kind == "app")
        {
            // Applications: the catalogue game that names this app, if the console has
            // scanned one in (owner, 2026-12-30) - its own page, same as any other game;
            // otherwise AppPageScreen, this tile's own fallback page.
            const std::string rest = cell.category.substr(colon + 1);
            const std::size_t colon2 = rest.find(':');
            const std::string index = rest.substr(0, colon2);
            const std::string match = rest.substr(colon2 + 1);
            if (const Game *matched = app_game_for(ctx_.store.state(), match))
            {
                intent.kind = Intent::Kind::open_game;
                intent.id = matched->id;
            }
            else
            {
                intent.kind = Intent::Kind::open_app_page;
                intent.id = cell.label;
                intent.detail = index;
            }
        }
        else if (!kind.empty())
        {
            // Genres/Éditeur/Collections: a real category now (owner, 2026-12-30) -
            // opens CategoryScreen on this tile's own games instead of a toast.
            intent.kind = Intent::Kind::open_category;
            intent.id = cell.label;
            intent.detail = cell.category;
        }
        else
            // Nothing wired yet: as in the mockup, the tile carries no visible text,
            // so its name only shows here, as a toast.
            intent.toast = cell.label;
        return intent;
    }
    return {};
}

std::vector<hui::ui::Hint> BrowseScreen::hints() const
{
    using hui::ui::Button;
    if (zone_ == Zone::pills || sub_tab_ == kExplorer || sub_tab_ == kRechercher)
        return {{Button::cross, tr("Select")}, {Button::l1, tr("Tabs"), Button::r1}};
    return {{Button::circle, tr("Back")}, {Button::l1, tr("Tabs"), Button::r1}};
}

} // namespace orbit::clair
