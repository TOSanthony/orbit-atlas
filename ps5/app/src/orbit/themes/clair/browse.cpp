// Orbit Store TV app - Clair's Boutique: state/input (browse_looks.cpp owns drawing).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/screens.hpp"
#include "orbit/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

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
            {
                zone_ = Zone::pills;
                feedback.play(hui::audio::Cue::focus);
            }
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
            {
                --key_col_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::right)
        {
            if (key_col_ < key_cols(key_row_) - 1)
            {
                ++key_col_;
                feedback.play(hui::audio::Cue::focus);
            }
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
        {
            --search_col_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::right)
    {
        if (search_col_ < cols_here - 1)
        {
            ++search_col_;
            feedback.play(hui::audio::Cue::focus);
        }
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

std::vector<std::string> BrowseScreen::parcourir_pegi_ratings() const
{
    // Every PEGI value actually present on the catalogue's own games, low to
    // high - only "PEGI N" is recognised (an ESRB or other board's string,
    // when a game has one instead, isn't a PEGI age and is left out), same
    // convention as Géode's own geode_pegi_ratings() (discover_looks.cpp).
    const Snapshot &state = ctx_.store.state();
    constexpr const char kPrefix[] = "PEGI ";
    constexpr int kAges[] = {3, 7, 12, 16, 18};
    bool present[5] = {false, false, false, false, false};
    for (const Game &game : state.games)
    {
        if (game_category(game) != Category::game)
            continue;
        const std::string &rating = game.age_rating;
        if (rating.rfind(kPrefix, 0) != 0)
            continue;
        const int age = std::atoi(rating.c_str() + (sizeof(kPrefix) - 1));
        for (int i = 0; i < 5; ++i)
            if (kAges[i] == age)
                present[i] = true;
    }
    std::vector<std::string> out;
    for (int i = 0; i < 5; ++i)
        if (present[i])
            out.push_back("PEGI " + std::to_string(kAges[i]));
    return out;
}

std::vector<BrowseScreen::ParcourirFilterRow> BrowseScreen::parcourir_filter_rows() const
{
    std::vector<ParcourirFilterRow> out;
    out.push_back({kFilterGroupPlatform, 0, "PS5", parcourir_ps5_});
    out.push_back({kFilterGroupPlatform, 1, "PS4", parcourir_ps4_});
    const std::vector<std::string> pegi = parcourir_pegi_ratings();
    for (int i = 0; i < static_cast<int>(pegi.size()); ++i)
    {
        const std::string &rating = pegi[static_cast<std::size_t>(i)];
        const bool on = std::find(parcourir_pegi_sel_.begin(), parcourir_pegi_sel_.end(), rating) !=
                        parcourir_pegi_sel_.end();
        out.push_back({kFilterGroupPegi, i, rating, on});
    }
    const std::vector<std::string> genres = genre_choices(ctx_.store.state().games);
    for (int i = 0; i < static_cast<int>(genres.size()); ++i)
    {
        const std::string &genre = genres[static_cast<std::size_t>(i)];
        const bool on = std::find(parcourir_genre_sel_.begin(), parcourir_genre_sel_.end(), genre) !=
                        parcourir_genre_sel_.end();
        out.push_back({kFilterGroupGenre, i, i18n::genre(genre), on});
    }
    return out;
}

std::vector<const Game *> BrowseScreen::parcourir_results() const
{
    const Snapshot &state = ctx_.store.state();
    const std::vector<int> indices = browse(state.games, filters_, state.favourites, state.library_games());
    std::vector<const Game *> out;
    for (int i : indices)
    {
        const Game &game = state.games[static_cast<std::size_t>(i)];
        if (game_category(game) != Category::game)
            continue; // Applications and add-ons aren't browsed here, same as Explorer/Rechercher
        // Plateforme: both checked (the default) means every platform, same
        // as filters_.platform's own empty-string "all" - but each box is
        // independent here, so neither checked hides every game too (Géode's
        // own geode_visible() does the same), not "all" as an empty string
        // would mean.
        if (game.platform == "ps5" && !parcourir_ps5_)
            continue;
        if (game.platform == "ps4" && !parcourir_ps4_)
            continue;
        if (!parcourir_pegi_sel_.empty() &&
            std::find(parcourir_pegi_sel_.begin(), parcourir_pegi_sel_.end(), game.age_rating) ==
                parcourir_pegi_sel_.end())
            continue;
        if (!parcourir_genre_sel_.empty())
        {
            std::string text = !game.genres.empty() ? game.genres : game.genre;
            const std::size_t cut = text.find(" / ");
            if (cut != std::string::npos)
                text.resize(cut);
            while (!text.empty() && text.back() == ' ')
                text.pop_back();
            if (std::find(parcourir_genre_sel_.begin(), parcourir_genre_sel_.end(), text) ==
                parcourir_genre_sel_.end())
                continue;
        }
        out.push_back(&game);
    }
    return out;
}

Intent BrowseScreen::update_parcourir(const InputFrame &input, Feedback &feedback)
{
    Intent intent;

    if (parcourir_in_filters_)
    {
        // Row 0 is the Sort button, drawn above the Plateforme/PEGI/Genre
        // checkboxes; rows 1.. are parcourir_filter_rows() - same layout as
        // Géode's own Explorer "Filtres" panel (discover_looks.cpp).
        const std::vector<ParcourirFilterRow> rows = parcourir_filter_rows();
        const int row_count = 1 + static_cast<int>(rows.size());
        parcourir_filter_row_ = std::clamp(parcourir_filter_row_, 0, row_count - 1);
        if (input.nav == Direction::up)
        {
            if (parcourir_filter_row_ > 0)
            {
                --parcourir_filter_row_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::down)
        {
            if (parcourir_filter_row_ < row_count - 1)
            {
                ++parcourir_filter_row_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::left)
        {
            parcourir_in_filters_ = false;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.nav == Direction::right)
            refuse(feedback, input);
        else if (input.is_pressed(Action::confirm) && parcourir_filter_row_ == 0)
        {
            // The Sort button: toggles Titre A-Z / Titre Z-A (the owner's
            // 2026-12-30 request - no third state here, unlike Géode's own
            // Explorer sort button, which also has "Recently added").
            filters_.sort = filters_.sort == Sort::title ? Sort::title_desc : Sort::title;
            feedback.play(hui::audio::Cue::select);
        }
        else if (input.is_pressed(Action::confirm) && parcourir_filter_row_ >= 1 &&
                 parcourir_filter_row_ - 1 < static_cast<int>(rows.size()))
        {
            const ParcourirFilterRow &row = rows[static_cast<std::size_t>(parcourir_filter_row_ - 1)];
            if (row.group == kFilterGroupPlatform)
                (row.index == 0 ? parcourir_ps5_ : parcourir_ps4_) = !row.checked;
            else if (row.group == kFilterGroupPegi)
            {
                const std::vector<std::string> pegi = parcourir_pegi_ratings();
                const std::string &rating = pegi[static_cast<std::size_t>(row.index)];
                const auto it = std::find(parcourir_pegi_sel_.begin(), parcourir_pegi_sel_.end(), rating);
                if (it != parcourir_pegi_sel_.end())
                    parcourir_pegi_sel_.erase(it);
                else
                    parcourir_pegi_sel_.push_back(rating);
            }
            else // kFilterGroupGenre
            {
                const std::vector<std::string> genres = genre_choices(ctx_.store.state().games);
                const std::string &genre = genres[static_cast<std::size_t>(row.index)];
                const auto it = std::find(parcourir_genre_sel_.begin(), parcourir_genre_sel_.end(), genre);
                if (it != parcourir_genre_sel_.end())
                    parcourir_genre_sel_.erase(it);
                else
                    parcourir_genre_sel_.push_back(genre);
            }
            parcourir_row_ = 0;
            parcourir_col_ = 0;
            feedback.play(hui::audio::Cue::select);
        }
        return intent;
    }

    const std::vector<const Game *> results = parcourir_results();
    const int rows = (static_cast<int>(results.size()) + kParcourirCols - 1) / kParcourirCols;
    parcourir_row_ = std::clamp(parcourir_row_, 0, std::max(0, rows - 1));
    const int cols_here = std::min(kParcourirCols, static_cast<int>(results.size()) - parcourir_row_ * kParcourirCols);
    parcourir_col_ = std::clamp(parcourir_col_, 0, std::max(0, cols_here - 1));
    if (input.nav == Direction::up)
    {
        if (parcourir_row_ > 0)
        {
            --parcourir_row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            zone_ = Zone::pills;
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.nav == Direction::down)
    {
        if (parcourir_row_ < rows - 1)
        {
            ++parcourir_row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::left)
    {
        if (parcourir_col_ > 0)
        {
            --parcourir_col_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::right)
    {
        if (parcourir_col_ < cols_here - 1)
        {
            ++parcourir_col_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            // Every Plateforme/PEGI/Genre checkbox is shown at once now
            // (no more one category at a time), so there's no single
            // "selected" row to jump to here - just keep wherever the
            // sidebar's own focus last was (clamped in update_parcourir).
            parcourir_in_filters_ = true;
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.is_pressed(Action::confirm))
    {
        const std::size_t index = static_cast<std::size_t>(parcourir_row_ * kParcourirCols + parcourir_col_);
        if (index < results.size())
        {
            feedback.play(hui::audio::Cue::select);
            intent.kind = Intent::Kind::open_game;
            intent.id = results[index]->id;
        }
    }
    else if (input.is_pressed(Action::north))
    {
        // Triangle: Favoris, on the grid's own focused cover (owner, 2026-12-30,
        // same idiom as Discover's/CategoryScreen's own carousel).
        const std::size_t index = static_cast<std::size_t>(parcourir_row_ * kParcourirCols + parcourir_col_);
        if (index < results.size() && !ctx_.store.favourite_action().busy)
        {
            ctx_.store.set_favourite(results[index]->id, !ctx_.store.state().favourite(results[index]->id));
            feedback.play(hui::audio::Cue::select);
        }
        else
            refuse(feedback, input);
    }
    return intent;
}

std::vector<const Game *> BrowseScreen::favoris_results() const
{
    const Snapshot &state = ctx_.store.state();
    std::vector<const Game *> out;
    for (const Game &game : state.games)
    {
        if (game_category(game) != Category::game)
            continue; // Applications aren't favourited, same as Parcourir/Rechercher
        if (game.platform == "ps4" && state.system.ps4_hidden)
            continue;
        if (state.favourite(game.id))
            out.push_back(&game);
    }
    return out;
}

Intent BrowseScreen::update_favoris(const InputFrame &input, Feedback &feedback)
{
    Intent intent;
    const std::vector<const Game *> results = favoris_results();
    const int rows = (static_cast<int>(results.size()) + kFavorisCols - 1) / kFavorisCols;
    favoris_row_ = std::clamp(favoris_row_, 0, std::max(0, rows - 1));
    const int cols_here = std::min(kFavorisCols, static_cast<int>(results.size()) - favoris_row_ * kFavorisCols);
    favoris_col_ = std::clamp(favoris_col_, 0, std::max(0, cols_here - 1));
    if (input.nav == Direction::up)
    {
        if (favoris_row_ > 0)
        {
            --favoris_row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            zone_ = Zone::pills;
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.nav == Direction::down)
    {
        if (favoris_row_ < rows - 1)
        {
            ++favoris_row_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::left)
    {
        if (favoris_col_ > 0)
        {
            --favoris_col_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::right)
    {
        if (favoris_col_ < cols_here - 1)
        {
            ++favoris_col_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.is_pressed(Action::confirm))
    {
        const std::size_t index = static_cast<std::size_t>(favoris_row_ * kFavorisCols + favoris_col_);
        if (index < results.size())
        {
            feedback.play(hui::audio::Cue::select);
            intent.kind = Intent::Kind::open_game;
            intent.id = results[index]->id;
        }
    }
    else if (input.is_pressed(Action::north))
    {
        // Triangle: removes it from favourites - everything shown here is one
        // already, so this always clears it (same toggle idiom as everywhere
        // else, not hardcoded, in case this grid is ever reused - owner, 2026-12-30).
        const std::size_t index = static_cast<std::size_t>(favoris_row_ * kFavorisCols + favoris_col_);
        if (index < results.size() && !ctx_.store.favourite_action().busy)
        {
            ctx_.store.set_favourite(results[index]->id, !ctx_.store.state().favourite(results[index]->id));
            feedback.play(hui::audio::Cue::select);
        }
        else
            refuse(feedback, input);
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
            {
                --sub_tab_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::right)
        {
            if (sub_tab_ < kSubTabCount - 1)
            {
                ++sub_tab_;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.nav == Direction::down)
        {
            zone_ = Zone::content;
            feedback.play(hui::audio::Cue::focus);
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
    if (sub_tab_ == kParcourir)
        return update_parcourir(input, feedback);
    if (sub_tab_ == kFavoris)
        return update_favoris(input, feedback);

    // Zone::content, Explorer only from here on.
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
            feedback.play(hui::audio::Cue::focus);
        }
        else
        {
            zone_ = Zone::pills;
            feedback.play(hui::audio::Cue::focus);
        }
    }
    else if (input.nav == Direction::down)
    {
        if (explorer_row_ < static_cast<int>(rows.size()) - 1)
        {
            ++explorer_row_;
            const int new_cols = static_cast<int>(rows[static_cast<std::size_t>(explorer_row_)].cells.size());
            explorer_col_ = std::clamp(explorer_col_, 0, std::max(0, new_cols - 1));
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::left)
    {
        if (explorer_col_ > 0)
        {
            --explorer_col_;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::right)
    {
        if (explorer_col_ < cols - 1)
        {
            ++explorer_col_;
            feedback.play(hui::audio::Cue::focus);
        }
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
            // Applications: always this tile's own page (owner, 2026-12-30 -
            // no detour through a catalogue game, even one of the same name).
            const std::string rest = cell.category.substr(colon + 1);
            const std::size_t colon2 = rest.find(':');
            const std::string index = rest.substr(0, colon2);
            intent.kind = Intent::Kind::open_app_page;
            intent.id = cell.label;
            intent.detail = index;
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
    if (sub_tab_ == kParcourir && parcourir_in_filters_)
        // Every checkbox is shown at once now, navigated with plain Up/Down
        // (no more L2/R2 paging between categories), and there's no game
        // focused in the grid to favourite from here.
        return {{Button::cross, tr("Select")}, {Button::l1, tr("Tabs"), Button::r1}};
    // Parcourir's own grid and Favoris (owner, 2026-12-30): Triangle toggles
    // favourite on the focused cover in both.
    return {{Button::cross, tr("Select")}, {Button::triangle, tr("Favourite")}, {Button::l1, tr("Tabs"), Button::r1}};
}

} // namespace orbit::clair
