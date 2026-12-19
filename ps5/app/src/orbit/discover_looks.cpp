// Géode - Discover: the focused game's art across the screen, chips and a line of games.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/appearance.hpp"
#include "orbit/i18n.hpp"
#include "orbit/look.hpp"
#include "orbit/screens.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <vector>

namespace orbit
{

namespace
{

// The genre in lowercase (IGDB's names are English).
std::string lower_genre(std::string text)
{
    for (char &c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}

} // namespace


Intent game_primary(const Snapshot &state, const Game &game)
{
    // Its download in Downloads, its copy in Library, or its page, where a
    // new download is set up.
    Intent intent;
    const CollectionState now = game_state(game, state.jobs, state.library_games());
    if (now.job != nullptr)
    {
        intent.kind = Intent::Kind::show_job;
        intent.id = now.job->id;
    }
    else if (now.kind == CollectionState::Kind::library && now.library != nullptr)
    {
        intent.kind = Intent::Kind::show_library;
        intent.id = now.library->title_id;
        intent.detail = now.library->source_key;
    }
    else
    {
        intent.kind = Intent::Kind::open_game;
        intent.id = game.id;
    }
    return intent;
}

// ---------------------------------------------------------------- Cinema

namespace
{
// Genre, year (or release date) and platform.
std::string cinema_kicker(const Game &game, bool dated)
{
    const bool ps4 = !game.releases.empty() && game.releases.front().platform == "ps4";
    std::string kicker;
    if (!game.genre.empty())
        kicker = i18n::genre(game.genre);
    if (dated && !game.release_date.empty())
        kicker += (kicker.empty() ? "" : " \xC2\xB7 ") + tr("Released {date}", {{"date", format_date(game.release_date)}});
    else if (game.release_date.size() >= 4)
        kicker += (kicker.empty() ? "" : " \xC2\xB7 ") + game.release_date.substr(0, 4);
    return kicker + (kicker.empty() ? "" : " \xC2\xB7 ") + std::string(ps4 ? "PS4" : "PS5");
}
} // namespace

cn::Stage cinema_stage(const Game &game, bool dated, float y)
{
    cn::Stage stage;
    stage.kicker = cinema_kicker(game, dated);
    stage.title = game.title;
    stage.tag = game.tagline;
    stage.y = y;
    return stage;
}

void cinema_strip(Context &ctx, hui::gfx::DrawList &out, const std::vector<int> &games, int at, std::string label, const std::vector<Game> *catalogue)
{
    // A window of frames round the focused game, each with its state.
    const Snapshot &state = ctx.store.state();
    std::vector<cn::Still> stills;
    const int first = at < 0 ? 0 : std::max(0, at - 4);
    const int last = std::min(static_cast<int>(games.size()) - 1, (at < 0 ? 0 : at) + 8);
    for (int i = first; i <= last; ++i)
    {
        const Game &g = (catalogue ? *catalogue : state.games)[static_cast<std::size_t>(games[static_cast<std::size_t>(i)])];
        cn::Still still;
        still.game = &g;
        const CollectionState gs = game_state(g, state.jobs, state.library_games());
        if (gs.label != nullptr && gs.label[0] != '\0')
            still.badge = tr(gs.label);
        stills.push_back(std::move(still));
    }
    cn::Strip strip;
    strip.label = !label.empty() || at < 0
                      ? std::move(label)
                      : tr("{n} of {count}", {{"n", i18n::count(at + 1)}, {"count", i18n::count(static_cast<long>(games.size()))}});
    if (at < 0)
    {
        strip.x = 100.0f;
        strip.y = 460.0f;
    }
    cn::draw_strip(ctx, out, stills, at < 0 ? -1 : at - first, strip);
}

namespace
{
int shelf_lines(const CinemaShelf &shelf)
{
    const int n = static_cast<int>(shelf.games->size());
    return shelf.grid ? std::max(1, (n + cn::kRowColumns - 1) / cn::kRowColumns) : 1;
}
float shelf_height(const CinemaShelf &shelf)
{
    const int lines = shelf_lines(shelf);
    return cn::kRowLabel + static_cast<float>(lines) * cn::kRowFrameH + static_cast<float>(lines - 1) * cn::kRowLineGap +
           cn::kRowSpace;
}
cn::Still cinema_still(const Snapshot &state, const Game &game)
{
    cn::Still still;
    still.game = &game;
    const CollectionState gs = game_state(game, state.jobs, state.library_games());
    if (gs.label != nullptr && gs.label[0] != '\0')
        still.badge = tr(gs.label);
    return still;
}
} // namespace

bool cinema_rows_move(std::vector<CinemaShelf> &shelves, int &shelf, Direction direction)
{
    if (shelf < 0 || shelf >= static_cast<int>(shelves.size()))
        return false;
    constexpr int kCols = cn::kRowColumns;
    CinemaShelf &here = shelves[static_cast<std::size_t>(shelf)];
    const int n = static_cast<int>(here.games->size());
    if (direction == Direction::left || direction == Direction::right)
    {
        // Along the line: a strip to its ends, a grid's line to its edges.
        const int step = direction == Direction::right ? 1 : -1;
        const int to = here.at + step;
        if (to < 0 || to >= n || (here.grid && to / kCols != here.at / kCols))
            return false;
        here.at = to;
        if (!here.grid)
            here.start = std::clamp(here.start, std::max(0, to - (kCols - 1)), to);
        return true;
    }
    if (direction != Direction::up && direction != Direction::down)
        return false;
    // Up and down keep the column the frame is in on screen.
    const int column = here.grid ? here.at % kCols : here.at - here.start;
    if (here.grid)
    {
        const int line = here.at / kCols + (direction == Direction::down ? 1 : -1);
        if (line >= 0 && line < shelf_lines(here))
        {
            here.at = std::min(n - 1, line * kCols + column);
            return true;
        }
    }
    const int to = shelf + (direction == Direction::down ? 1 : -1);
    if (to < 0 || to >= static_cast<int>(shelves.size()))
        return false;
    CinemaShelf &next = shelves[static_cast<std::size_t>(to)];
    const int count = static_cast<int>(next.games->size());
    if (next.grid)
        next.at = std::min(count - 1, (direction == Direction::down ? 0 : (shelf_lines(next) - 1) * kCols) + column);
    else
        next.at = std::min(count - 1, next.start + column);
    shelf = to;
    return true;
}

float cinema_rows_offset(const std::vector<CinemaShelf> &shelves, int shelf, float area)
{
    float offset = 0.0f, total = 0.0f;
    for (int i = 0; i < static_cast<int>(shelves.size()); ++i)
    {
        const CinemaShelf &s = shelves[static_cast<std::size_t>(i)];
        if (i < shelf)
            offset += shelf_height(s);
        else if (i == shelf && s.grid && s.at / cn::kRowColumns > 0)
            // A grid's later line at the top, its ring clear of the edge.
            offset += cn::kRowLabel + static_cast<float>(s.at / cn::kRowColumns) * (cn::kRowFrameH + cn::kRowLineGap) - 12.0f;
        total += shelf_height(s);
    }
    return std::clamp(offset, 0.0f, std::max(0.0f, total - area));
}

void draw_cinema_rows(Context &ctx, hui::gfx::DrawList &out, const std::vector<CinemaShelf> &shelves, int shelf, float top,
                      float bottom, float offset, bool page_focused)
{
    const Snapshot &state = ctx.store.state();
    constexpr int kCols = cn::kRowColumns;
    out.push_clip({0.0f, top, 1920.0f, bottom - top});
    float y = top - offset;
    for (int i = 0; i < static_cast<int>(shelves.size()) && y < bottom; ++i)
    {
        const CinemaShelf &s = shelves[static_cast<std::size_t>(i)];
        const float h = shelf_height(s);
        if (y + h < top)
        {
            y += h;
            continue;
        }
        // "NEW ON ORBIT · 3 OF 20" on the focused row, its count on the others.
        const long count = static_cast<long>(s.games->size());
        cn::draw_row_label(ctx, out,
                           s.label + " \xC2\xB7 " +
                               (i == shelf ? tr("{n} of {count}", {{"n", i18n::count(s.at + 1)}, {"count", i18n::count(count)}})
                                           : i18n::count(count)),
                           y);
        const float frames_y = y + cn::kRowLabel;
        const float pitch = cn::kRowFrameH + cn::kRowLineGap;
        const int first = s.grid ? std::max(0, static_cast<int>((top - frames_y) / pitch)) : 0;
        const int last = s.grid ? std::min(shelf_lines(s) - 1, static_cast<int>((bottom - frames_y) / pitch)) : 0;
        for (int line = first; line <= last; ++line)
        {
            // A grid's line, or the strip from its first frame on screen.
            const int from = s.grid ? line * kCols : s.start;
            const int to = s.grid ? std::min<int>(static_cast<int>(count), from + kCols)
                                  : std::min<int>(static_cast<int>(count), from + kCols + 1);
            std::vector<cn::Still> stills;
            for (int g = from; g < to; ++g)
                stills.push_back(cinema_still(state, (s.catalogue ? *s.catalogue : state.games)[static_cast<std::size_t>((*s.games)[static_cast<std::size_t>(g)])]));
            const int focused = page_focused && i == shelf && s.at >= from && s.at < to ? s.at - from : -1;
            cn::draw_row_frames(ctx, out, stills, focused, frames_y + static_cast<float>(line) * pitch);
        }
        y += h;
    }
    out.pop_clip();
}

int DiscoverScreen::cinema_shelf(const std::vector<int> &ids) const
{
    const auto it = std::find(ids.begin(), ids.end(), cn_collection_);
    return it == ids.end() ? 0 : static_cast<int>(it - ids.begin());
}

bool DiscoverScreen::page(int)
{
    // The rows are all on the page: L1 and R1 go straight to the next chapter.
    return false;
}


// ---------------------------------------------------------------- Géode

namespace
{
bool tagged(const Release &r, const char *tag)
{
    std::string t;
    for (const char c : r.tagline)
        if (c != ' ' && c != '\t')
            t.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return t == tag;
}

// One line of the DLC or Updates tab: a file on the server, an add-on the NAS lists for the game,
// or an update waiting for it.
struct PackRow
{
    std::string name, version, id; // id: the file to download (a DLC's), empty for an update
    double size = 0.0;
    bool dlc = false; // a DLC line: its game's picture on the left, the DLC's own title, its version and size
};

std::string without_pkg(std::string name)
{
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".pkg") == 0)
        name.resize(name.size() - 4);
    return name;
}

bool same_title(const std::string &a, const std::string &b)
{
    return !a.empty() && a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::toupper(static_cast<unsigned char>(x)) == std::toupper(static_cast<unsigned char>(y)); });
}

// A DLC's title without the release tags "Unlocker" and "DUPLEX" (any case).
std::string clean_dlc_title(const std::string &title)
{
    std::string out;
    std::size_t i = 0;
    while (i < title.size())
    {
        const std::size_t end = title.find_first_of(" .-_", i);
        const std::size_t stop = end == std::string::npos ? title.size() : end;
        std::string word = title.substr(i, stop - i), low = word;
        for (char &c : low)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (low != "unlocker" && low != "duplex")
            out += word;
        else if (!out.empty() && (out.back() == ' ' || out.back() == '-'))
            out.pop_back();
        if (end != std::string::npos)
            out += title[end];
        i = stop + 1;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '-' || out.back() == '.' || out.back() == '_'))
        out.pop_back();
    return out;
}

// What the game's panel lists under DLC (tag "DLC": its add-ons) or Updates (tag "UPDATES": the
// server's update files and the patches waiting for it), so the top bar needs no pages for them.
std::vector<PackRow> pack_list(const Snapshot &state, const Game &game, const char *tag)
{
    std::vector<PackRow> out;
    const bool dlc_tab = !std::strcmp(tag, "DLC");
    const auto add = [&](const std::string &name, const std::string &version, double size, const std::string &id = std::string())
    {
        for (const PackRow &row : out)
            if (row.name == name && row.version == version)
                return;
        out.push_back({name, version, id, size, dlc_tab});
    };
    // A DLC shows the title the server gives it, not the name of its file.
    const auto dlc_name = [](const Release &r, const std::string &fallback)
    { return clean_dlc_title(r.title.empty() ? without_pkg(r.filename.empty() ? fallback : r.filename) : r.title); };
    for (const Release &r : game.releases)
        if (tagged(r, tag))
            add(dlc_tab ? dlc_name(r, std::string()) : without_pkg(r.filename), r.version, r.size_bytes, dlc_tab ? r.id : std::string());
    if (dlc_tab)
    {
        for (const Game &addon : state.addons)
            if (addon.base_game_id == game.id)
                for (const Release &r : addon.releases)
                    add(dlc_name(r, addon.title), r.version, r.size_bytes, r.id);
    }
    else
    {
        const std::string title_id = game.releases.empty() ? game.id : game.releases.front().title_id;
        for (const GameUpdateItem &item : state.game_update_status.games)
            if (same_title(item.title_id, title_id) || same_title(item.title_id, game.id))
                add(tr("Update") + (item.name.empty() ? std::string() : " \xC2\xB7 " + item.name), item.version, item.size);
    }
    return out;
}

// The buttons of a game's page, in order: Download (0), Screenshots (1), Videos (2), and DLC (3) and Updates (4)
// only for a game that has some.
std::vector<int> page_actions(const Snapshot &state, const Game &game)
{
    std::vector<int> out{0, 1, 2};
    if (!pack_list(state, game, "DLC").empty())
        out.push_back(3);
    if (!pack_list(state, game, "UPDATES").empty())
        out.push_back(4);
    return out;
}

// The game's own file: the first one that isn't a DLC, an update or an app.
const Release *main_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (!tagged(r, "DLC") && !tagged(r, "UPDATES") && !tagged(r, "APPS"))
            return &r;
    return game.releases.empty() ? nullptr : &game.releases.front();
}

// The release that carries the game's screenshots and trailers: a Géode server's, which may not be
// the first one listed (the signed catalogue's entry for the same game comes before it).
const Release *media_release(const Game &game)
{
    for (const Release &r : game.releases)
        if (!tagged(r, "DLC") && !tagged(r, "UPDATES") && !tagged(r, "APPS") && (r.screenshots > 0 || !r.videos.empty()))
            return &r;
    return main_release(game);
}



constexpr int kCategories = 6; // Home, Explorer, (2 and 3 retired), Search, then App settings
constexpr int kHomeLatest = 12; // the games the Home "Nouveautés" grid shows (2 rows of 6); more is "Voir tout"

// Where each of vitrine Home's 4 static sections (gh_row_) starts, label included: enough
// room for the full-screen hero (1920x1080, Trending embedded in its lower part), then
// Nouveautés' 2 rows of covers+title+pill, then Genres' 2 rows of 266px tiles, then
// Collections' 1 row, before Éditeur.
constexpr float kVitrineHomeRowY[4] = {1112.0f, 2002.0f, 2732.0f, 3112.0f};
// The on-screen Y the *focused* row's own label scrolls to (see gh_vscroll_.target
// below) — a small on-screen margin, not kVitrineHomeRowY[0] itself (that's the
// hero's full 1080px height away, which would leave the focused row off-screen).
constexpr float kVitrineHomeRowPinY = 48.0f;
constexpr bool games_cat(int c) { return c >= 1 && c <= 4; } // the tiles that hold games (4: the search results)
void stroke_poly(hui::gfx::DrawList &list, const std::vector<float> &pts, float thickness, ui::Color color);
void draw_house_logo(hui::gfx::DrawList &list, float cx, float cy, float u, ui::Color c);
void draw_search_logo(hui::gfx::DrawList &list, float cx, float cy, float u, ui::Color c);
constexpr int kColumns = 5;    // covers per line on a category's screen
constexpr int kNewColumns = 6; // covers per line on the New/Genre/Publisher grid ("Voir tout")

// The first of a game's genres ("Shooter / Arcade" is a Shooter).
std::string first_genre(const Game &game)
{
    std::string text = !game.genres.empty() ? game.genres : game.genre;
    const std::size_t cut = text.find(" / ");
    if (cut != std::string::npos)
        text.resize(cut);
    while (!text.empty() && text.back() == ' ')
        text.pop_back();
    // Names too long for a filter: "Role-playing (RPG)" and "Hack and slash/Beat'em up".
    if (text == "Role-playing (RPG)")
        text = "Role-playing";
    else if (text.rfind("Hack and slash", 0) == 0)
        text = "Hack and slash";
    return text;
}


