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

// Parcourir's Région values, same order/ids as Géode's own Browse (kRegions,
// browse.cpp there; internal linkage, so not reusable directly).
constexpr const char *kRegions[6] = {"", "EUR", "USA", "JPN", "ASIA", "unknown"};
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

std::vector<int> BrowseScreen::parcourir_order() const
{
    const Snapshot &state = ctx_.store.state();
    std::vector<int> order{kCatGenre, kCatPlatform};
    if (!source_choices(state.games).empty())
        order.push_back(kCatSource);
    if (!format_choices(state.games).empty())
        order.push_back(kCatFormat);
    if (!catalogue_tags(state.games).empty())
        order.push_back(kCatTags);
    order.push_back(kCatRegion);
    order.push_back(kCatSize);
    order.push_back(kCatHideInstalled);
    order.push_back(kCatSort);
    return order;
}

std::string BrowseScreen::parcourir_category_label(int category) const
{
    switch (category)
    {
    case kCatGenre:
        return tr("Genre");
    case kCatPlatform:
        return tr("Platform");
    case kCatSource:
        return tr("Source");
    case kCatFormat:
        return tr("Format");
    case kCatTags:
        return tr("Tags");
    case kCatRegion:
        return tr("Region");
    case kCatSize:
        return tr("Size");
    case kCatHideInstalled:
        return tr("Installed");
    default:
        return tr("Sort");
    }
}

std::vector<std::string> BrowseScreen::parcourir_options(int category, int *selected) const
{
    const Snapshot &state = ctx_.store.state();
    std::vector<std::string> labels;
    int sel = 0;
    switch (category)
    {
    case kCatGenre:
    {
        labels.push_back(tr("All"));
        const std::vector<std::string> genres = genre_choices(state.games);
        // The sidebar shows each genre translated (i18n::genre(), same as the
        // catalogue's own display elsewhere), but parcourir_genre_/parcourir_choose()
        // keep the catalogue's raw text, which is what parcourir_results() matches.
        for (const std::string &g : genres)
            labels.push_back(i18n::genre(g));
        if (!parcourir_genre_.empty())
        {
            const auto it = std::find(genres.begin(), genres.end(), parcourir_genre_);
            if (it != genres.end())
                sel = 1 + static_cast<int>(it - genres.begin());
        }
        break;
    }
    case kCatPlatform:
        labels = {tr("All platforms"), "PS5", "PS4"};
        sel = filters_.platform == "ps5" ? 1 : filters_.platform == "ps4" ? 2 : 0;
        break;
    case kCatSource:
    {
        labels.push_back(tr("All sources"));
        const auto sources = source_choices(state.games);
        for (const auto &[id, label] : sources)
            labels.push_back(label);
        if (!filters_.sources.empty())
        {
            const auto it = std::find_if(sources.begin(), sources.end(),
                                          [this](const auto &s) { return s.first == filters_.sources.front(); });
            if (it != sources.end())
                sel = 1 + static_cast<int>(it - sources.begin());
        }
        break;
    }
    case kCatFormat:
    {
        labels.push_back(tr("All formats"));
        const std::vector<std::string> formats = format_choices(state.games);
        labels.insert(labels.end(), formats.begin(), formats.end());
        if (!filters_.formats.empty())
        {
            const auto it = std::find(formats.begin(), formats.end(), filters_.formats.front());
            if (it != formats.end())
                sel = 1 + static_cast<int>(it - formats.begin());
        }
        break;
    }
    case kCatTags:
    {
        labels.push_back(tr("All tags"));
        const std::vector<std::string> tags = catalogue_tags(state.games);
        for (const std::string &tag : tags)
        {
            const char *label = tag_label(tag);
            labels.push_back(label ? label : tag);
        }
        if (!filters_.tags.empty())
        {
            const auto it = std::find(tags.begin(), tags.end(), filters_.tags.front());
            if (it != tags.end())
                sel = 1 + static_cast<int>(it - tags.begin());
        }
        break;
    }
    case kCatRegion:
        labels = {tr("All regions"), "EUR", "USA", "JPN", "ASIA", tr("Unknown region")};
        for (int i = 0; i < static_cast<int>(std::size(kRegions)); ++i)
            if (filters_.region == kRegions[i])
                sel = i;
        break;
    case kCatSize:
        for (int i = 0; i < static_cast<int>(SizeFilter::count); ++i)
            labels.push_back(size_label(static_cast<SizeFilter>(i)));
        sel = static_cast<int>(filters_.size);
        break;
    case kCatHideInstalled:
        labels = {tr("Show installed"), tr("Hide installed")};
        sel = filters_.hide_installed ? 1 : 0;
        break;
    default: // kCatSort
        for (int i = 0; i < static_cast<int>(Sort::count); ++i)
            labels.push_back(sort_label(static_cast<Sort>(i)));
        sel = static_cast<int>(filters_.sort);
        break;
    }
    if (selected)
        *selected = std::clamp(sel, 0, std::max(0, static_cast<int>(labels.size()) - 1));
    return labels;
}