// Vitrine Home's Genres grid is always the mockup's 12 fixed tiles, in its own
// order, never filtered down or deduped from the catalogue — each image already
// carries its own title, so nothing is drawn over it. A genre too specific or
// oddly worded to match one of the 12 falls back to "Action" when "Voir tout"
// needs to decide which real games belong to a tile the user opened.
struct FixedGenre
{
    VitrineImage VitrineArt::*image;
    const char *label; // shown as the "Voir tout" title; not drawn on the tile itself
};
constexpr FixedGenre kFixedGenres[12] = {
    {&VitrineArt::action, "Action"},
    {&VitrineArt::arcade, "Arcade"},
    {&VitrineArt::driving, "Driving & Racing"},
    {&VitrineArt::fighting, "Fighting"},
    {&VitrineArt::horror, "Horror"},
    {&VitrineArt::kids, "Family"},
    {&VitrineArt::party, "Party & Music"},
    {&VitrineArt::platform, "Platformer"},
    {&VitrineArt::rpg, "Role-playing"},
    {&VitrineArt::shooter, "Shooter"},
    {&VitrineArt::simulation, "Simulation"},
    {&VitrineArt::sports, "Sports"},
};
// Vitrine Home's Collections row: 5 fixed cards, one per franchise. No server classification
// involved: a game belongs to one of these the moment its own title names the franchise (see
// title_matches_collection()), so this works on any catalogue, rescanned or not.
struct FixedCollection
{
    VitrineImage VitrineArt::*image;
    const char *id;    // this card's own key (kept distinct from label for i18n/display)
    const char *label; // shown as the "Voir tout" title
    const char *match; // lowercase phrase looked for in the game's title, apostrophes stripped
};
constexpr FixedCollection kFixedCollections[5] = {
    {&VitrineArt::nfs, "need-for-speed", "Need for Speed", "need for speed"},
    {&VitrineArt::lego, "lego", "LEGO", "lego"},
    {&VitrineArt::call_of_duty, "call-of-duty", "Call of Duty", "call of duty"},
    {&VitrineArt::assassins_creed, "assassins-creed", "Assassin's Creed", "assassins creed"},
    {&VitrineArt::resident_evil, "resident-evil", "Resident Evil", "resident evil"},
};
// Lowercases text and drops apostrophes (straight and curly), so "Assassin's Creed" and
// "Assassins Creed" both match kFixedCollections' apostrophe-free match phrases. Used for
// both game titles (Collections) and publisher names (Éditeur, below).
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
bool has_collection(const std::string &title, const std::string &id)
{
    for (const FixedCollection &c : kFixedCollections)
        if (id == c.id)
            return normalized(title).find(c.match) != std::string::npos;
    return false;
}