void BrowseScreen::parcourir_choose(int category, int option)
{
    const Snapshot &state = ctx_.store.state();
    switch (category)
    {
    case kCatGenre:
    {
        const std::vector<std::string> genres = genre_choices(state.games);
        parcourir_genre_ = (option <= 0 || option > static_cast<int>(genres.size()))
                                ? std::string()
                                : genres[static_cast<std::size_t>(option - 1)];
        break;
    }
    case kCatPlatform:
        filters_.platform = option == 1 ? "ps5" : option == 2 ? "ps4" : std::string();
        break;
    case kCatSource:
    {
        const auto sources = source_choices(state.games);
        filters_.sources.clear();
        if (option >= 1 && option <= static_cast<int>(sources.size()))
            filters_.sources.push_back(sources[static_cast<std::size_t>(option - 1)].first);
        break;
    }
    case kCatFormat:
    {
        const std::vector<std::string> formats = format_choices(state.games);
        filters_.formats.clear();
        if (option >= 1 && option <= static_cast<int>(formats.size()))
            filters_.formats.push_back(formats[static_cast<std::size_t>(option - 1)]);
        break;
    }
    case kCatTags:
    {
        const std::vector<std::string> tags = catalogue_tags(state.games);
        filters_.tags.clear();
        if (option >= 1 && option <= static_cast<int>(tags.size()))
            filters_.tags.push_back(tags[static_cast<std::size_t>(option - 1)]);
        break;
    }
    case kCatRegion:
        filters_.region = (option >= 0 && option < static_cast<int>(std::size(kRegions))) ? kRegions[option] : "";
        break;
    case kCatSize:
        filters_.size = static_cast<SizeFilter>(
            std::clamp(option, 0, static_cast<int>(SizeFilter::count) - 1));
        break;
    case kCatHideInstalled:
        filters_.hide_installed = option == 1;
        break;
    default: // kCatSort
        filters_.sort =
            static_cast<Sort>(std::clamp(option, 0, static_cast<int>(Sort::count) - 1));
        break;
    }
    parcourir_row_ = 0;
    parcourir_col_ = 0;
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
        if (!parcourir_genre_.empty())
        {
            std::string text = !game.genres.empty() ? game.genres : game.genre;
            const std::size_t cut = text.find(" / ");
            if (cut != std::string::npos)
                text.resize(cut);
            while (!text.empty() && text.back() == ' ')
                text.pop_back();
            if (text != parcourir_genre_)
                continue;
        }
        out.push_back(&game);
    }
    return out;
}

Intent BrowseScreen::update_parcourir(const InputFrame &input, Feedback &feedback)
{
    Intent intent;
    const std::vector<int> order = parcourir_order();
    parcourir_category_ = std::clamp(parcourir_category_, 0, static_cast<int>(order.size()) - 1);
    const int category = order[static_cast<std::size_t>(parcourir_category_)];

    if (parcourir_in_filters_)
    {
        int selected = 0;
        const std::vector<std::string> options = parcourir_options(category, &selected);
        parcourir_filter_row_ = std::clamp(parcourir_filter_row_, 0, std::max(0, static_cast<int>(options.size()) - 1));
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
            if (parcourir_filter_row_ < static_cast<int>(options.size()) - 1)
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
        else if (input.is_pressed(Action::jump_prev))
        {
            parcourir_category_ =
                (parcourir_category_ + static_cast<int>(order.size()) - 1) % static_cast<int>(order.size());
            int next_selected = 0;
            parcourir_options(order[static_cast<std::size_t>(parcourir_category_)], &next_selected);
            parcourir_filter_row_ = next_selected;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.is_pressed(Action::jump_next))
        {
            parcourir_category_ = (parcourir_category_ + 1) % static_cast<int>(order.size());
            int next_selected = 0;
            parcourir_options(order[static_cast<std::size_t>(parcourir_category_)], &next_selected);
            parcourir_filter_row_ = next_selected;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.is_pressed(Action::confirm))
        {
            feedback.play(hui::audio::Cue::select);
            parcourir_choose(category, parcourir_filter_row_);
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
            parcourir_in_filters_ = true;
            int selected = 0;
            parcourir_options(category, &selected);
            parcourir_filter_row_ = selected;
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
        return {{Button::cross, tr("Select")}, {Button::l2, tr("Filter"), Button::r2},
                {Button::triangle, tr("Favourite")}, {Button::l1, tr("Tabs"), Button::r1}};
    // Parcourir's own grid and Favoris (owner, 2026-12-30): Triangle toggles
    // favourite on the focused cover in both.
    return {{Button::cross, tr("Select")}, {Button::triangle, tr("Favourite")}, {Button::l1, tr("Tabs"), Button::r1}};
}

} // namespace orbit::clair