// Vitrine Home's Éditeur row: the 3 fixed banners, then the 6 icons below (2 per banner).
// Both are matched against the game's own publisher fields (PKG param.json's "publisher",
// and IGDB/RAWG's "publishers" when a scan fetched one) — both already populated at scan
// time, no new data needed. "match" can list several phrases separated by '|': PlayStation
// Studios has no single name that appears as a publisher, unlike Capcom or Ubisoft. An empty
// id means that icon's art isn't a publisher yet (still a plain decorative cover) and stays
// unwired — gh_pub_tile_'s index into this array lines up with the on-screen order (banners
// 0-2, icons 3-8).
struct FixedPublisher
{
    const char *id;
    const char *label;
    const char *match;
};
constexpr FixedPublisher kFixedPublishers[9] = {
    {"playstation-studios", "PlayStation Studios",
     "sony interactive entertainment|playstation studios|naughty dog|insomniac|sucker punch|guerrilla|"
     "santa monica studio|media molecule|polyphony digital|team asobi|bluepoint"},
    {"capcom", "Capcom", "capcom"},
    {"ubisoft", "Ubisoft", "ubisoft"},
    {"rockstar", "Rockstar Games", "rockstar"},
    {"ea", "EA", "electronic arts"},
    {"xbox-game-studios", "Xbox Game Studios", "xbox game studios|microsoft studios|microsoft game studios"},
    {"square-enix", "Square Enix", "square enix"},
    {"", "", ""}, // Crysis Remastered cover: not a publisher yet
    {"", "", ""}, // Cloudpunk cover: not a publisher yet
};
bool has_publisher(const Game &g, const std::string &id)
{
    for (const FixedPublisher &p : kFixedPublishers)
        if (id == p.id)
        {
            const std::string hay = normalized(g.publisher + " " + g.publishers);
            std::string_view candidates = p.match;
            for (std::size_t start = 0; start <= candidates.size();)
            {
                const std::size_t bar = candidates.find('|', start);
                const std::string_view needle = candidates.substr(start, bar == std::string_view::npos ? std::string_view::npos : bar - start);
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

std::string clock_text()
{
    const std::time_t now = std::time(nullptr) + static_cast<std::time_t>(look::utc_offset()) * 60;
    const std::tm *parts = std::gmtime(&now);
    char text[16] = "--:--";
    if (parts != nullptr)
        std::snprintf(text, sizeof text, "%02d:%02d", parts->tm_hour, parts->tm_min);
    return text;
}

const ui::Color kYellow = ui::Color::rgb(0xf4c542);
const ui::Color kBlue = ui::Color::rgb(0x3d7bff);
const ui::Color kWhite = ui::Color::rgb(0xffffff);
const ui::Color kClear{0, 0, 0, 0};
// Vitrine: the new Géode storefront look (Home only, for now).
const ui::Color kVitrineBg = ui::Color::rgb(0x1f1f1f);
const ui::Color kVitrineBlue = ui::Color::rgb(0x4b6bdc);

// The four rounded squares (Explorer): the icon's 32-unit drawing at u pixels a unit.
void draw_grid_logo(hui::gfx::DrawList &list, float cx, float cy, float u, ui::Color c)
{
    const float ox = cx - 16.0f * u, oy = cy - 16.0f * u;
    for (int k = 0; k < 4; ++k)
    {
        const float x = 3.9f + (k % 2) * 12.5f, y = 3.9f + (k / 2) * 12.5f;
        list.bordered_rect({ox + x * u, oy + y * u, 11.7f * u, 11.7f * u}, 4.1f * u, kClear, 2.2f * u, c);
    }
}

// The gear (Settings): a ring and eight teeth, as the big one.
void draw_gear_logo(hui::gfx::DrawList &list, float cx, float cy, float u, ui::Color c)
{
    list.ring(cx, cy, 9.6f * u, 4.54f * u, c);
    for (int k = 0; k < 8; ++k)
    {
        const float angle = static_cast<float>(k) * 0.785398f;
        const float tx = cx + 11.4f * u * std::cos(angle), ty = cy + 11.4f * u * std::sin(angle);
        list.rotated_rect({tx - 2.15f * u, ty - 3.1f * u, 4.3f * u, 6.2f * u}, 0.4f * u, angle + 1.570796f, c);
    }
}

// The PlayStation mark, filled, from three outlines in a 1092 x 840 drawing.
void draw_playstation_mark(hui::gfx::DrawList &list, float left, float cy, float width, ui::Color c)
{
    static const char *const kShapes[3] = {
        "M410 140C500 155 600 185 650 202C780 250 832 320 832 450C832 560 790 605 720 605C690 605 665 595 645 585V335C645 290 630 272 605 270C590 270 578 290 578 315V940L410 885Z",
        "M376 590V688L205 748C175 760 170 775 190 785C220 800 270 795 300 782L376 750V838C300 852 200 855 100 820C40 800 20 770 22 755C25 725 40 715 60 700C90 685 130 672 150 665Z",
        "M610 665C680 640 740 633 800 633C880 633 940 645 985 663C1030 678 1055 700 1057 725C1057 750 1030 790 975 822L610 927V830L880 735C910 722 912 705 880 695C840 685 800 695 785 706L610 767Z"};
    const float s = width / 1092.0f, ox = left, oy = cy - 420.0f * s - 120.0f * s + 120.0f * s;
    for (const char *shape : kShapes)
    {
        std::vector<float> pts;
        float cx = 0.0f, cy2 = 0.0f;
        const char *p = shape;
        char cmd = 0;
        const auto number = [&p]() { char *end = nullptr; const float v = std::strtof(p, &end); p = end; return v; };
        while (*p != '\0')
        {
            if (std::isalpha(static_cast<unsigned char>(*p)))
                cmd = *p++;
            if (cmd == 'Z')
                break;
            if (cmd == 'M' || cmd == 'L')
            {
                cx = number();
                cy2 = number();
            }
            else if (cmd == 'H')
                cx = number();
            else if (cmd == 'V')
                cy2 = number();
            else if (cmd == 'C')
            {
                const float x1 = number(), y1 = number(), x2 = number(), y2 = number(), x3 = number(), y3 = number();
                for (int i = 1; i <= 12; ++i)
                {
                    const float u = static_cast<float>(i) / 12.0f, v = 1.0f - u;
                    const float a = v * v * v, b = 3.0f * v * v * u, d = 3.0f * v * u * u, e = u * u * u;
                    pts.push_back(ox + (a * cx + b * x1 + d * x2 + e * x3) * s);
                    pts.push_back(oy + (a * cy2 + b * y1 + d * y2 + e * y3 - 120.0f) * s);
                }
                cx = x3;
                cy2 = y3;
                continue;
            }
            pts.push_back(ox + cx * s);
            pts.push_back(oy + (cy2 - 120.0f) * s);
        }
        list.polygon(pts.data(), static_cast<int>(pts.size() / 2), c);
    }
}

// A thin white line that fades away at both ends.
void fading_line(hui::gfx::DrawList &list, float x, float top, float height)
{
    const float half = height * 0.5f;
    list.gradient_rect({x, top, 3.0f, half}, 0.0f, ui::Color::rgb(0xffffff, 0.0f), ui::Color::rgb(0xffffff, 0.95f));
    list.gradient_rect({x, top + half, 3.0f, half}, 0.0f, ui::Color::rgb(0xffffff, 0.95f), ui::Color::rgb(0xffffff, 0.0f));
}

// Small tracked upper-case text (Explorer's DÉCOUVRIR / EXPLORER / RECHERCHER tabs),
// the engine's own established style for tracked caps labels. Returns the text's width.
float tabs_text(hui::gfx::DrawList &list, const hui::ui::FontRef &font, std::string_view value, float x, float baseline, float size, ui::Color color)
{
    const std::string up = hui::ui::upper(value);
    return hui::ui::text(list, font, up, x, baseline, size, color, ui::Align::left, size * 0.26f);
}

// Explorer's filter checkboxes: an 18x18 rounded box, filled and checked when on.
void draw_checkbox(hui::gfx::DrawList &list, const hui::ui::FontRef &font, float x, float y, bool on)
{
    if (on)
        list.rounded_rect({x, y, 18.0f, 18.0f}, 4.0f, kVitrineBlue);
    else
        list.bordered_rect({x, y, 18.0f, 18.0f}, 4.0f, kClear, 1.5f, ui::Color::rgb(0xffffff, 0.35f));
    if (on)
        ui::text(list, font, "\xE2\x9C\x93", x + 3.0f, y + 14.5f, 12.0f, kWhite); // a checkmark
}

// The DÉCOUVRIR / EXPLORER / RECHERCHER tabs, identical on every vitrine screen that has
// them (Home, Explorer): same position, same tracked-caps style, the active one underlined.
// active: 0 Discover, 1 Explore, 2 Search.
void draw_geode_tabs(hui::gfx::DrawList &list, const ui::Type &type, float x, float baseline, int active)
{
    const ui::Color inactive = ui::Color::rgb(0x6b7399);
    constexpr float kGap = 36.0f, kSize = 18.0f;
    float ux = x, uw = 0.0f;
    float w = tabs_text(list, type.semibold, tr("Discover"), x, baseline, kSize, active == 0 ? kWhite : inactive);
    if (active == 0) { ux = x; uw = w; }
    x += w + kGap;
    w = tabs_text(list, type.semibold, tr("Explore"), x, baseline, kSize, active == 1 ? kWhite : inactive);
    if (active == 1) { ux = x; uw = w; }
    x += w + kGap;
    w = tabs_text(list, type.semibold, tr("Search"), x, baseline, kSize, active == 2 ? kWhite : inactive);
    if (active == 2) { ux = x; uw = w; }
    list.rounded_rect({ux, baseline + 12.0f, uw, 3.0f}, 1.5f, kVitrineBlue);
}
} // namespace

void DiscoverScreen::geode_rebuild()
{
    const Snapshot &state = ctx_.store.state();
    gh_serial_ = state.catalog_serial;
    gh_cats_.assign(5, GeodeCategory{});
    gh_cats_[0].label = tr("Home");
    gh_cats_[1].label = tr("Explore"); // every real game, PS5 and PS4 alike (2 and 3 are retired)
    gh_cats_[4].label = tr("Search");
    std::vector<int> order(state.games.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b)
                     { return lower_genre(state.games[static_cast<std::size_t>(a)].title) < lower_genre(state.games[static_cast<std::size_t>(b)].title); });
    for (const int index : order)
    {
        const Game &game = state.games[static_cast<std::size_t>(index)];
        if (game_category(game) != Category::game)
            continue; // Applications (homebrew) no longer has a category screen
        if (game.platform == "ps4" && state.system.ps4_hidden)
            continue;
        gh_cats_[1].games.push_back(index);
    }
    // Home: the latest additions, newest first (the release that was added last decides).
    {
        std::vector<std::pair<std::string, int>> added;
        for (std::size_t i = 0; i < state.games.size(); ++i)
        {
            const Game &game = state.games[i];
            if (game_category(game) != Category::game)
                continue;
            std::string when;
            for (const Release &r : game.releases)
                when = std::max(when, r.added_at);
            added.emplace_back(when, static_cast<int>(i));
        }
        std::stable_sort(added.begin(), added.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        for (std::size_t i = 0; i < added.size() && i < static_cast<std::size_t>(kHomeLatest); ++i)
            gh_cats_[0].games.push_back(added[i].second);
        // "Voir tout": the same newest-first order, without the Home rail's cap.
        gh_new_games_.clear();
        for (const auto &[when, index] : added)
            gh_new_games_.push_back(index);
        gh_new_tile_ = std::clamp(gh_new_tile_, 0, std::max(0, static_cast<int>(geode_new_visible().size()) - 1));
    }
    // Vitrine "Genres" grid: always the 12 fixed tiles (kFixedGenres), not derived
    // from the catalogue (Collections and Éditeur are fixed tiles too; see draw_geode_home).
    gh_genre_tile_ = std::clamp(gh_genre_tile_, 0, 11);
    geode_search();
    const int tiles = gh_cat_ < 5 ? static_cast<int>(gh_cats_[static_cast<std::size_t>(gh_cat_)].games.size()) : 0;
    gh_tile_ = std::clamp(gh_tile_, 0, std::max(0, tiles - 1));
}

std::vector<std::string> DiscoverScreen::geode_genres() const
{
    // Explorer's "Genre" group of the Filtres panel: every genre actually present in the
    // catalogue, most common first (Plateforme is its own, fixed PS5/PS4 group instead).
    std::vector<std::string> out;
    if (gh_cat_ != 1 || gh_cat_ >= static_cast<int>(gh_cats_.size()))
        return out;
    const Snapshot &state = ctx_.store.state();
    std::map<std::string, int> counts;
    for (const int index : gh_cats_[static_cast<std::size_t>(gh_cat_)].games)
    {
        const std::string genre = first_genre(state.games[static_cast<std::size_t>(index)]);
        if (!genre.empty())
            ++counts[genre];
    }
    std::vector<std::pair<std::string, int>> sorted(counts.begin(), counts.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (const auto &[genre, count] : sorted)
        out.push_back(genre);
    return out;
}

std::vector<int> DiscoverScreen::geode_visible() const
{
    if (gh_cat_ < 0 || gh_cat_ >= static_cast<int>(gh_cats_.size()))
        return {};
    if (gh_cat_ == 4)
        return gh_cats_[4].games; // Search results: no filter, just the matches
    if (gh_cat_ != 1)
        return {};
    std::vector<int> out;
    for (const int index : gh_cats_[static_cast<std::size_t>(gh_cat_)].games)
    {
        const Game &g = ctx_.store.state().games[static_cast<std::size_t>(index)];
        if (g.platform == "ps5" && !gh_ps5_)
            continue;
        if (g.platform == "ps4" && !gh_ps4_)
            continue;
        if (!gh_genre_sel_.empty())
        {
            const std::string genre = first_genre(g);
            if (std::find(gh_genre_sel_.begin(), gh_genre_sel_.end(), genre) == gh_genre_sel_.end())
                continue;
        }
        out.push_back(index);
    }
    // gh_cats_[1].games is already Title A-Z (geode_rebuild's own sort), so gh_sort_==0 needs
    // nothing further; the other two orders (Explorer's "Sort by" button) are applied here.
    if (gh_sort_ == 1)
        std::reverse(out.begin(), out.end());
    else if (gh_sort_ == 2)
    {
        const Snapshot &state = ctx_.store.state();
        std::stable_sort(out.begin(), out.end(), [&](int a, int b)
        {
            std::string wa, wb;
            for (const Release &r : state.games[static_cast<std::size_t>(a)].releases)
                wa = std::max(wa, r.added_at);
            for (const Release &r : state.games[static_cast<std::size_t>(b)].releases)
                wb = std::max(wb, r.added_at);
            return wa > wb;
        });
    }
    return out;
}

std::vector<DiscoverScreen::GeodeFilterRow> DiscoverScreen::geode_filter_rows() const
{
    // The mockup's panel also has "Type de média" (Jeu/Extension/Pack) and "Fonctionnalités"
    // (Solo/Multijoueur/Coop/Crossplay) groups, but nothing in the catalogue says which of
    // those apply to a given game — shipping them would mean either fabricated filtering or
    // inert checkboxes with new, not-yet-translated strings. Left out until there's real
    // per-game data for them; Plateforme and Genre below are both real and fully wired.
    std::vector<GeodeFilterRow> out;
    out.push_back({0, 0, "PS5", gh_ps5_});
    out.push_back({0, 1, "PS4", gh_ps4_});
    const std::vector<std::string> genres = geode_genres();
    for (int i = 0; i < static_cast<int>(genres.size()); ++i)
    {
        const std::string &genre = genres[static_cast<std::size_t>(i)];
        const bool on = std::find(gh_genre_sel_.begin(), gh_genre_sel_.end(), genre) != gh_genre_sel_.end();
        out.push_back({3, i, i18n::genre(genre), on});
    }
    return out;
}

// "Voir tout": gh_new_games_ (every real game, newest first) after the platform filter,
// and, when opened from a Home Genres, Éditeur or Collections tile, that genre, publisher
// or collection.
std::vector<int> DiscoverScreen::geode_new_visible() const
{
    if (gh_new_platform_ == 0 && gh_new_genre_.empty() && gh_new_publisher_.empty() && gh_new_collection_.empty())
        return gh_new_games_;
    std::vector<int> out;
    const Snapshot &state = ctx_.store.state();
    for (const int index : gh_new_games_)
    {
        const Game &g = state.games[static_cast<std::size_t>(index)];
        if (gh_new_platform_ != 0 && (gh_new_platform_ == 2) != (g.platform == "ps4"))
            continue;
        if (!gh_new_genre_.empty() && genre_kind_of(first_genre(g)) != genre_kind_of(gh_new_genre_))
            continue;
        if (!gh_new_publisher_.empty() && !has_publisher(g, gh_new_publisher_))
            continue;
        if (!gh_new_collection_.empty() && !has_collection(g.title, gh_new_collection_))
            continue;
        out.push_back(index);
    }
    return out;
}

// The games whose title holds the typed text (the Search tile's results), by title.
void DiscoverScreen::geode_search()
{
    std::vector<int> &found = gh_cats_[4].games;
    found.clear();
    std::string needle = gh_query_;
    for (char &c : needle)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::size_t first = needle.find_first_not_of(' ');
    if (first == std::string::npos)
        return;
    needle = needle.substr(first, needle.find_last_not_of(' ') - first + 1);
    const Snapshot &state = ctx_.store.state();
    for (std::size_t i = 0; i < state.games.size(); ++i)
    {
        std::string title = state.games[i].title;
        for (char &c : title)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (title.find(needle) != std::string::npos)
            found.push_back(static_cast<int>(i));
    }
    std::stable_sort(found.begin(), found.end(), [&](int a, int b) { return state.games[static_cast<std::size_t>(a)].title < state.games[static_cast<std::size_t>(b)].title; });
}

const Game *DiscoverScreen::geode_game() const
{
    // "Voir tout" (Nouveautés, expanded) has its own list and its own focus index.
    if (gh_screen_ == 5 || (gh_screen_ >= 2 && gh_from_new_))
    {
        const std::vector<int> list = geode_new_visible();
        if (gh_new_tile_ < 0 || gh_new_tile_ >= static_cast<int>(list.size()))
            return nullptr;
        return &ctx_.store.state().games[static_cast<std::size_t>(list[static_cast<std::size_t>(gh_new_tile_)])];
    }
    // Trending (hero row, gh_row_==-1): its own 3-game list, keyed by gh_trend_tile_,
    // never the Nouveautés gh_tile_ that "home" below reads for every other row.
    if ((gh_screen_ == 0 && gh_row_ == -1) || (gh_screen_ >= 2 && gh_from_trending_))
        return geode_trending_game();
    if (gh_cat_ < 0 || gh_cat_ >= static_cast<int>(gh_cats_.size()))
        return nullptr;
    const bool home = gh_screen_ == 0 || (gh_screen_ >= 2 && gh_from_home_);
    const std::vector<int> list = home ? gh_cats_[static_cast<std::size_t>(gh_cat_)].games : geode_visible();
    if (gh_tile_ < 0 || gh_tile_ >= static_cast<int>(list.size()))
        return nullptr;
    return &ctx_.store.state().games[static_cast<std::size_t>(list[static_cast<std::size_t>(gh_tile_)])];
}

const Game *DiscoverScreen::geode_trending_game() const
{
    if (gh_cats_.empty())
        return nullptr;
    const Snapshot &state = ctx_.store.state();
    const std::vector<int> &ids = gh_cats_[0].games;
    const int n = static_cast<int>(ids.size());
    if (n == 0)
        return nullptr;
    std::vector<int> trending = trending_games(state.games);
    if (trending.empty())
        for (int i = 0; i < 3 && i < n; ++i)
            trending.push_back(ids[static_cast<std::size_t>((n - 1 - i + n) % n)]);
    const int trend_n = static_cast<int>(trending.size());
    const int trend_focus = std::clamp(gh_trend_tile_, 0, trend_n - 1);
    return &state.games[static_cast<std::size_t>(trending[static_cast<std::size_t>(trend_focus)])];
}

Intent DiscoverScreen::update_geode(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    gh_focused_ = focused;
    Intent intent;
    if (catalog_serial_ != ctx_.store.state().catalog_serial)
        rebuild();
    if (gh_serial_ != ctx_.store.state().catalog_serial)
        geode_rebuild();
    const Snapshot &state = ctx_.store.state();
    const Game *game = geode_game();
    if (gh_screen_ >= 2 && gh_screen_ != 4 && game == nullptr)
        gh_screen_ = 0; // the game is gone (the catalogue changed)
    const auto favourite = [&]
    {
        if (game != nullptr && state.paired && state.link == Link::online && !ctx_.store.favourite_action().busy)
        {
            ctx_.store.set_favourite(game->id, !state.favourite(game->id));
            feedback.play(hui::audio::Cue::toggle);
        }
        else
            refuse(feedback, input);
    };
    const auto open_search = [&](bool clear)
    {
        if (clear)
        {
            gh_query_.clear();
            geode_search();
        }
        // Search: the keyboard, over the sky.
        xb::keyboard_look(gh_kb_.style, false);
        gh_kb_.style.panel = false;
        gh_kb_.style.surfaces = false;
        gh_kb_.style.binding_glyphs = false;
        gh_kb_.style.gap = 8.0f;
        gh_kb_.style.label_size = 36.0f;
        gh_kb_.style.wide_label_size = 20.0f;
        gh_kb_.style.theme.primary = kVitrineBlue;
        gh_kb_.style.theme.on_primary = kWhite;
        gh_kb_.style.bindings = hui::ui::KeyboardBindings::standard();
        gh_kb_.style.max_length = 40;
        gh_kb_.style.done_label = tr("Done");
        gh_kb_.style.space_label = tr("Space");
        gh_kb_.set_azerty(ctx_.azerty);
        gh_kb_.set_bounds({580.0f, 560.0f, 760.0f, 380.0f});
        gh_kb_.enter();
        gh_kb_.set_length(static_cast<int>(gh_query_.size()));
        gh_screen_ = 4;
        feedback.play(hui::audio::Cue::modal_open);
    };
    const auto set_cat = [&](int to)
    {
        // PS5 and Applications (2, 3) are retired: Explorer (1) covers every game now.
        if (to == 2 || to == 3)
            to = to > gh_cat_ ? 4 : 1;
        if (to < 0 || to >= kCategories || to == gh_cat_)
        {
            refuse(feedback, input);
            return;
        }
        gh_cat_ = to;
        gh_tile_ = 0;
        gh_row_ = -1; // vitrine Home resets to the hero/Trending row
        gh_filter_row_ = 0;
        gh_filters_ = false;
        gh_ps5_ = true;
        gh_ps4_ = true;
        gh_genre_sel_.clear();
        gh_sort_ = 0;
        feedback.play(hui::audio::Cue::tab);
        // Vitrine: L1/R1 jump straight into the category's own page — there is no
        // intermediate "preview row" screen left (an empty category's grid just
        // says so, via the existing "Nothing here yet" message).
        if (to == 0)
        {
            gh_screen_ = 0;
            gh_bar_ = true;
        }
        else if (to == 4)
            open_search(true);
        else if (to == 5)
            intent.kind = Intent::Kind::open_settings;
        else
            gh_screen_ = 1;
    };
    const bool prev = input.is_pressed(Action::page_prev);
    const bool next = input.is_pressed(Action::page_next);
    const bool back = input.is_pressed(Action::back);
    const bool confirm = input.is_pressed(Action::confirm);
    const bool left = input.nav == Direction::left;
    const bool right = input.nav == Direction::right;
    const bool up = input.nav == Direction::up;
    const bool down = input.nav == Direction::down;
    const auto step_to = [&](int &value, int to, int count)
    {
        if (to >= 0 && to < count)
        {
            value = to;
            feedback.play(hui::audio::Cue::focus);
            return true;
        }
        refuse(feedback, input);
        return false;
    };

    if (focused && gh_screen_ == 0 && gh_cat_ == 0)
    {
        // Vitrine Home: no bottom category bar here, just a vertically scrolling
        // page of 5 static sections (gh_row_: -1 Trending, 0 Nouveautés, 1 Genres,
        // 2 Collections, 3 Éditeur), each a fixed grid — no horizontal scrolling
        // past its own tiles; "Voir tout" (gh_screen_==5) is the only way to see
        // more. Trending (row -1, embedded in the hero) indexes its 3 cards
        // through gh_trend_tile_. Nouveautés (row 0) keeps indexing
        // gh_cats_[0].games through gh_tile_ the same way geode_game() already
        // expects for the home screen; Genres (row 1) indexes the 12 fixed
        // kFixedGenres through gh_genre_tile_; Collections (row 2) indexes its 5
        // fixed tiles through gh_coll_tile_. Éditeur (row 3) isn't a uniform grid
        // — 3 wide banners over a row of 6 small icons — so it gets its own
        // stepping below instead of the generic kHomeCols one; gh_pub_tile_ is
        // 0-2 for the banners, 3-8 for the icons (offset by 3). Trending now
        // shows and drives the hero from real curated games (see
        // draw_geode_home); Collections now opens "Voir tout" filtered by
        // kFixedCollections too (see the confirm handling below), but confirm
        // still refuses on Trending and Éditeur — opening a game from there
        // isn't wired up yet.
        constexpr int kHomeCols = 6;
        constexpr int kPubBanners = 3, kPubIcons = 6, kPubCount = kPubBanners + kPubIcons;
        constexpr int trend_count = 3;
        const int nouveautes_count = static_cast<int>(gh_cats_[0].games.size());
        constexpr int genres_count = 12;
        constexpr int coll_count = 5;
        const auto row_tile = [&]() -> int * {
            if (gh_row_ == -1)
                return &gh_trend_tile_;
            if (gh_row_ == 0)
                return &gh_tile_;
            if (gh_row_ == 1)
                return &gh_genre_tile_;
            if (gh_row_ == 2)
                return &gh_coll_tile_;
            if (gh_row_ == 3)
                return &gh_pub_tile_;
            return nullptr;
        };
        const auto row_count = [&]() {
            return gh_row_ == -1 ? trend_count : gh_row_ == 0 ? nouveautes_count : gh_row_ == 1 ? genres_count : gh_row_ == 2 ? coll_count : gh_row_ == 3 ? kPubCount : 0;
        };
        // The column a row-switch (up/down past this section's own top/bottom) should carry
        // over, so the new section is entered under the same column instead of always its
        // first tile — like a single grid would, the way "Voir tout" (kNewColumns) already
        // works. Éditeur's "column" is the icon under each banner (banner i == icon 2i).
        const auto col_of = [&](int row) {
            if (row == 3)
                return gh_pub_tile_ < kPubBanners ? gh_pub_tile_ * 2 : gh_pub_tile_ - kPubBanners;
            if (row == -1)
                return gh_trend_tile_ % kHomeCols;
            if (row == 0)
                return gh_tile_ % kHomeCols;
            if (row == 1)
                return gh_genre_tile_ % kHomeCols;
            if (row == 2)
                return gh_coll_tile_ % kHomeCols;
            return 0;
        };
        // from_below: arriving because the player pressed up (so this section's *last* row —
        // closest to where they came from — not its first); Éditeur's "last row" is its icons.
        const auto enter_row = [&](int col, bool from_below) {
            if (gh_row_ == 3)
            {
                gh_pub_tile_ = from_below ? kPubBanners + std::clamp(col, 0, kPubIcons - 1)
                                          : std::clamp(col / 2, 0, kPubBanners - 1);
                return;
            }
            int *tile = row_tile();
            const int count = row_count();
            if (tile == nullptr || count <= 0)
                return;
            const int last_row = (count - 1) / kHomeCols;
            *tile = std::min((from_below ? last_row : 0) * kHomeCols + col, count - 1);
        };
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else if (up || down)
        {
            bool moved = false;
            if (gh_row_ == 3)
            {
                if (down && gh_pub_tile_ < kPubBanners)
                {
                    gh_pub_tile_ = kPubBanners + gh_pub_tile_ * 2; // the left icon under this banner
                    moved = true;
                }
                else if (up && gh_pub_tile_ >= kPubBanners)
                {
                    gh_pub_tile_ = (gh_pub_tile_ - kPubBanners) / 2; // the banner above this icon
                    moved = true;
                }
            }
            else
            {
                int *tile = row_tile();
                const int count = row_count();
                if (tile != nullptr && count > 0)
                {
                    const int to = *tile + (down ? kHomeCols : -kHomeCols);
                    if (to >= 0 && to < count)
                    {
                        *tile = to;
                        moved = true;
                    }
                }
            }
            if (moved)
                feedback.play(hui::audio::Cue::focus);
            else if (down && gh_row_ < 3)
            {
                const int col = col_of(gh_row_);
                ++gh_row_;
                enter_row(col, false);
                feedback.play(hui::audio::Cue::focus);
            }
            else if (up && gh_row_ > -1)
            {
                const int col = col_of(gh_row_);
                --gh_row_;
                enter_row(col, true);
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (left || right)
        {
            if (gh_row_ == 3)
            {
                const bool on_banner = gh_pub_tile_ < kPubBanners;
                const int row_lo = on_banner ? 0 : kPubBanners;
                const int row_hi = on_banner ? kPubBanners : kPubCount;
                const int to = gh_pub_tile_ + (right ? 1 : -1);
                if (to >= row_lo && to < row_hi)
                {
                    gh_pub_tile_ = to;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else
            {
                int *tile = row_tile();
                const int count = row_count();
                if (tile != nullptr && count > 0)
                {
                    const int row_lo = (*tile / kHomeCols) * kHomeCols;
                    const int row_hi = std::min(count, row_lo + kHomeCols);
                    const int to = *tile + (right ? 1 : -1);
                    if (to >= row_lo && to < row_hi)
                    {
                        *tile = to;
                        feedback.play(hui::audio::Cue::focus);
                    }
                    else
                        refuse(feedback, input);
                }
                else
                    refuse(feedback, input);
            }
        }
        else if (confirm)
        {
            if (gh_row_ == 0 && game != nullptr)
            {
                gh_from_home_ = true;
                gh_from_new_ = false;
                gh_from_trending_ = false;
                gh_screen_ = 2;
                gh_action_ = 0;
                feedback.play(hui::audio::Cue::select);
            }
            else if (gh_row_ == 1 && gh_genre_tile_ >= 0 && gh_genre_tile_ < genres_count)
            {
                // A genre tile: "Voir tout", filtered to that genre.
                gh_new_genre_ = kFixedGenres[gh_genre_tile_].label;
                gh_new_publisher_.clear();
                gh_new_collection_.clear();
                gh_new_platform_ = 0;
                gh_new_tile_ = 0;
                gh_new_grid_.snap(0.0f);
                gh_screen_ = 5;
                feedback.play(hui::audio::Cue::select);
            }
            else if (gh_row_ == 2 && gh_coll_tile_ >= 0 && gh_coll_tile_ < 5)
            {
                // A Collections tile: "Voir tout", filtered to that collection.
                gh_new_collection_ = kFixedCollections[gh_coll_tile_].id;
                gh_new_genre_.clear();
                gh_new_publisher_.clear();
                gh_new_platform_ = 0;
                gh_new_tile_ = 0;
                gh_new_grid_.snap(0.0f);
                gh_screen_ = 5;
                feedback.play(hui::audio::Cue::select);
            }
            else if (gh_row_ == 3 && gh_pub_tile_ >= 0 && gh_pub_tile_ < 9 && *kFixedPublishers[gh_pub_tile_].id)
            {
                // A Publisher banner or icon: "Voir tout", filtered to that publisher group.
                // (A couple of the icons are still plain decorative covers, not wired yet —
                // kFixedPublishers leaves those with an empty id, so confirm does nothing there.)
                gh_new_publisher_ = kFixedPublishers[gh_pub_tile_].id;
                gh_new_genre_.clear();
                gh_new_collection_.clear();
                gh_new_platform_ = 0;
                gh_new_tile_ = 0;
                gh_new_grid_.snap(0.0f);
                gh_screen_ = 5;
                feedback.play(hui::audio::Cue::select);
            }
            else if (gh_row_ == -1 && geode_trending_game() != nullptr)
            {
                // A Trending card (or the hero itself): its game page — geode_game()
                // reads gh_trend_tile_'s game via gh_from_trending_, not gh_tile_.
                gh_from_home_ = false;
                gh_from_new_ = false;
                gh_from_trending_ = true;
                gh_screen_ = 2;
                gh_action_ = 0;
                feedback.play(hui::audio::Cue::select);
            }
            else
                refuse(feedback, input);
        }
        else if (back)
            refuse(feedback, input);
        else if (input.is_pressed(Action::north) && gh_row_ == 0)
            favourite();
        else if (input.is_pressed(Action::west) && gh_row_ == 0)
        {
            // Square, on Nouveautés: "Voir tout", the whole catalogue newest first.
            gh_new_genre_.clear();
            gh_new_publisher_.clear();
            gh_new_collection_.clear();
            gh_new_platform_ = 0;
            gh_new_tile_ = 0;
            gh_new_grid_.snap(0.0f);
            gh_screen_ = 5;
            feedback.play(hui::audio::Cue::select);
        }
    }
    else if (focused && gh_screen_ == 0)
    {
        const int games = games_cat(gh_cat_) ? static_cast<int>(gh_cats_[static_cast<std::size_t>(gh_cat_)].games.size()) : 0;
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else if (gh_bar_)
        {
            if (left || right)
                set_cat(gh_cat_ + (right ? 1 : -1));
            else if (up)
            {
                if (games > 0 && gh_cat_ != 4)
                {
                    gh_bar_ = false;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (down)
                refuse(feedback, input);
            else if (confirm)
            {
                if (gh_cat_ == 5)
                {
                    intent.kind = Intent::Kind::open_settings;
                    feedback.play(hui::audio::Cue::modal_open);
                }
                else if (gh_cat_ == 4)
                    open_search(false);
                else if (games > 0)
                {
                    gh_screen_ = 1;
                    gh_tile_ = 0;
                    gh_filter_row_ = 0;
                    gh_filters_ = false;
                    feedback.play(hui::audio::Cue::select);
                }
                else
                    refuse(feedback, input);
            }
        }
        else
        {
            if (left || right)
            {
                int to = gh_tile_;
                step_to(to, gh_tile_ + (right ? 1 : -1), games);
                gh_tile_ = to;
            }
            else if (down || back)
            {
                gh_bar_ = true;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (up)
                refuse(feedback, input);
            else if (confirm && game != nullptr)
            {
                gh_from_home_ = true;
                gh_from_new_ = false;
                gh_from_trending_ = false;
                gh_screen_ = 2;
                gh_action_ = 0;
                feedback.play(hui::audio::Cue::select);
            }
            else if (input.is_pressed(Action::north))
                favourite();
        }
    }
    else if (focused && gh_screen_ == 4)
    {
        // The tabs now shown here are the same L1/R1-driven ones as every other vitrine
        // screen, so L1/R1 must leave the keyboard the same way, instead of doing nothing.
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else
        {
            const hui::ui::Event event = gh_kb_.handle(input, feedback);
            bool changed = false;
            for (int i = 0; i < gh_kb_.erased(); ++i)
            {
                while (!gh_query_.empty() && (static_cast<unsigned char>(gh_query_.back()) & 0xc0) == 0x80)
                    gh_query_.pop_back();
                if (!gh_query_.empty())
                    gh_query_.pop_back();
                changed = true;
            }
            if (!gh_kb_.typed().empty())
            {
                gh_query_ += gh_kb_.typed();
                changed = true;
            }
            if (changed)
            {
                gh_kb_.set_length(static_cast<int>(gh_query_.size()));
                geode_search();
            }
            if (event == hui::ui::Event::cancelled)
            {
                // Circle: back to the tiles, Search still selected.
                gh_screen_ = 0;
                gh_bar_ = true;
                feedback.play(hui::audio::Cue::modal_close);
            }
            else if (event == hui::ui::Event::activated)
            {
                if (!gh_cats_[4].games.empty())
                {
                    gh_cat_ = 4;
                    gh_screen_ = 1;
                    gh_tile_ = 0;
                    gh_filter_ = 0;
                    gh_filters_ = false;
                    feedback.play(hui::audio::Cue::select);
                }
                else
                    refuse(feedback, input);
            }
        }
    }
    else if (focused && gh_screen_ == 1 && gh_cat_ == 4)
    {
        // Search results: unchanged — the "New search"/"Home" picker on the left, the
        // matches on the right.
        const int total = static_cast<int>(geode_visible().size());
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else if (gh_filters_)
        {
            if (up || down)
            {
                int to = gh_filter_;
                if (step_to(to, gh_filter_ + (down ? 1 : -1), 2))
                    gh_filter_ = to;
            }
            else if (confirm && gh_filter_ == 0)
                open_search(true);
            else if (confirm && gh_filter_ == 1)
            {
                gh_cat_ = 0;
                gh_screen_ = 0;
                gh_bar_ = true;
                gh_tile_ = 0;
                feedback.play(hui::audio::Cue::modal_close);
            }
            else if (right)
            {
                if (total > 0)
                {
                    gh_filters_ = false;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (left)
                refuse(feedback, input);
            else if (back)
                open_search(false);
        }
        else
        {
            if (left)
            {
                if (gh_tile_ % kColumns == 0)
                {
                    gh_filters_ = true;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    --gh_tile_, feedback.play(hui::audio::Cue::focus);
            }
            else if (right)
            {
                if (gh_tile_ % kColumns < kColumns - 1 && gh_tile_ + 1 < total)
                    ++gh_tile_, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (up)
            {
                if (gh_tile_ >= kColumns)
                    gh_tile_ -= kColumns, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (down)
            {
                if (gh_tile_ + kColumns < total)
                    gh_tile_ += kColumns, feedback.play(hui::audio::Cue::focus);
                else if (gh_tile_ / kColumns < (total - 1) / kColumns)
                    gh_tile_ = total - 1, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (confirm && game != nullptr)
            {
                gh_from_home_ = false;
                gh_from_new_ = false;
                gh_from_trending_ = false;
                gh_screen_ = 2;
                gh_action_ = 0;
                feedback.play(hui::audio::Cue::select);
            }
            else if (back)
                open_search(false);
            else if (input.is_pressed(Action::north))
                favourite();
        }
    }
    else if (focused && gh_screen_ == 1 && gh_cat_ == 1)
    {
        // Explorer: the catalogue grid on the left, "Filtres" (Plateforme, Genre) on the
        // right — mirrored from the Search results above, since the panel sits on the
        // opposite side here.
        const int total = static_cast<int>(geode_visible().size());
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else if (gh_filters_)
        {
            // Row 0 is the "Sort by" button, drawn under the "Filtres et tri" title; rows
            // 1.. are geode_filter_rows()'s checkboxes, one slot further down for it.
            const std::vector<GeodeFilterRow> rows = geode_filter_rows();
            const int row_count = static_cast<int>(rows.size()) + 1;
            if (up || down)
            {
                int to = gh_filter_row_;
                if (step_to(to, gh_filter_row_ + (down ? 1 : -1), row_count))
                    gh_filter_row_ = to;
                else
                    refuse(feedback, input);
            }
            else if (confirm && gh_filter_row_ == 0)
            {
                gh_sort_ = (gh_sort_ + 1) % 3;
                feedback.play(hui::audio::Cue::select);
            }
            else if (confirm && gh_filter_row_ >= 1 && gh_filter_row_ - 1 < static_cast<int>(rows.size()))
            {
                const GeodeFilterRow &row = rows[static_cast<std::size_t>(gh_filter_row_ - 1)];
                if (row.group == 0)
                    (row.index == 0 ? gh_ps5_ : gh_ps4_) = !row.checked;
                else
                {
                    const std::vector<std::string> genres = geode_genres();
                    const std::string &genre = genres[static_cast<std::size_t>(row.index)];
                    const auto it = std::find(gh_genre_sel_.begin(), gh_genre_sel_.end(), genre);
                    if (it != gh_genre_sel_.end())
                        gh_genre_sel_.erase(it);
                    else
                        gh_genre_sel_.push_back(genre);
                }
                gh_tile_ = 0;
                feedback.play(hui::audio::Cue::select);
            }
            else if (left)
            {
                gh_filters_ = false;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (right)
                refuse(feedback, input);
            else if (back)
            {
                gh_cat_ = 0;
                gh_screen_ = 0;
                gh_row_ = -1;
                gh_bar_ = true;
                feedback.play(hui::audio::Cue::modal_close);
            }
        }
        else
        {
            if (right)
            {
                if (gh_tile_ % kColumns == kColumns - 1 || gh_tile_ + 1 >= total)
                {
                    gh_filters_ = true;
                    gh_filter_row_ = std::clamp(gh_filter_row_, 0, static_cast<int>(geode_filter_rows().size()));
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    ++gh_tile_, feedback.play(hui::audio::Cue::focus);
            }
            else if (left)
            {
                if (gh_tile_ % kColumns > 0)
                    --gh_tile_, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (up)
            {
                if (gh_tile_ >= kColumns)
                    gh_tile_ -= kColumns, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (down)
            {
                if (gh_tile_ + kColumns < total)
                    gh_tile_ += kColumns, feedback.play(hui::audio::Cue::focus);
                else if (gh_tile_ / kColumns < (total - 1) / kColumns)
                    gh_tile_ = total - 1, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (confirm && game != nullptr)
            {
                gh_from_home_ = false;
                gh_from_new_ = false;
                gh_from_trending_ = false;
                gh_screen_ = 2;
                gh_action_ = 0;
                feedback.play(hui::audio::Cue::select);
            }
            else if (back)
            {
                gh_cat_ = 0;
                gh_screen_ = 0;
                gh_row_ = -1;
                gh_bar_ = true;
                feedback.play(hui::audio::Cue::modal_close);
            }
            else if (input.is_pressed(Action::north))
                favourite();
        }
    }
    else if (focused && gh_screen_ == 5)
    {
        // "Voir tout": the Nouveautés rail, expanded into its own page — a real
        // games-across-the-catalogue grid with a platform filter (Tous/PS5/PS4),
        // newest added first. L1/R1 cycle the filter, like Explorer cycles categories.
        const int total = static_cast<int>(geode_new_visible().size());
        if (prev || next)
        {
            if (step_to(gh_new_platform_, gh_new_platform_ + (next ? 1 : -1), 3))
            {
                gh_new_tile_ = 0;
                gh_new_grid_.snap(0.0f);
            }
        }
        else if (left)
        {
            if (gh_new_tile_ % kNewColumns != 0)
                --gh_new_tile_, feedback.play(hui::audio::Cue::focus);
            else
                refuse(feedback, input);
        }
        else if (right)
        {
            if (gh_new_tile_ % kNewColumns < kNewColumns - 1 && gh_new_tile_ + 1 < total)
                ++gh_new_tile_, feedback.play(hui::audio::Cue::focus);
            else
                refuse(feedback, input);
        }
        else if (up)
        {
            if (gh_new_tile_ >= kNewColumns)
                gh_new_tile_ -= kNewColumns, feedback.play(hui::audio::Cue::focus);
            else
                refuse(feedback, input);
        }
        else if (down)
        {
            if (gh_new_tile_ + kNewColumns < total)
                gh_new_tile_ += kNewColumns, feedback.play(hui::audio::Cue::focus);
            else if (gh_new_tile_ / kNewColumns < (total - 1) / kNewColumns)
                gh_new_tile_ = total - 1, feedback.play(hui::audio::Cue::focus);
            else
                refuse(feedback, input);
        }
        else if (confirm && game != nullptr)
        {
            gh_from_home_ = false;
            gh_from_new_ = true;
            gh_from_trending_ = false;
            gh_screen_ = 2;
            gh_action_ = 0;
            feedback.play(hui::audio::Cue::select);
        }
        else if (back)
        {
            gh_screen_ = 0;
            gh_cat_ = 0;
            // Back to the tile that opened this "Voir tout" — a genre, a publisher, or
            // (plain "Voir tout" from Nouveautés' own West button) Nouveautés itself —
            // not all the way back up to the hero/Trending row.
            gh_row_ = !gh_new_genre_.empty() ? 1 : !gh_new_collection_.empty() ? 2 : !gh_new_publisher_.empty() ? 3 : 0;
            feedback.play(hui::audio::Cue::modal_close);
        }
    }
    else if (focused && gh_screen_ == 2 && game != nullptr)
    {
        if (up || down)
        {
            const std::vector<int> actions = page_actions(state, *game);
            int at = 0;
            for (int k = 0; k < static_cast<int>(actions.size()); ++k)
                if (actions[static_cast<std::size_t>(k)] == gh_action_)
                    at = k;
            int to = at;
            step_to(to, at + (down ? 1 : -1), static_cast<int>(actions.size()));
            gh_action_ = actions[static_cast<std::size_t>(to)];
        }
        else if (left || right)
            refuse(feedback, input);
        else if (confirm)
        {
            feedback.play(hui::audio::Cue::select);
            if (gh_action_ == 0)
            {
                // Download just starts: the console runs its own queue.
                const Snapshot &st = ctx_.store.state();
                const CollectionState owned = game_state(*game, st.jobs, st.library_games());
                if (owned.kind == CollectionState::Kind::library && owned.library != nullptr)
                    refuse(feedback, input); // already installed: the button is off
                else if (st.paired && !game->releases.empty() && !ctx_.store.action().busy)
                {
                    const int di = default_drive(st.drives, st.system.preferred_storage);
                    ctx_.store.download(game->releases.front().id, di >= 0 ? st.drives[static_cast<std::size_t>(di)].id : std::string());
                    intent.toast = tr("Download requested from the console.");
                }
            }
            else
            {
                gh_screen_ = 3;
                gh_tab_ = gh_action_;
                gh_item_ = 0;
                gh_list_.snap(0.0f);
            }
        }
        else if (back)
        {
            gh_screen_ = (gh_from_home_ || gh_from_trending_) ? 0 : gh_from_new_ ? 5 : 1;
            gh_bar_ = false;
            feedback.play(hui::audio::Cue::modal_close);
        }
        else if (input.is_pressed(Action::north))
            favourite();
    }
    else if (focused && gh_screen_ == 3 && game != nullptr)
    {
        const std::vector<PackRow> dlc = pack_list(state, *game, "DLC");
        const std::vector<PackRow> updates = pack_list(state, *game, "UPDATES");
        const Release *media = media_release(*game);
        const int shots = media == nullptr ? 0 : std::clamp(media->screenshots, 0, api::kMaxMedia);
        const int videos = media == nullptr ? 0 : std::clamp(static_cast<int>(media->videos.size()), 0, api::kMaxMedia);
        const int count = gh_tab_ == 1 ? shots : gh_tab_ == 2 ? videos : gh_tab_ == 3 ? static_cast<int>(dlc.size()) : static_cast<int>(updates.size());
        const auto move_to = [&](int to)
        {
            if (to >= 0 && to < count && to != gh_item_)
            {
                gh_item_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        };
        const auto install_dlc = [&](bool all)
        {
            // Starts the download of the focused DLC, or of every DLC of the game; the console runs its own queue.
            const Snapshot &st = ctx_.store.state();
            if (!st.paired || ctx_.store.action().busy || dlc.empty())
            {
                refuse(feedback, input);
                return;
            }
            const int di = default_drive(st.drives, st.system.preferred_storage);
            const std::string drive = di >= 0 ? st.drives[static_cast<std::size_t>(di)].id : std::string();
            int started = 0;
            for (int n = 0; n < static_cast<int>(dlc.size()); ++n)
                if ((all || n == gh_item_) && !dlc[static_cast<std::size_t>(n)].id.empty())
                {
                    ctx_.store.download(dlc[static_cast<std::size_t>(n)].id, drive);
                    ++started;
                }
            if (started > 0)
            {
                feedback.play(hui::audio::Cue::select);
                intent.toast = tr("Download requested from the console.");
            }
            else
                refuse(feedback, input);
        };
        if (gh_view_)
        {
            // The large view: Left/Right or L1/R1 browse, Circle goes back to the list.
            if (back)
            {
                if (gh_full_)
                    gh_full_ = false;
                else
                    gh_view_ = false;
                feedback.play(hui::audio::Cue::modal_close);
            }
            else if (input.is_pressed(Action::north))
            {
                gh_full_ = !gh_full_;
                feedback.play(hui::audio::Cue::select);
            }
            else if (left || prev)
                move_to(gh_item_ - 1);
            else if (right || next)
                move_to(gh_item_ + 1);
        }
        else if (back)
        {
            gh_screen_ = 2;
            feedback.play(hui::audio::Cue::modal_close);
        }
        else if (gh_tab_ == 3 && gh_all_)
        {
            // The "Install all" button on the right.
            if (left)
            {
                gh_all_ = false;
                feedback.play(hui::audio::Cue::focus);
            }
            else if (confirm)
                install_dlc(true);
            else if (up || down || right)
                refuse(feedback, input);
        }
        else if (up)
            move_to(gh_item_ - 1);
        else if (down)
            move_to(gh_item_ + 1);
        else if (gh_tab_ == 3 && right && count > 0)
        {
            gh_all_ = true;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (left || right)
            refuse(feedback, input);
        else if (confirm && count > 0)
        {
            feedback.play(hui::audio::Cue::select);
            if (gh_tab_ == 1 || gh_tab_ == 2)
            {
                gh_view_ = true;
                feedback.play(hui::audio::Cue::modal_open);
            }
            else if (gh_tab_ == 3)
                install_dlc(false);
            else
            {
                intent.kind = Intent::Kind::open_updates;
                intent.tab = 1;
            }
        }
    }
    if (focused && game == nullptr && gh_screen_ >= 2 && gh_screen_ != 4)
        gh_screen_ = 0;
    if (gh_screen_ == 4)
        gh_kb_.update(dt);

    // Vitrine: the Home rail's focus (gh_tile_) follows left/right like the
    // other category rows (update_geode); no more auto-rotating carousel.
    const int games_here = gh_cat_ < 5 && gh_cat_ < static_cast<int>(gh_cats_.size()) ? static_cast<int>(gh_cats_[static_cast<std::size_t>(gh_cat_)].games.size()) : 0;
    gh_tile_ = std::clamp(gh_tile_, 0, std::max(0, (gh_screen_ == 1 ? static_cast<int>(geode_visible().size()) : games_here) - 1));
    // Vitrine Home no longer scrolls horizontally (static grids); gh_scroll_ is
    // still used by the other category screens (Explorer's preview rows).
    gh_scroll_.target = static_cast<float>(std::max(0, gh_tile_ - 6));
    gh_scroll_.update(dt, 12.0f);
    // Row -1 (Trending, in the hero) shows the hero at rest, no scroll; rows 0-3
    // scroll so their own label lands at kVitrineHomeRowPinY, near the top.
    gh_vscroll_.target = gh_cat_ != 0 || gh_row_ < 0 ? 0.0f : kVitrineHomeRowY[std::clamp(gh_row_, 0, 3)] - kVitrineHomeRowPinY;
    gh_vscroll_.update(dt, 10.0f);
    gh_grid_.target = static_cast<float>(gh_tile_ / kColumns);
    gh_grid_.update(dt, 12.0f);
    // "Voir tout" (gh_screen_==5): its own grid, its own scroll.
    if (gh_screen_ == 5)
        gh_new_tile_ = std::clamp(gh_new_tile_, 0, std::max(0, static_cast<int>(geode_new_visible().size()) - 1));
    gh_new_grid_.target = static_cast<float>(gh_new_tile_ / kNewColumns);
    gh_new_grid_.update(dt, 12.0f);
    gh_shift_.target = 0.0f;
    gh_shift_.update(dt, 12.0f);
    gh_list_.target = static_cast<float>(std::max(0, gh_item_ - 4));
    gh_list_.update(dt, 12.0f);
    if (gh_screen_ != 3 || gh_tab_ != 3)
        gh_all_ = false;
    if (gh_screen_ != 3)
        gh_view_ = false;
    if (!gh_view_)
        gh_full_ = false;
    gh_view_in_.target = gh_view_ ? 1.0f : 0.0f;
    gh_view_in_.update(dt, 16.0f);
    if (ctx_.trailer != nullptr)
    {
        // The trailer follows the popup: it plays the video in view, and stops with it.
        const Game *shown = geode_game();
        const Release *media = shown == nullptr ? nullptr : media_release(*shown);
        std::string id;
        std::string stream;
        if (gh_view_ && gh_tab_ == 2 && media != nullptr && gh_item_ >= 0 && gh_item_ < static_cast<int>(media->video_ids.size()))
        {
            id = media->video_ids[static_cast<std::size_t>(gh_item_)];
            if (gh_item_ < static_cast<int>(media->video_streams.size()))
                stream = media->video_streams[static_cast<std::size_t>(gh_item_)];
        }
        if (id.empty())
        {
            if (ctx_.trailer->state() != Trailer::State::idle)
                ctx_.trailer->close();
        }
        else if (ctx_.trailer->id() != id)
            ctx_.trailer->open(id, stream);
        ctx_.trailer->update();
        // Cross pauses and resumes it, once it plays.
        if (gh_view_ && gh_tab_ == 2 && focused && input.is_pressed(Action::confirm) && ctx_.trailer->state() == Trailer::State::playing)
        {
            ctx_.trailer->toggle_pause();
            feedback.play(hui::audio::Cue::select);
        }
    }
    if (const Game *now = geode_game())
        featured_ = now->id;
    else
        featured_.clear();
    return intent;
}

void DiscoverScreen::draw_geode_home(hui::gfx::DrawList &list, const ui::Type &type) const
{
    // Vitrine: the whole Home screen, edge to edge — no PlayStation top line, no
    // bottom category tile bar. A hero driven by Trending's focused game (never
    // any other game — see below), then 4 static sections, no horizontal
    // scrolling in any of them (kVitrineHomeRowY): Nouveautés (the catalogue's
    // latest additions, a 2-row grid), Genres (every real genre, fixed tile
    // art), Collections and Éditeur (both fixed, not wired to real data yet —
    // the user will supply their own art for those later).
    // The whole page scrolls vertically between the five (gh_row_/gh_vscroll_).
    const Snapshot &state = ctx_.store.state();
    const std::vector<int> &ids = gh_cats_[0].games;
    const int n = static_cast<int>(ids.size());
    if (n == 0)
        return;
    // Trending: up to 3 games the owner curated (trendingRank 1-3); until any
    // are set, the last few Nouveautés games stand in. Either way, this is the
    // *only* thing that drives the hero (background, logo, button) — whichever
    // of these 3 is focused (gh_trend_tile_), never Nouveautés/Genres/etc.
    std::vector<int> trending = trending_games(state.games);
    const bool trending_curated = !trending.empty();
    if (!trending_curated)
        for (int i = 0; i < 3 && i < n; ++i)
            trending.push_back(ids[static_cast<std::size_t>((n - 1 - i + n) % n)]);
    const int trend_n = static_cast<int>(trending.size());
    const int trend_focus = std::clamp(gh_trend_tile_, 0, trend_n - 1);
    const Game &g = state.games[static_cast<std::size_t>(trending[static_cast<std::size_t>(trend_focus)])];
    const float shift = gh_vscroll_.value;

    // ---- Hero : plein cadre (0,0 à 1920x1080), bord à bord comme sur l'écran réel ----
    const hui::gfx::Rect hero{0.0f, 0.0f - shift, 1920.0f, 1080.0f};
    // A curated trendingHero image wins when the owner set one for this game;
    // otherwise its ordinary hero/screenshot/cover art, same as before.
    const Artwork *hero_art = ctx_.art.get(g.id, api::ArtKind::trending_hero);
    if (hero_art == nullptr || hero_art->width <= 0)
        hero_art = ctx_.art.get(g.id, api::ArtKind::hero);
    if (hero_art == nullptr || hero_art->width <= 0)
        hero_art = ctx_.art.get(g.id, api::ArtKind::shot1);
    if (hero_art == nullptr || hero_art->width <= 0)
        hero_art = ctx_.art.get(g.id, api::ArtKind::cover);
    if (hero_art != nullptr && hero_art->width > 0 && hero_art->height > 0)
        ui::image_cover(list, hero_art->texture, hero_art->width, hero_art->height, hero, kWhite, 0.0f);
    else
        list.rounded_rect(hero, 0.0f, ui::Color::rgb(0x2a2f5a));
    // A dark gradient over the lower part of the hero, fading all the way to the vitrine's
    // own background colour at the very bottom edge — so the image blends into the page
    // instead of cutting off hard, and the title/Trending stay legible over it.
    list.gradient_rect({hero.x, hero.y + hero.h * 0.35f, hero.w, hero.h * 0.65f}, 0.0f,
                        ui::Color::rgb(0x1f1f1f, 0.0f), kVitrineBg);

    // Découvrir / Explorer / Rechercher — same tabs as Explorer, Découvrir underlined here.
    draw_geode_tabs(list, type, hero.x + 101.0f, hero.y + 48.0f + 18.0f, 0);

    // Game logo zone (bottom-left) — a curated trendingLogo image wins when the owner set
    // one for this game; otherwise, until IGDB logo art is wired in, the title stands in.
    // The whole bottom cluster (title, Trending) has to fit above the app's own bottom
    // hint bar (Move/Select/.../Catégories, drawn elsewhere at y≈1018), so it's kept tight.
    const float bottom_row_y = hero.y + hero.h - 380.0f;
    const Artwork *logo_art = ctx_.art.get(g.id, api::ArtKind::trending_logo);
    if (logo_art != nullptr && logo_art->width > 0 && logo_art->height > 0)
    {
        constexpr float kLogoMaxW = 620.0f, kLogoMaxH = 120.0f;
        const float scale = std::min(kLogoMaxW / static_cast<float>(logo_art->width), kLogoMaxH / static_cast<float>(logo_art->height));
        const float w = static_cast<float>(logo_art->width) * scale, h = static_cast<float>(logo_art->height) * scale;
        const ui::Rect box{hero.x + 101.0f, bottom_row_y - h + 32.0f, w, h};
        ui::image_cover(list, logo_art->texture, logo_art->width, logo_art->height, box, kWhite, 0.0f);
    }
    else
    {
        ui::text_fit(list, type.semibold, g.title, hero.x + 101.0f, bottom_row_y, 40.0f, 900.0f, kWhite);
    }

    // ---- Trending : 3 cards embedded in the hero's lower part, image only — the owner's
    // curated picks (trendingRank), falling back to the last few Nouveautés games until any
    // are set. Whichever is focused (gh_trend_tile_) is the one driving the hero above.
    {
        const float label_y = hero.y + hero.h - 300.0f;
        ui::text(list, type.semibold, tr("Trending"), hero.x + 101.0f, label_y, 24.0f, kWhite);
        constexpr float kCardW = 556.0f, kCardH = 150.0f, kCardStep = kCardW + 24.0f;
        const float cards_y = label_y + 28.0f;
        for (int i = 0; i < trend_n; ++i)
        {
            const Game &tg = state.games[static_cast<std::size_t>(trending[static_cast<std::size_t>(i)])];
            const ui::Rect tile{hero.x + 101.0f + static_cast<float>(i) * kCardStep, cards_y, kCardW, kCardH};
            // A curated trendingButton image (server/admin.php §Tendances, "Fond du bouton")
            // is this card's own background when the owner set one for this game, in place
            // of the game's cover; only a game with none set falls back to its cover.
            const Artwork *button_art = ctx_.art.get(tg.id, api::ArtKind::trending_button);
            if (button_art != nullptr && button_art->width > 0 && button_art->height > 0)
                ui::image_cover(list, button_art->texture, button_art->width, button_art->height, tile, kWhite, 14.0f);
            else
            {
                cn::Still still;
                still.game = &tg;
                still.cover = true;
                still.radius = 14.0f; // same corners as Genres
                cn::draw_tile(ctx_, list, still, tile);
            }
            list.gradient_rect({tile.x, tile.y + tile.h * 0.45f, tile.w, tile.h * 0.55f}, 14.0f,
                                ui::Color::rgb(0x0c0f28, 0.0f), ui::Color::rgb(0x0c0f28, 0.82f));
            // No title and no "View game" button on these cards: confirming the tile opens
            // the game page directly, the art alone carries the card.
            if (gh_row_ == -1 && i == gh_trend_tile_ && gh_focused_)
                list.bordered_rect(tile.inset(-5.0f), 15.0f, kClear, 4.0f, kWhite);
        }
    }

    constexpr int kCols = 6;
    // Same tile size and 24px gap as Genres/Collections: 266x266, step 290.
    constexpr float kLeft = 101.0f, kTileW = 266.0f, kTileH = 266.0f, kStep = 290.0f;

    // ---- Nouveautés: a static 2-row grid, the latest games, newest first ----
    {
        const float label_y = kVitrineHomeRowY[0] - shift;
        ui::text(list, type.semibold, tr("New"), kLeft, label_y, 24.0f, kWhite);
        for (int i = 0; i < n; ++i)
        {
            const float x = kLeft + static_cast<float>(i % kCols) * kStep;
            const float y = label_y + 28.0f + static_cast<float>(i / kCols) * 370.0f;
            const Game &tg = state.games[static_cast<std::size_t>(ids[static_cast<std::size_t>(i)])];
            const bool on = gh_row_ == 0 && i == gh_tile_ && gh_focused_;
            const ui::Rect tile{x, y, kTileW, kTileH};
            cn::Still still;
            still.game = &tg;
            still.cover = true;
            still.radius = 14.0f; // same corners as Genres
            cn::draw_tile(ctx_, list, still, tile);
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 15.0f, kClear, 4.0f, kWhite);
            ui::text_fit(list, type.regular, tg.title, x, tile.y + kTileH + 22.0f, 17.0f, kTileW, kWhite);
            ui::text_fit(list, type.regular, tg.publisher, x, tile.y + kTileH + 41.0f, 13.0f, kTileW, ui::Color::rgb(0xffffff, 0.6f));
        }
    }

    // ---- Genres: always the 12 fixed tiles, image only — the art already carries
    // its own title, so nothing is drawn over it, and no tile is ever repeated.
    {
        const float label_y = kVitrineHomeRowY[1] - shift;
        ui::text(list, type.semibold, tr("Genres"), kLeft, label_y, 24.0f, kWhite);
        constexpr float kGenreSize = 266.0f, kGenreStep = kGenreSize + 24.0f;
        for (int i = 0; i < 12; ++i)
        {
            const VitrineImage &img = ctx_.vitrine.*kFixedGenres[static_cast<std::size_t>(i)].image;
            const float x = kLeft + static_cast<float>(i % kCols) * kGenreStep;
            const float y = label_y + 28.0f + static_cast<float>(i / kCols) * kGenreStep;
            const ui::Rect tile{x, y, kGenreSize, kGenreSize};
            const bool on = gh_row_ == 1 && i == gh_genre_tile_ && gh_focused_;
            if (img.valid())
                ui::image_cover(list, img.texture, img.width, img.height, tile, kWhite, 14.0f);
            else
                list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x2a2f5a));
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
    }

    // ---- Collections (kFixedCollections) & Éditeur: fixed tiles, see atlas_collections_of ----
    {
        const float label_y = kVitrineHomeRowY[2] - shift;
        // Each card's art already carries its own name (Open World, LEGO, ...), so there's no
        // separate text to draw here.
        const VitrineImage *tiles[5] = {&ctx_.vitrine.nfs, &ctx_.vitrine.lego, &ctx_.vitrine.call_of_duty,
                                        &ctx_.vitrine.assassins_creed, &ctx_.vitrine.resident_evil};
        ui::text(list, type.semibold, tr("Collections"), kLeft, label_y, 24.0f, kWhite);
        // Need for Speed (kFixedCollections[0]) is as wide as the Publisher banners below (556
        // wide), but keeps the row's usual 266 tile height, like the other 4 beside it.
        constexpr float kWideW = 556.0f, kCollH = 266.0f, kCollSize = 266.0f, kGap = 24.0f;
        for (int i = 0; i < 5; ++i)
        {
            const float w = i == 0 ? kWideW : kCollSize;
            const float x = i == 0 ? kLeft : kLeft + kWideW + kGap + static_cast<float>(i - 1) * (kCollSize + kGap);
            const ui::Rect tile{x, label_y + 28.0f, w, kCollH};
            if (tiles[i]->valid())
                ui::image_cover(list, tiles[i]->texture, tiles[i]->width, tiles[i]->height, tile, kWhite, 16.0f);
            else
                list.rounded_rect(tile, 16.0f, ui::Color::rgb(0x2a2f5a));
            if (gh_row_ == 2 && i == gh_coll_tile_ && gh_focused_)
                list.bordered_rect(tile.inset(-5.0f), 21.0f, kClear, 4.0f, kWhite);
        }
    }
    {
        const float label_y = kVitrineHomeRowY[3] - shift;
        ui::text(list, type.semibold, tr("Publisher"), kLeft, label_y, 24.0f, kWhite);
        const VitrineImage *banners[3] = {&ctx_.vitrine.playstation_studios, &ctx_.vitrine.capcom, &ctx_.vitrine.ubisoft};
        constexpr float kBannerW = 556.0f, kBannerH = 266.0f, kBannerStep = 580.0f;
        for (int i = 0; i < 3; ++i)
        {
            const float x = kLeft + static_cast<float>(i) * kBannerStep;
            const ui::Rect tile{x, label_y + 28.0f, kBannerW, kBannerH};
            list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x2a2f5a));
            if (!banners[i]->valid())
                continue;
            ui::image_cover(list, banners[i]->texture, banners[i]->width, banners[i]->height, tile, kWhite, 14.0f);
            if (gh_row_ == 3 && i == gh_pub_tile_ && gh_focused_)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
        // A plain row of 6, images only, no titles — the user will pick the art later.
        // 2 icons per banner, each pair anchored under its own banner (kBannerStep),
        // not spread evenly across the whole row — otherwise the banners' gaps don't
        // line up with the icons' gaps and the drift compounds pair after pair.
        constexpr float kRowSize = 266.0f, kRowStepX = kRowSize + 24.0f; // 266+266+24 == kBannerW
        const float row_y = label_y + 28.0f + kBannerH + 30.0f;
        for (int i = 0; i < 6; ++i)
        {
            const float x = kLeft + static_cast<float>(i / 2) * kBannerStep + static_cast<float>(i % 2) * kRowStepX;
            const ui::Rect tile{x, row_y, kRowSize, kRowSize};
            const VitrineImage &img = ctx_.vitrine.row[i];
            if (img.valid())
                ui::image_cover(list, img.texture, img.width, img.height, tile, kWhite, 14.0f);
            else
                list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x3a3f7a));
            if (gh_row_ == 3 && i + 3 == gh_pub_tile_ && gh_focused_)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
    }
}

void DiscoverScreen::draw_geode_new(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    const Snapshot &state = ctx_.store.state();

    icons::draw(list, icons::Icon::back, 116.0f, 92.0f, 26.0f, ui::Color::rgb(0xaab4ea), 2.4f);
    std::string collection_label = gh_new_collection_;
    for (const FixedCollection &c : kFixedCollections)
        if (c.id == gh_new_collection_)
        {
            collection_label = c.label;
            break;
        }
    std::string publisher_label = gh_new_publisher_;
    for (const FixedPublisher &p : kFixedPublishers)
        if (p.id == gh_new_publisher_)
        {
            publisher_label = p.label;
            break;
        }
    const std::string title = !gh_new_genre_.empty()      ? gh_new_genre_
                              : !gh_new_collection_.empty() ? collection_label
                              : !gh_new_publisher_.empty()  ? publisher_label
                                                             : std::string(tr("New"));
    ui::text(list, type.semibold, title, 150.0f, 102.0f, 40.0f, kWhite);

    // The platform filter: Tous / PS5 / PS4, cycled by L1/R1 like Explorer's categories.
    float cx = 1819.0f;
    for (int i = 2; i >= 0; --i)
    {
        const bool on = i == gh_new_platform_;
        const std::string text = i == 0 ? std::string(tr("All")) : i == 1 ? std::string("PS5") : std::string("PS4");
        const float w = type.regular.measure(text, 18.0f);
        const float chip_w = w + 40.0f;
        cx -= chip_w;
        const ui::Rect chip{cx, 72.0f, chip_w, 40.0f};
        if (on)
            list.rounded_rect(chip, 20.0f, kVitrineBlue);
        else
            list.bordered_rect(chip, 20.0f, kClear, 1.0f, ui::Color::rgb(0xffffff, 0.3f));
        ui::text(list, type.regular, text, chip.x + chip.w * 0.5f, chip.y + 27.0f, 18.0f, kWhite, ui::Align::center);
        cx -= 14.0f;
    }

    const std::vector<int> visible = geode_new_visible();
    // 266x266 covers, 24px apart, 6 per row — like the rest of the vitrine's grids
    // (Genres, Collections): no "Voir le jeu" button, just the cover, its title and
    // its publisher below, same sizes as the Nouveautés row on Home.
    constexpr float kTile = 266.0f, kGap = 24.0f, kStep = kTile + kGap, kRowStep = kTile + 80.0f;
    for (int i = 0; i < static_cast<int>(visible.size()); ++i)
    {
        const int row = i / kNewColumns;
        const float y = 200.0f + (static_cast<float>(row) - gh_new_grid_.value) * kRowStep;
        if (y < 90.0f || y > 1080.0f)
            continue;
        const float distance = std::min(1.0f, std::fabs(static_cast<float>(row) - gh_new_grid_.value));
        const bool on = i == gh_new_tile_ && gh_focused_;
        const float x = 101.0f + static_cast<float>(i % kNewColumns) * kStep;
        const Game &g = state.games[static_cast<std::size_t>(visible[static_cast<std::size_t>(i)])];
        list.push_opacity(1.0f - 0.68f * distance);
        const float top = on ? y : y + 14.0f;
        cn::Still still;
        still.game = &g;
        still.cover = true;
        still.radius = 14.0f; // same corners as Genres
        const ui::Rect tile{x, top, kTile, kTile};
        cn::draw_tile(ctx_, list, still, tile);
        if (on)
            list.bordered_rect(tile.inset(-5.0f), 31.0f, kClear, 4.0f, kVitrineBlue);
        ui::text_fit(list, type.regular, g.title, x, top + kTile + 22.0f, 17.0f, kTile, kWhite);
        ui::text_fit(list, type.regular, g.publisher, x, top + kTile + 41.0f, 13.0f, kTile, ui::Color::rgb(0xffffff, 0.6f));
        list.pop_opacity();
    }
    if (visible.empty())
        ui::text(list, type.regular, tr("Nothing here yet"), 101.0f, 260.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));
}

void DiscoverScreen::draw_geode_search(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    // The same Découvrir/Explorer/Rechercher tabs as every other vitrine screen,
    // Rechercher underlined; the search bar below already leaves room for them.
    draw_geode_tabs(list, type, 101.0f, 48.0f + 18.0f, 2);
    // Vitrine: a rounded search bar, like Explorer's "Trier par" chip, instead
    // of a centered floating line.
    const hui::gfx::Rect bar{101.0f, 140.0f, 1718.0f, 64.0f};
    list.bordered_rect(bar, 32.0f, ui::Color::rgb(0x1d2030), 2.0f, kVitrineBlue);
    icons::draw(list, icons::Icon::search, bar.x + 44.0f, bar.y + bar.h * 0.5f, 26.0f, ui::Color::rgb(0xaab4ea), 2.2f);
    const float tx = bar.x + 80.0f;
    const float typed = ui::text_fit(list, type.regular, gh_query_, tx, bar.y + bar.h * 0.5f + 10.0f, 28.0f, bar.w - 160.0f, kWhite);
    list.rounded_rect({tx + typed + 3.0f, bar.y + 14.0f, 2.0f, 36.0f}, 0.0f, kWhite);
    hui::ui::Canvas canvas{list, ctx_.fonts, frame.glass_texture, ctx_.clock};
    gh_kb_.draw(canvas);
}

void DiscoverScreen::draw_geode(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const ui::Type &type = ctx_.type;
    const Game *game = geode_game();
    const bool home = gh_screen_ == 0;
    // Vitrine: the screens already redone edge to edge (Home, Explorer/category, the
    // game's own page, Search, and "Voir tout"). The content lists (3) still use the old look.
    const bool vitrine_screen = (home && gh_cat_ == 0) || gh_screen_ == 1 || gh_screen_ == 2 || gh_screen_ == 4 || gh_screen_ == 5;

    // ---- the sky, and the game's background faint behind a game's pages ----
    if (vitrine_screen)
    {
        // Vitrine: a flat dark storefront background instead of the PlayStation sky,
        // no tinted fade at the top either.
        list.gradient_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, kVitrineBg, kVitrineBg);
    }
    if (game != nullptr && !vitrine_screen)
    {
        const Artwork *art = ctx_.art.get(game->id, api::ArtKind::hero);
        if (art != nullptr && art->width > 0 && art->height > 0)
            ui::image_cover(list, art->texture, art->width, art->height, {0.0f, 0.0f, 1920.0f, 1080.0f}, ui::Color::rgb(0xffffff, gh_screen_ == 1 ? 0.0f : 0.13f), 0.0f);
    }
    if (game != nullptr && home && games_cat(gh_cat_) && !gh_bar_)
    {
        const Artwork *art = ctx_.art.get(game->id, api::ArtKind::hero);
        if (art != nullptr && art->width > 0 && art->height > 0)
            ui::image_cover(list, art->texture, art->width, art->height, {0.0f, 0.0f, 1920.0f, 1080.0f}, ui::Color::rgb(0xffffff, 0.22f), 0.0f);
    }

    // ---- the top line: who, and the time ---- (vitrine screens are edge to edge: no top line at all)
    if (!vitrine_screen)
    {
        draw_playstation_mark(list, 101.0f, 77.0f, 62.0f, kWhite);
        ui::text(list, type.regular, "PlayStation", 185.0f, 88.0f, 33.0f, kWhite);
        // The Wi-Fi mark, left of the time.
        const std::string now = clock_text();
        const float w = ui::text(list, type.regular, now, 1822.0f, 88.0f, 33.0f, kWhite, ui::Align::right);
        icons::draw(list, icons::Icon::wifi, 1822.0f - w - 38.0f, 74.5f, 34.0f, kWhite, 2.6f);
    }

    if (gh_screen_ == 4)
    {
        draw_geode_search(frame);
        return;
    }
    if (gh_screen_ == 5)
    {
        draw_geode_new(frame);
        return;
    }
    const char *const kNames[kCategories] = {"Home", "Explorer", "", "", "Search", "Settings"};
    const std::string cat_label = gh_cat_ < 5 && gh_cat_ < static_cast<int>(gh_cats_.size()) ? gh_cats_[static_cast<std::size_t>(gh_cat_)].label : std::string(tr("Settings"));

    // A cover: the square picture, ringed when focused.
    const auto cover = [&](const Game &g, float x, float y, bool on)
    {
        cn::Still still;
        still.game = &g;
        still.cover = true;
        const ui::Rect tile{x, y, 239.0f, 239.0f};
        cn::draw_tile(ctx_, list, still, tile);
        if (on)
            list.bordered_rect(tile.inset(-5.0f), 31.0f, kClear, 4.0f, kWhite);
    };

    if (home && gh_cat_ != 0)
    {
        // Vitrine: no big category heading on Home, just the hero and rails below.
        // Explorer itself (gh_screen_==1) draws its own small DÉCOUVRIR/EXPLORER/RECHERCHER
        // tabs instead — see below, no heading there either.
        ui::text_fit(list, type.semibold, cat_label, 101.0f, 300.0f, 100.0f, 1500.0f, kWhite);
    }

    // ---- home: a row of covers (or the settings), the categories as tiles ----
    if (home)
    {
        if (gh_cat_ == 0)
            draw_geode_home(list, type);
        else if (gh_cat_ == 1 && gh_cat_ < static_cast<int>(gh_cats_.size()))
        {
            const std::vector<int> &games = gh_cats_[static_cast<std::size_t>(gh_cat_)].games;
            for (int i = 0; i < static_cast<int>(games.size()); ++i)
            {
                const float x = 99.0f + (static_cast<float>(i) - gh_scroll_.value) * 253.0f;
                if (x < -240.0f || x > 1920.0f)
                    continue;
                const bool on = !gh_bar_ && i == gh_tile_ && gh_focused_;
                const float y = on ? 416.0f : 430.0f;
                const Game &g = state.games[static_cast<std::size_t>(games[static_cast<std::size_t>(i)])];
                cover(g, x, y, on);
                ui::text_fit(list, type.regular, g.title, x, y + 239.0f + 14.0f + 18.0f, 22.0f, 239.0f, on ? kWhite : ui::Color::rgb(0x9aa6d6));
            }
            if (games.empty())
                ui::text(list, type.regular, tr("Nothing here yet"), 101.0f, 500.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));
        }
        else if (gh_cat_ == 4)
        {
            // A big magnifier, the size of the gear.
            const float k = 6.4f * 1.033f, mx = 1480.0f, my = 470.0f;
            const ui::Color glass = ui::Color::rgb(0x9fb1f2);
            list.ring(mx - 9.0f * k, my - 9.0f * k, 34.0f * k, 10.0f * k, glass);
            std::vector<float> handle{mx + 13.0f * k, my + 13.0f * k, mx + 38.0f * k, my + 38.0f * k};
            stroke_poly(list, handle, 10.0f * k, glass);
            ui::text(list, type.semibold, std::string(tr("Catalogue")) + " : " + tr("{count} files", {{"count", std::to_string(state.games.size())}}), 101.0f, 458.0f, 38.0f, kYellow);
            ui::paragraph(list, type.regular, tr("Find a game or an app by its name."), 101.0f, 524.0f, 30.0f, 900.0f, 41.0f, kWhite, 3);
        }
        else
        {
            // A big gear: a ring and eight teeth.
            const float gx = 1480.0f, gy = 470.0f;
            const ui::Color gear = ui::Color::rgb(0xa9bbff, 0.92f);
            list.ring(gx, gy, 190.0f, 92.0f, gear);
            for (int k = 0; k < 8; ++k)
            {
                const float angle = static_cast<float>(k) * 0.785398f;
                const float tx = gx + 232.0f * std::cos(angle), ty = gy + 232.0f * std::sin(angle);
                list.rotated_rect({tx - 42.0f, ty - 52.0f, 84.0f, 104.0f}, 6.0f, angle + 1.570796f, gear);
            }
            ui::text(list, type.semibold, std::string(tr("Catalogue")) + " : " + tr("{count} files", {{"count", std::to_string(state.games.size())}}), 101.0f, 458.0f, 38.0f, kYellow);
            ui::paragraph(list, type.regular, tr("Server address, language, display and downloads of your PS5."), 101.0f, 524.0f, 30.0f, 900.0f, 41.0f, kWhite, 3);
        }
        for (int i = 0; gh_cat_ != 0 && i < kCategories; ++i)
        {
            if (i == 2 || i == 3)
                continue; // PS5 and Applications tiles are gone: Explorer (1) covers every game
            const float x = 101.0f + (static_cast<float>(i > 3 ? i - 2 : i) - gh_shift_.value) * 289.0f;
            if (x < -280.0f || x > 1920.0f)
                continue;
            const bool on = i == gh_cat_;
            const float y = on ? 809.0f : 823.0f;
            const ui::Color fill = on ? (gh_bar_ && gh_focused_ ? kBlue : ui::Color::rgb(0x5766b6)) : ui::Color::rgb(0xffffff, 0.10f); // the unselected fill of the Settings rows
            list.rounded_rect({x, y, 276.0f, 159.0f}, 8.0f, fill);
            const float lx = x + 138.0f, ly = y + 80.0f, unit = 88.0f / 32.0f;
            if (i == 0)
                draw_house_logo(list, lx, ly, unit, kWhite);
            else if (i == 1)
                draw_grid_logo(list, lx, ly, unit, kWhite); // Explorer
            else if (i == 4)
                draw_search_logo(list, lx, ly, unit, kWhite);
            else
                draw_gear_logo(list, lx, ly, unit, kWhite);
            const std::string label = i < 5 && i < static_cast<int>(gh_cats_.size()) ? gh_cats_[static_cast<std::size_t>(i)].label : std::string(tr(kNames[i]));
            ui::text_fit(list, type.regular, label, x, y + 159.0f + (on ? 20.0f : 6.0f) + 18.0f, 22.0f, 276.0f, on ? kWhite : ui::Color::rgb(0x8f9bd0));
        }
    }

    // ---- Search results (gh_cat_==4): the small "New search"/"Home" picker on the
    // left, the matches on the right — unchanged, this isn't Explorer. ----
    if (gh_screen_ == 1 && gh_cat_ == 4)
    {
        draw_geode_tabs(list, type, 101.0f, 48.0f + 18.0f, 2);
        const char *const kPicks[2] = {"New search", "Home"};
        for (int i = 0; i < 2; ++i)
        {
            const bool on = i == gh_filter_;
            const float y = 440.0f + static_cast<float>(i) * 62.0f;
            if (on)
                list.rounded_rect({81.0f, y + 1.0f, 340.0f, 58.0f}, 0.0f, kVitrineBlue);
            const ui::Color ink = on ? kWhite : ui::Color::rgb(0xffffff, 0.45f);
            ui::text_fit(list, type.regular, tr(kPicks[i]), 101.0f, y + 40.0f, 36.0f, 270.0f, ink);
            if (on)
                icons::draw(list, icons::Icon::next, 395.0f, y + 30.0f, 28.0f, kWhite, 2.4f);
        }
        fading_line(list, 437.0f, 420.0f, 460.0f);
        const std::vector<int> visible = geode_visible();
        for (int i = 0; i < static_cast<int>(visible.size()); ++i)
        {
            const int row = i / kColumns;
            const float y = 413.0f + (static_cast<float>(row) - gh_grid_.value) * 377.0f;
            if (y < 90.0f || y > 1080.0f)
                continue;
            const float distance = std::min(1.0f, std::fabs(static_cast<float>(row) - gh_grid_.value));
            const bool on = i == gh_tile_ && !gh_filters_ && gh_focused_;
            const float x = 534.0f + static_cast<float>(i % kColumns) * 253.0f;
            const Game &g = state.games[static_cast<std::size_t>(visible[static_cast<std::size_t>(i)])];
            list.push_opacity(1.0f - 0.68f * distance);
            const float top = on ? y : y + 14.0f;
            cover(g, x, top, on);
            ui::text_fit(list, type.regular, g.title, x, top + 239.0f + 16.0f + 21.0f, 26.0f, 239.0f, on ? kWhite : ui::Color::rgb(0xffffff, 0.55f));
            list.pop_opacity();
        }
        if (visible.empty())
            ui::text(list, type.regular, tr("Nothing here yet"), 534.0f, 500.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));
    }

    // ---- Explorer (gh_cat_==1): the Explorer-Vitrine mockup — DÉCOUVRIR/EXPLORER/
    // RECHERCHER tabs and a sort button up top, the catalogue grid on the left (260px
    // covers, 5 columns, platform badge, title and publisher under each), "Filtres"
    // on the right (Plateforme and Genre, both real; see geode_filter_rows()). ----
    if (gh_screen_ == 1 && gh_cat_ == 1)
    {
        draw_geode_tabs(list, type, 101.0f, 48.0f + 18.0f, 1);
        // The grid scrolls (gh_grid_) under the tabs above; clip it so a row sliding up
        // out of view is cut off before it reaches them. The top is a little above the
        // grid's own y=140 so the focus ring (tile.inset(-5), plus its stroke) on a
        // resting first-row tile is never itself clipped.
        list.push_clip({0.0f, 128.0f, 1920.0f, 1080.0f - 128.0f});
        const std::vector<int> visible = geode_visible();
        for (int i = 0; i < static_cast<int>(visible.size()); ++i)
        {
            const int row = i / kColumns, col = i % kColumns;
            const float y = 140.0f + (static_cast<float>(row) - gh_grid_.value) * 344.0f;
            if (y < -344.0f || y > 1080.0f)
                continue;
            const float distance = std::min(1.0f, std::fabs(static_cast<float>(row) - gh_grid_.value));
            const bool on = i == gh_tile_ && !gh_filters_ && gh_focused_;
            const float x = 101.0f + static_cast<float>(col) * 284.0f;
            const Game &g = state.games[static_cast<std::size_t>(visible[static_cast<std::size_t>(i)])];
            list.push_opacity(1.0f - 0.68f * distance);
            cn::Still still;
            still.game = &g;
            still.cover = true;
            const ui::Rect tile{x, y, 260.0f, 260.0f};
            cn::draw_tile(ctx_, list, still, tile);
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 18.0f, kClear, 4.0f, kWhite);
            const std::string plat = g.platform == "ps4" ? "PS4" : "PS5";
            const float pw = type.semibold.measure(plat, 13.0f);
            list.rounded_rect({x + 10.0f, y + 10.0f, pw + 20.0f, 22.0f}, 4.0f, ui::Color::rgb(0x0a0e28, 0.65f));
            ui::text(list, type.semibold, plat, x + 20.0f, y + 26.0f, 13.0f, kWhite);
            ui::text_fit(list, type.regular, g.title, x, y + 260.0f + 12.0f + 20.0f, 20.0f, 260.0f, kWhite);
            const std::string dev = !g.publishers.empty() ? g.publishers : g.publisher;
            if (!dev.empty())
                ui::text_fit(list, type.regular, dev, x, y + 260.0f + 12.0f + 20.0f + 2.0f + 15.0f, 15.0f, 260.0f, ui::Color::rgb(0x9aa6d6));
            list.pop_opacity();
        }
        list.pop_clip();
        if (visible.empty())
            ui::text(list, type.regular, tr("Nothing here yet"), 101.0f, 200.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));

        // Aligned with the grid's own top (y=140), not the screen's y=40 edge.
        ui::text(list, type.semibold, tr("Filters and sort"), 1553.0f, 140.0f + 22.0f, 28.0f, kWhite);
        // The sort button: row 0 of the panel's navigation, right under the title.
        {
            const bool on_focus = gh_filters_ && gh_filter_row_ == 0 && gh_focused_;
            const ui::Rect r{1553.0f, 200.0f, 266.0f, 40.0f};
            if (on_focus)
                list.rounded_rect(r.inset(-4.0f), 20.0f, ui::Color::rgb(0xffffff, 0.08f));
            list.bordered_rect(r, 20.0f, kClear, 1.0f, ui::Color::rgb(0xffffff, on_focus ? 0.55f : 0.3f));
            std::string sort_label;
            switch (gh_sort_)
            {
            case 1: sort_label = tr("Title Z–A"); break;
            case 2: sort_label = tr("Recently added"); break;
            default: sort_label = tr("Title A–Z"); break;
            }
            const float tw = type.medium.measure(sort_label, 15.0f);
            ui::text(list, type.medium, sort_label, r.x + r.w * 0.5f - 10.0f, r.y + 26.0f, 15.0f, kWhite, ui::Align::center);
            icons::draw(list, icons::Icon::chev_down, r.x + r.w * 0.5f + tw * 0.5f + 4.0f, r.y + 14.0f, 14.0f, kWhite, 2.2f);
        }
        const std::vector<GeodeFilterRow> rows = geode_filter_rows();
        float fy = 264.0f;
        int last_group = -1;
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        {
            const GeodeFilterRow &row = rows[static_cast<std::size_t>(i)];
            if (row.group != last_group)
            {
                if (last_group != -1)
                    fy += 24.0f;
                ui::text(list, type.semibold, row.group == 0 ? tr("Platform") : tr("Genre"), 1553.0f, fy + 16.0f, 16.0f, ui::Color::rgb(0xaab4ea));
                fy += 28.0f;
                last_group = row.group;
            }
            const bool on_focus = gh_filters_ && gh_filter_row_ == i + 1 && gh_focused_;
            if (on_focus)
                list.rounded_rect({1545.0f, fy - 5.0f, 274.0f, 28.0f}, 8.0f, ui::Color::rgb(0xffffff, 0.08f));
            draw_checkbox(list, type.semibold, 1553.0f, fy, row.checked);
            ui::text(list, type.regular, row.label, 1553.0f + 28.0f, fy + 14.0f, 15.0f, on_focus ? kWhite : ui::Color::rgb(0xffffff, 0.85f));
            fy += 28.0f;
        }
    }

    // ---- a game's page ----
    if (gh_screen_ == 2 && game != nullptr)
    {
        // Vitrine: a hero band behind the page (real art — hero, falling back to a
        // screenshot or the cover — the same fallback order as Home's hero).
        const Artwork *band = ctx_.art.get(game->id, api::ArtKind::hero);
        if (band == nullptr || band->width <= 0)
            band = ctx_.art.get(game->id, api::ArtKind::shot1);
        if (band == nullptr || band->width <= 0)
            band = ctx_.art.get(game->id, api::ArtKind::cover);
        if (band != nullptr && band->width > 0 && band->height > 0)
            ui::image_cover(list, band->texture, band->width, band->height, {0.0f, 0.0f, 1920.0f, 400.0f}, kWhite, 0.0f);
        list.gradient_rect({0.0f, 180.0f, 1920.0f, 220.0f}, 0.0f, ui::Color::rgb(0x1f1f1f, 0.0f), kVitrineBg);

        const ui::Rect pic{365.0f, 418.0f, 300.0f, 300.0f};
        list.shadow(pic, 26.0f, 30.0f, ui::Color::rgb(0x0e123c, 0.6f));
        const Artwork *art = ctx_.art.get(game->id, api::ArtKind::cover);
        if (art != nullptr && art->width > 0 && art->height > 0)
            ui::image_cover(list, art->texture, art->width, art->height, pic, kWhite, 26.0f);
        else
            ui::cover_placeholder(list, type, pic, game->title, 26.0f);
        ui::text_fit(list, type.light, game->title, 739.0f, 460.0f, 58.0f, 700.0f, kWhite);
        const Release *main = main_release(*game);
        const std::string year = !game->release_date.empty() ? game->release_date.substr(0, 4) : (main != nullptr && !main->release_date.empty() ? main->release_date.substr(0, 4) : std::string());
        const std::string publisher = !game->publishers.empty() ? game->publishers : !game->publisher.empty() ? game->publisher : (main != nullptr ? main->publisher : std::string());
        const std::string developer = !game->developers.empty() ? game->developers : std::string();
        const std::string genre = first_genre(*game);
        const std::string rows[6][2] = {
            {tr("Size"), main != nullptr && main->size_bytes > 0.0 ? format_bytes(main->size_bytes) : std::string()},
            {tr("Publisher"), publisher},
            {tr("Version"), main != nullptr ? main->version : std::string()},
            {tr("Year"), year},
            {tr("Developer"), developer},
            {tr("Genre"), genre}};
        for (int i = 0; i < 6; ++i)
        {
            const float y = 509.0f + static_cast<float>(i) * 75.0f;
            ui::text(list, type.regular, rows[i][0], 739.0f, y + 21.0f, 22.0f, kYellow);
            ui::text_fit(list, type.regular, rows[i][1].empty() ? std::string("-") : rows[i][1], 739.0f, y + 54.0f, 27.0f, 700.0f, kWhite);
        }
        fading_line(list, 1480.0f, 420.0f, 460.0f);
        const CollectionState owned = game_state(*game, state.jobs, state.library_games());
        const bool installed = owned.kind == CollectionState::Kind::library && owned.library != nullptr;
        const std::string labels[5] = {std::string(tr("Download")), tr("Screenshots"), tr("Videos"), tr("DLC"), tr("Updates")};
        const std::vector<int> actions = page_actions(state, *game);
        for (int slot = 0; slot < static_cast<int>(actions.size()); ++slot)
        {
            const int i = actions[static_cast<std::size_t>(slot)];
            const float y = 417.0f + static_cast<float>(slot) * 73.0f;
            const bool on = i == gh_action_;
            if (on)
                list.rounded_rect({1510.0f, y, 410.0f, 73.0f}, 8.0f, kVitrineBlue);
            const bool off = i == 0 && installed;
            ui::text_fit(list, type.medium, labels[i], 1544.0f, y + 46.0f, 24.0f, 310.0f, off ? ui::Color::rgb(0xffffff, 0.35f) : kWhite);
            if (on)
                icons::draw(list, icons::Icon::next, 1876.0f, y + 36.0f, 32.0f, kWhite, 2.6f);
        }
        // Vitrine: the Favourite heart, same real toggle as elsewhere (north/Triangle).
        {
            const bool fav = state.favourite(game->id);
            icons::draw(list, fav ? icons::Icon::heart_fill : icons::Icon::heart, 739.0f, 392.0f, 30.0f,
                        fav ? ui::Color::rgb(0xe84a6b) : ui::Color::rgb(0xffffff, 0.7f), 2.4f);
        }
    }

    // ---- the lists behind Screenshots, Videos, DLC and Updates ----
    if (gh_screen_ == 3 && game != nullptr)
    {
        const std::vector<PackRow> dlc = pack_list(state, *game, "DLC");
        const std::vector<PackRow> updates = pack_list(state, *game, "UPDATES");
        const Release *media = media_release(*game);
        const int shots = media == nullptr ? 0 : std::clamp(media->screenshots, 0, api::kMaxMedia);
        const int videos = media == nullptr ? 0 : std::clamp(static_cast<int>(media->videos.size()), 0, api::kMaxMedia);
        const int count = gh_tab_ == 1 ? shots : gh_tab_ == 2 ? videos : gh_tab_ == 3 ? static_cast<int>(dlc.size()) : static_cast<int>(updates.size());
        const char *const kTabs[5] = {"", "Screenshots", "Videos", "DLC", "Updates"};
        ui::text_fit(list, type.semibold, tr(kTabs[std::clamp(gh_tab_, 1, 4)]), 101.0f, 300.0f, 124.0f, 1500.0f, kWhite);
        ui::text(list, type.semibold, tr("Content"), 101.0f, 505.0f, 30.0f, kYellow);
        if (count == 0)
            ui::text(list, type.regular, tr("Nothing here yet"), 130.0f, 600.0f, 28.0f, ui::Color::rgb(0xffffff, 0.6f));
        list.push_clip({0.0f, 530.0f, 1920.0f, 470.0f});
        for (int i = 0; i < count; ++i)
        {
            const float y = 540.0f + (static_cast<float>(i) - gh_list_.value) * 86.0f;
            if (y < 440.0f || y > 1000.0f)
                continue;
            const bool on = i == gh_item_ && gh_focused_ && !gh_view_ && !gh_all_;
            const float row_w = gh_tab_ == 3 ? 1300.0f : gh_tab_ == 4 ? 1400.0f : 1160.0f;
            if (on)
            {
                list.rounded_rect({114.0f, y, row_w + 30.0f, 85.0f}, 12.0f, ui::Color::rgb(0xffffff, 0.10f));
                list.bordered_rect({114.0f, y, row_w + 30.0f, 85.0f}, 12.0f, kClear, 2.0f, ui::Color::rgb(0xffffff, 0.55f));
            }
            else
                list.rounded_rect({130.0f, y + 85.0f, row_w, 1.0f}, 0.0f, ui::Color::rgb(0xffffff, 0.12f));
            const ui::Rect thumb{130.0f, y + 6.0f, 130.0f, 73.0f};
            const api::ArtKind kind = gh_tab_ == 1 ? api::shot_kind(i) : gh_tab_ == 2 ? api::video_kind(i) : api::ArtKind::thumbnail;
            const Artwork *art = ctx_.art.get(game->id, kind);
            if (art != nullptr && art->width > 0 && art->height > 0)
                ui::image_cover(list, art->texture, art->width, art->height, thumb, kWhite, 6.0f);
            else
                list.rounded_rect(thumb, 6.0f, ui::Color::rgb(0xffffff, 0.08f));
            if (gh_tab_ == 2)
            {
                list.circle(thumb.cx(), thumb.y + thumb.h * 0.5f, 16.0f, ui::Color::rgb(0x000000, 0.55f));
                icons::draw(list, icons::Icon::next, thumb.cx() + 1.0f, thumb.y + thumb.h * 0.5f, 16.0f, kWhite);
            }
            std::string tag, name, size;
            if (gh_tab_ == 1)
            {
                tag = std::to_string(i + 1) + "/" + std::to_string(count);
                name = std::string(tr("Screenshot")) + " " + std::to_string(i + 1);
            }
            else if (gh_tab_ == 2)
            {
                tag = std::to_string(i + 1) + "/" + std::to_string(count);
                name = media != nullptr ? media->videos[static_cast<std::size_t>(i)] : std::string();
            }
            else
            {
                const PackRow &r = (gh_tab_ == 3 ? dlc : updates)[static_cast<std::size_t>(i)];
                tag = gh_tab_ == 3 ? std::string(tr("DLC")) : (r.version.empty() ? std::string(tr("Update")) : "v" + r.version);
                name = r.name;
                size = r.size > 0.0 ? format_bytes(r.size) : std::string();
            }
            if (gh_tab_ >= 3)
            {
                // DLC and Updates: Title, Version and Size, each label in yellow over its value.
                const PackRow &r = (gh_tab_ == 3 ? dlc : updates)[static_cast<std::size_t>(i)];
                ui::text(list, type.regular, tr("Title"), 288.0f, y + 32.0f, 22.0f, kYellow);
                const float vx = gh_tab_ == 3 ? 900.0f : 1020.0f, sx = gh_tab_ == 3 ? 1140.0f : 1250.0f;
                ui::text_fit(list, type.regular, r.name, 288.0f, y + 60.0f, 22.0f, vx - 288.0f - 40.0f, kWhite);
                ui::text(list, type.regular, tr("Version"), vx, y + 32.0f, 21.0f, kYellow);
                ui::text_fit(list, type.regular, r.version.empty() ? std::string("-") : r.version, vx, y + 60.0f, 22.0f, 200.0f, kWhite);
                ui::text(list, type.regular, tr("Size"), sx, y + 32.0f, 21.0f, kYellow);
                ui::text(list, type.regular, size.empty() ? std::string("-") : size, sx, y + 60.0f, 22.0f, kWhite);
                continue;
            }
            ui::text(list, type.regular, tag, 288.0f, y + 32.0f, 22.0f, kYellow);
            ui::text_fit(list, type.regular, name, 288.0f, y + 60.0f, 22.0f, 520.0f, kWhite);
            if (!size.empty())
            {
                ui::text(list, type.regular, tr("Size"), 860.0f, y + 32.0f, 21.0f, ui::Color::rgb(0xffffff, 0.5f));
                ui::text(list, type.regular, size, 860.0f, y + 60.0f, 22.0f, kWhite);
            }
        }
        list.pop_clip();
        if (gh_tab_ == 3 && count > 0)
        {
            // Same line and button column as a game's page: one button installs every DLC.
            fading_line(list, 1480.0f, 420.0f, 460.0f);
            if (gh_all_ && gh_focused_)
                list.rounded_rect({1510.0f, 417.0f, 410.0f, 73.0f}, 0.0f, kBlue);
            ui::text_fit(list, type.medium, tr("Install all"), 1544.0f, 417.0f + 46.0f, 24.0f, 310.0f, kWhite);
            if (gh_all_ && gh_focused_)
                icons::draw(list, icons::Icon::next, 1876.0f, 417.0f + 36.0f, 32.0f, kWhite, 2.6f);
        }
    }

    // The popup: the picture large, over everything, with its name and rank.
    const float view = gh_view_in_.value;
    const Release *media = game == nullptr ? nullptr : media_release(*game);
    if (view > 0.01f && media != nullptr && game != nullptr && (gh_tab_ == 1 || gh_tab_ == 2))
    {
        const bool videos = gh_tab_ == 2;
        const int count = std::clamp(videos ? static_cast<int>(media->videos.size()) : media->screenshots, 0, api::kMaxMedia);
        const int at = std::clamp(gh_item_, 0, std::max(0, count - 1));
        list.push_opacity(view);
        list.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, ui::Color::rgb(0x000000, gh_full_ ? 1.0f : 0.9f));
        const ui::Rect box = gh_full_ ? ui::Rect{0.0f, 0.0f, 1920.0f, 1080.0f} : ui::Rect{160.0f, 110.0f, 1600.0f, 760.0f};
        const api::ArtKind kind = videos ? api::video_kind(at) : api::shot_kind(at);
        const Artwork *art = ctx_.art.get(game->id, kind);
        ui::Rect pic = box;
        const bool playing = videos && ctx_.trailer != nullptr && ctx_.trailer->texture() != 0 && ctx_.trailer->width() > 0;
        if (playing)
        {
            const float scale = std::min(box.w / static_cast<float>(ctx_.trailer->width()), box.h / static_cast<float>(ctx_.trailer->height()));
            pic.w = static_cast<float>(ctx_.trailer->width()) * scale;
            pic.h = static_cast<float>(ctx_.trailer->height()) * scale;
            pic.x = box.x + (box.w - pic.w) * 0.5f;
            pic.y = box.y + (box.h - pic.h) * 0.5f;
            ui::image_cover(list, ctx_.trailer->texture(), ctx_.trailer->width(), ctx_.trailer->height(), pic, kWhite, 0.0f);
        }
        else if (art != nullptr && art->width > 0 && art->height > 0)
        {
            const float scale = std::min(box.w / static_cast<float>(art->width), box.h / static_cast<float>(art->height));
            pic.w = static_cast<float>(art->width) * scale;
            pic.h = static_cast<float>(art->height) * scale;
            pic.x = box.x + (box.w - pic.w) * 0.5f;
            pic.y = box.y + (box.h - pic.h) * 0.5f;
            ui::image_cover(list, art->texture, art->width, art->height, pic, kWhite, 0.0f);
        }
        else
            list.rounded_rect(pic, 0.0f, ui::Color::rgb(0xffffff, 0.08f));
        if (videos && !playing)
        {
            list.circle(pic.cx(), pic.y + pic.h * 0.5f, 64.0f, ui::Color::rgb(0x000000, 0.55f));
            icons::draw(list, icons::Icon::next, pic.cx() + 4.0f, pic.y + pic.h * 0.5f, 54.0f, cn::kInk);
            if (ctx_.trailer != nullptr && ctx_.trailer->state() != Trailer::State::idle)
            {
                const bool failed = ctx_.trailer->state() == Trailer::State::failed;
                std::string line = failed ? std::string(tr("Trailer unavailable")) + " \xC2\xB7 " + ctx_.trailer->error() : std::string(tr("Loading the trailer")) + "\xE2\x80\xA6 " + ctx_.trailer->stage();
                list.rounded_rect({pic.x, pic.y + pic.h - 64.0f, pic.w, 64.0f}, 0.0f, ui::Color::rgb(0x000000, 0.6f));
                ui::text_fit(list, type.regular, line, pic.x + 24.0f, pic.y + pic.h - 22.0f, 24.0f, pic.w - 48.0f, failed ? cn::kGold : cn::kInk);
            }
        }
        else if (videos && ctx_.trailer != nullptr && ctx_.trailer->paused())
        {
            list.circle(pic.cx(), pic.y + pic.h * 0.5f, 64.0f, ui::Color::rgb(0x000000, 0.55f));
            icons::draw(list, icons::Icon::pause, pic.cx(), pic.y + pic.h * 0.5f, 54.0f, cn::kInk);
        }
        if (!gh_full_)
        {
            const float ty = box.y + box.h + 44.0f;
            const std::string name = videos ? media->videos[static_cast<std::size_t>(at)] : std::string(tr("Screenshot")) + " " + std::to_string(at + 1);
            ui::text_fit(list, type.semibold, name, box.x, ty + 56.0f, 40.0f, box.w - 220.0f, cn::kInk);
            ui::text(list, type.regular, std::to_string(at + 1) + "/" + std::to_string(count), box.x + box.w, ty + 52.0f, 26.0f, cn::kDim, ui::Align::right);
        }
        list.pop_opacity();
    }
    if ((gh_screen_ == 2 || gh_screen_ == 3) && ctx_.store.action().busy)
    {
        // A download, a DLC or an update was asked for and the console has not taken it yet.
        list.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, ui::color::night0.with_alpha(0.94f));
        cn::spinner(ctx_, list, 960.0f, 470.0f, 92.0f, 8.0f);
        ui::text(list, type.light, tr("Download getting ready\xE2\x80\xA6"), 960.0f, 612.0f, 46.0f, kWhite, ui::Align::center);
    }
}

std::vector<hui::ui::Hint> DiscoverScreen::geode_hints() const
{
    using hui::ui::Button;
    if (gh_screen_ == 4)
        return {{Button::cross, tr("Type")}, {Button::square, tr("Delete")}, {Button::triangle, tr("Space")}, {Button::l2, tr("Capitals")}, {Button::r2, tr("Symbols")}, {Button::circle, tr("Back")}};
    if (gh_screen_ == 5)
        return {{Button::cross, tr("Open")}, {Button::circle, tr("Back")}, {Button::l1, tr("Platform"), Button::r1}};
    if (gh_screen_ == 0 && gh_cat_ == 0)
        return {{Button::cross, tr("Select")}, {Button::square, tr("See all")}, {Button::l1, tr("Categories"), Button::r1}};
    if (gh_screen_ == 0 && gh_bar_)
        return {{Button::cross, tr("Select")}, {Button::l1, tr("Categories"), Button::r1}};
    if (gh_screen_ <= 1)
        return {{Button::cross, tr("Open")}, {Button::circle, tr("Back")}, {Button::l1, tr("Categories"), Button::r1}};
    if (gh_screen_ == 2)
        return {{Button::cross, tr("Select")}, {Button::circle, tr("Back")}, {Button::triangle, tr("Favourite")}};
    if (gh_view_)
        return {{Button::circle, tr("Close")}, {Button::triangle, tr(gh_full_ ? "Reduce" : "Full screen")}, {Button::l1, tr("Games"), Button::r1}};
    if (gh_tab_ == 1 || gh_tab_ == 2)
        return {{Button::cross, tr("Open")}, {Button::circle, tr("Back")}};
    return {{Button::circle, tr("Back")}};
}


// ---- the start-up screen ----

namespace
{
// Appends the points of a cubic curve (its first point is the current one).
void bezier(std::vector<float> &pts, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3)
{
    for (int i = 1; i <= 10; ++i)
    {
        const float u = static_cast<float>(i) / 10.0f, v = 1.0f - u;
        pts.push_back(v * v * v * x0 + 3.0f * v * v * u * x1 + 3.0f * v * u * u * x2 + u * u * u * x3);
        pts.push_back(v * v * v * y0 + 3.0f * v * v * u * y1 + 3.0f * v * u * u * y2 + u * u * u * y3);
    }
}

// A rounded line through the points (pairs of x, y).
void stroke_poly(hui::gfx::DrawList &list, const std::vector<float> &pts, float thickness, ui::Color color)
{
    const int n = static_cast<int>(pts.size() / 2);
    for (int i = 0; i < n; ++i)
    {
        list.circle(pts[2 * i], pts[2 * i + 1], thickness * 0.5f, color);
        if (i > 0)
            list.line(pts[2 * i - 2], pts[2 * i - 1], pts[2 * i], pts[2 * i + 1], thickness, color);
    }
}

// The magnifier (Search): a lens and its handle.
void draw_search_logo(hui::gfx::DrawList &list, float cx, float cy, float u, ui::Color c)
{
    const float ox = cx - 16.0f * u, oy = cy - 16.0f * u;
    list.ring(ox + 14.0f * u, oy + 14.0f * u, 10.1f * u, 2.2f * u, c);
    std::vector<float> handle{ox + 21.5f * u, oy + 21.5f * u, ox + 28.0f * u, oy + 28.0f * u};
    stroke_poly(list, handle, 2.2f * u, c);
}

// The house (Home): a roof, the walls and a door.
void draw_house_logo(hui::gfx::DrawList &list, float cx, float cy, float u, ui::Color c)
{
    const float ox = cx - 16.0f * u, oy = cy - 16.0f * u, t = 2.2f * u;
    const auto P = [&](std::vector<float> &v, float x, float y) { v.push_back(ox + x * u); v.push_back(oy + y * u); };
    std::vector<float> roof, walls, door;
    P(roof, 4.0f, 15.0f); P(roof, 16.0f, 5.0f); P(roof, 28.0f, 15.0f);
    P(walls, 7.0f, 13.0f); P(walls, 7.0f, 26.0f); P(walls, 25.0f, 26.0f); P(walls, 25.0f, 13.0f);
    P(door, 13.0f, 26.0f); P(door, 13.0f, 18.0f); P(door, 19.0f, 18.0f); P(door, 19.0f, 26.0f);
    stroke_poly(list, roof, t, c);
    stroke_poly(list, walls, t, c);
    stroke_poly(list, door, t, c);
}

// The three step icons, drawn like the mockup's 32-unit icons at u pixels a unit.
void draw_step_icon(hui::gfx::DrawList &list, int step, float cx, float cy, float u, ui::Color c)
{
    const float ox = cx - 16.0f * u, oy = cy - 16.0f * u, t = 2.2f * u;
    const auto P = [&](float x, float y) { return std::pair<float, float>{ox + x * u, oy + y * u}; };
    if (step == 0)
    {
        // Power: a stem and an open ring.
        list.line(ox + 16.0f * u, oy + 5.0f * u, ox + 16.0f * u, oy + 15.0f * u, t, c);
        list.circle(ox + 16.0f * u, oy + 5.0f * u, t * 0.5f, c);
        list.circle(ox + 16.0f * u, oy + 15.0f * u, t * 0.5f, c);
        list.arc(ox + 16.0f * u, oy + 16.1f * u, 10.0f * u + t * 0.5f, t, 0.7069f, 4.869f, c, true);
    }
    else if (step == 1)
    {
        // A book: two pages and the fold.
        std::vector<float> pts;
        const auto add = [&](float x, float y) { const auto p = P(x, y); pts.push_back(p.first); pts.push_back(p.second); };
        const auto curve = [&](float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3)
        {
            const auto a = P(x0, y0), b = P(x1, y1), d = P(x2, y2), e = P(x3, y3);
            bezier(pts, a.first, a.second, b.first, b.second, d.first, d.second, e.first, e.second);
        };
        add(5.0f, 6.5f);
        curve(5.0f, 6.5f, 9.0f, 5.0f, 13.0f, 5.5f, 16.0f, 8.0f);
        curve(16.0f, 8.0f, 19.0f, 5.5f, 23.0f, 5.0f, 27.0f, 6.5f);
        add(27.0f, 25.0f);
        curve(27.0f, 25.0f, 23.0f, 23.5f, 19.0f, 24.0f, 16.0f, 26.5f);
        curve(16.0f, 26.5f, 13.0f, 24.0f, 9.0f, 23.5f, 5.0f, 25.0f);
        add(5.0f, 6.5f);
        stroke_poly(list, pts, t, c);
        const auto a = P(16.0f, 8.0f), b = P(16.0f, 25.5f);
        list.line(a.first, a.second, b.first, b.second, t, c);
    }
    else
    {
        // A picture: its frame, a sun and a hill.
        list.bordered_rect({ox + 2.9f * u, oy + 4.9f * u, 26.2f * u, 22.2f * u}, 4.1f * u, kClear, t, c);
        list.ring(ox + 11.5f * u, oy + 13.0f * u, 3.3f * u, t, c);
        std::vector<float> hill;
        for (const auto &xy : {std::pair<float, float>{5.0f, 23.0f}, {12.0f, 17.0f}, {17.0f, 21.0f}, {21.0f, 18.0f}, {27.0f, 23.5f}})
        {
            const auto p = P(xy.first, xy.second);
            hill.push_back(p.first);
            hill.push_back(p.second);
        }
        stroke_poly(list, hill, t, c);
    }
}
} // namespace

void draw_startup_screen(hui::gfx::DrawList &list, const ui::Type &type, int step, float progress, const std::string &note,
                         const std::string &title, const std::string &body, float clock)
{
    // The top line: the mark, the name and the time.
    draw_playstation_mark(list, 101.0f, 77.0f, 62.0f, kWhite);
    ui::text(list, type.regular, "PlayStation", 185.0f, 88.0f, 33.0f, kWhite);
    {
        // The Wi-Fi mark, left of the time.
        const std::string now = clock_text();
        const float w = ui::text(list, type.regular, now, 1822.0f, 88.0f, 33.0f, kWhite, ui::Align::right);
        icons::draw(list, icons::Icon::wifi, 1822.0f - w - 38.0f, 74.5f, 34.0f, kWhite, 2.6f);
    }

    if (title.empty())
    {
        // The PlayStation mark on the right, in a breathing glow (as on the old opening screen).
        const float pulse = 0.5f + 0.5f * std::sin(clock * 2.1f);
        list.glow({1030.0f, 20.0f, 900.0f, 900.0f}, 450.0f, 220.0f, ui::Color::rgb(0xa08cff, 0.12f + 0.14f * pulse));
        list.glow({1236.0f, 300.0f, 488.0f, 340.0f}, 140.0f, 70.0f, ui::Color::rgb(0xa08cff, 0.10f + 0.26f * pulse));
        draw_playstation_mark(list, 1196.0f, 470.0f, 568.0f, ui::Color::rgb(0x9fb1f2));
    }
    ui::text_fit(list, type.semibold, title.empty() ? std::string(tr("Starting\xE2\x80\xA6")) : title + ".", 101.0f, 404.0f, 124.0f, 1500.0f, kWhite);
    if (body.empty())
    {
        ui::text(list, type.light, tr("The catalogue is getting ready,"), 101.0f, 520.0f, 46.0f, kWhite);
        ui::text(list, type.light, tr("a few moments are enough."), 101.0f, 580.0f, 46.0f, kWhite);
    }
    else
        ui::paragraph(list, type.light, body, 101.0f, 520.0f, 42.0f, 1500.0f, 56.0f, kWhite, 2);

    // The three steps: the one under way is lit.
    const char *const labels[3] = {tr("Startup"), tr("Catalogue"), tr("Pictures")};
    for (int i = 0; i < 3; ++i)
    {
        const float cx = 101.0f + 75.0f + 190.0f * static_cast<float>(i);
        list.push_opacity(i == step ? 1.0f : 0.4f);
        const ui::Color tint = i == step ? kYellow : kWhite;
        draw_step_icon(list, i, cx, 692.0f, 2.0f, tint);
        ui::text(list, type.regular, labels[i], cx, 757.0f, 21.0f, tint, ui::Align::center);
        list.pop_opacity();
    }

    // The download: a thin bar, its percentage on the same line, and what is being fetched.
    if (progress >= 0.0f)
    {
        const float p = std::clamp(progress, 0.0f, 1.0f);
        const float bx = 101.0f, bw = 448.0f, by = 825.0f;
        list.rounded_rect({bx, by - 2.0f, bw, 4.0f}, 2.0f, ui::Color::rgb(0xffffff, 0.18f));
        if (p > 0.0f)
            list.rounded_rect({bx, by - 2.0f, std::max(4.0f, bw * p), 4.0f}, 2.0f, kBlue);
        ui::text(list, type.regular, std::to_string(static_cast<int>(p * 100.0f + 0.5f)) + "%", 631.0f, 832.0f, 21.0f, kWhite, ui::Align::right);
        if (!note.empty())
            ui::text(list, type.regular, note, 101.0f, 873.0f, 21.0f, ui::Color::rgb(0xffffff, 0.8f));
    }
}

void draw_geode_sky(hui::gfx::DrawList &list, const ui::Type &type)
{
    // The top line: the mark, the name and the time.
    draw_playstation_mark(list, 101.0f, 77.0f, 62.0f, kWhite);
    ui::text(list, type.regular, "PlayStation", 185.0f, 88.0f, 33.0f, kWhite);
    {
        // The Wi-Fi mark, left of the time.
        const std::string now = clock_text();
        const float w = ui::text(list, type.regular, now, 1822.0f, 88.0f, 33.0f, kWhite, ui::Align::right);
        icons::draw(list, icons::Icon::wifi, 1822.0f - w - 38.0f, 74.5f, 34.0f, kWhite, 2.6f);
    }
}

void draw_fading_line(hui::gfx::DrawList &list, float x, float top, float height)
{
    fading_line(list, x, top, height);
}

} // namespace orbit
