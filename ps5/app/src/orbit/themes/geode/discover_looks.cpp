// Géode - Discover: the focused game's art across the screen, chips and a line of games.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/geode/appearance.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/geode/look.hpp"
#include "orbit/themes/geode/screens.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <vector>

namespace orbit::geode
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

// Whether this installed title has a patch waiting on Sony's servers right now (the
// same list the dedicated Updates screen shows); nullptr when there is none, blocked
// or not. Searched by the Library's own title_id, not the catalogue's id.
const GameUpdateItem *find_game_update(const GameUpdateStatus &status, const std::string &title_id)
{
    for (const GameUpdateItem &item : status.games)
        if (item.title_id == title_id)
            return &item;
    for (const GameUpdateItem &item : status.blocked)
        if (item.title_id == title_id)
            return &item;
    return nullptr;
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
    std::string name, version, id; // id: the file to download; empty only for a Sony-patch placeholder (no file of its own)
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
            // A PKG the server itself tagged UPDATES (its "updates/" folder, same scanning
            // as a DLC's own folder) is a real file with a real id, not just the Sony-patch
            // placeholder the "else" below adds — so it keeps its id regardless of the tab.
            add(dlc_tab ? dlc_name(r, std::string()) : without_pkg(r.filename), r.version, r.size_bytes, r.id);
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

// The vitrine game page's DLC list, Updates list and "has an update" flag: pack_list()
// rescans the whole catalogue (and, for Updates, the server's own update check) on every
// call, yet update_geode() and draw_geode() each read them for the same focused game
// several times a frame. One instance of DiscoverScreen exists for the app's lifetime
// (App::discover_), so a single cache here, keyed on the game and on everything the three
// lists actually depend on, is simpler than threading new mutable fields through the class
// just to hold a file-local PackRow type.
// A job keeps its slot in state.jobs until it's explicitly removed, so its status changes
// (e.g. "downloading" -> "complete") in place — jobs.size() alone would miss exactly that
// change, which is what game_state()/release_state() actually key their result on. A cheap
// fingerprint of every job's id and status catches it instead.
std::size_t jobs_fingerprint(const std::vector<Job> &jobs)
{
    std::size_t h = jobs.size();
    for (const Job &job : jobs)
    {
        h = h * 1000003u ^ std::hash<std::string>{}(job.id);
        h = h * 1000003u ^ std::hash<std::string>{}(job.status);
    }
    return h;
}

struct GamePagePacks
{
    std::string game_id;
    std::uint64_t catalog_serial = ~0ull;
    double updates_checked_at = -1.0;
    double library_updated_at = -1.0;
    std::size_t jobs_fp = ~std::size_t{0};
    std::vector<PackRow> dlc, updates;
    bool has_update = false;
    bool valid = false;
};
GamePagePacks g_page_packs;

const GamePagePacks &game_page_packs(const Snapshot &state, const Game &game)
{
    const std::size_t jobs_fp = jobs_fingerprint(state.jobs);
    if (!g_page_packs.valid || g_page_packs.game_id != game.id || g_page_packs.catalog_serial != state.catalog_serial ||
        g_page_packs.updates_checked_at != state.game_update_status.checked_at ||
        g_page_packs.library_updated_at != state.library.updated_at || g_page_packs.jobs_fp != jobs_fp)
    {
        g_page_packs.game_id = game.id;
        g_page_packs.catalog_serial = state.catalog_serial;
        g_page_packs.updates_checked_at = state.game_update_status.checked_at;
        g_page_packs.library_updated_at = state.library.updated_at;
        g_page_packs.jobs_fp = jobs_fp;
        g_page_packs.dlc = pack_list(state, game, "DLC");
        g_page_packs.updates = pack_list(state, game, "UPDATES");
        const CollectionState owned = game_state(game, state.jobs, state.library_games());
        g_page_packs.has_update = owned.kind == CollectionState::Kind::library && owned.library != nullptr &&
            (std::any_of(g_page_packs.updates.begin(), g_page_packs.updates.end(),
                         [](const PackRow &r) { return !r.id.empty(); }) ||
             find_game_update(state.game_update_status, owned.library->title_id) != nullptr);
        g_page_packs.valid = true;
    }
    return g_page_packs;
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

// The vitrine game page shows a game's screenshots in two places: the inline carousel, and
// the About background + its 3 feature tiles below it (4 pictures). When there are enough
// screenshots to give each its own, the About/feature set is carved out of the end of the
// list so nothing appears twice in both places; when there aren't enough, they share rather
// than leave blank tiles.
struct AboutShotSplit { int carousel_shots; int about_base; };
AboutShotSplit about_shot_split(int total_shots)
{
    constexpr int kAboutImageCount = 4; // 1 background + 3 feature tiles
    if (total_shots > kAboutImageCount)
        return {total_shots - kAboutImageCount, total_shots - kAboutImageCount};
    return {total_shots, 0};
}



constexpr int kCategories = 6; // Home, Explorer, (2 and 3 retired), Search, then App settings
constexpr int kHomeLatest = 12; // candidate pool for the hero row (gh_cats_[0].games); it only ever focuses the first 8
// The hero row's own column count (8, mockup) — separate from kHomeCols (6, below):
// unlike Genres/Applications, the hero row is always exactly one line, never two.
constexpr int kHeroCols = 8;
// The hero row's own tile size (mockup: 120px, ×4/3), smaller than every other
// grid's kGridTile (226.667, below) so 8 of them still fit the same 1560px width
// at the same kGridGap (30px mockup, unchanged): 8×160+7×40=1560.
constexpr float kHeroTile = 160.0f;

// Vitrine Home layout, ported from the Figma mockup (Accueil-Vitrine, 1440px-wide
// canvas) at the engine's 4/3 scale (1920/1440): a 180px side margin (135*4/3) and a
// uniform 74.67px gap (56*4/3) between every section below the hero (baked into
// kVitrineHomeRowY below, not a named constant of its own).
constexpr float kVitrineMargin = 180.0f;
// Baseline for a Home section's own title, vertically centred (as the mockup's
// flex-centred header now is) in the 81.333px band above its first row
// (kRowOffset below): box centre (40.667) plus a 30px semibold face's usual
// baseline-below-centre offset.
constexpr float kTitleBaselineY = 51.667f;

// Where each of vitrine Home's 4 static sections (gh_row_) starts, label included: enough
// room for the hero (1920x900 — top menu, slider, logo — with the New Releases hero
// row overlapping its lower part, not full-screen anymore), then Genres' 2 rows,
// then Éditeur's banners + icon row, then Collections' 1 row, before Applications.
// Matches the mockup's own absolute tops (×4/3): Genres @898, Éditeur @1377,
// Collections @1886, Applications @2213 — not just the old array minus the
// removed Nouveautés section, which left the New Releases hero row (now the
// same 226.667px-tall tiles as every other grid, taller than old Trending's
// 172px cards) not fully scrolled away by the time Genres pins at the top.
constexpr float kVitrineHomeRowY[4] = {1197.333f, 1836.0f, 2514.667f, 2950.667f};
// The on-screen Y the *focused* row's own label scrolls to (see gh_vscroll_.target
// below) — a small on-screen margin, not kVitrineHomeRowY[0] itself (that's the
// hero's full height away, which would leave the focused row off-screen).
constexpr float kVitrineHomeRowPinY = 48.0f;
void stroke_poly(hui::gfx::DrawList &list, const std::vector<float> &pts, float thickness, ui::Color color);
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
    {"ea", "EA", "electronic arts|ea sports"},
    {"xbox-game-studios", "Xbox Game Studios", "xbox game studios|microsoft studios|microsoft game studios|bethesda|mojang"},
    {"square-enix", "Square Enix", "square enix"},
    {"2k", "2K", "2k games|2k sports|take-two|2k"},
    {"bandai", "Bandai Namco Entertainment", "bandai namco entertainment|bandai namco|namco"},
};

// Vitrine Home's Applications row: 12 fixed streaming-app tiles. These aren't games
// themselves, but confirming one looks for a catalogue entry whose title names it
// (app_game(), below) and opens that game's own page — the same "Télécharger" page
// as any other game, so the app's own PKG can be installed from there. Nothing
// matches yet in this preview's fixture catalogue, so confirm falls back to a
// simple page showing the tile's own art (draw_geode_app).
struct FixedApp
{
    VitrineImage VitrineArt::*image;
    const char *label;
    const char *match; // lowercase phrase looked for in a game's title (app_game())
};
constexpr FixedApp kFixedApps[12] = {
    {&VitrineArt::app_apple_tv, "Apple TV", "apple tv"},
    {&VitrineArt::app_canal_plus, "Canal+", "canal+"},
    {&VitrineArt::app_crunchyroll, "Crunchyroll", "crunchyroll"},
    {&VitrineArt::app_disney_plus, "Disney+", "disney+"},
    {&VitrineArt::app_hulu, "Hulu", "hulu"},
    {&VitrineArt::app_netflix, "Netflix", "netflix"},
    {&VitrineArt::app_peacock, "Peacock", "peacock"},
    {&VitrineArt::app_plex, "Plex", "plex"},
    {&VitrineArt::app_prime_video, "Prime Video", "prime video"},
    {&VitrineArt::app_spotify, "Spotify", "spotify"},
    {&VitrineArt::app_twitch, "Twitch", "twitch"},
    {&VitrineArt::app_youtube, "YouTube", "youtube"},
};
// The first catalogue game whose title names this app (normalized(): lowercase,
// apostrophes stripped) — null if none is installed/scanned yet.
const Game *app_game(const Snapshot &state, const FixedApp &app)
{
    for (const Game &g : state.games)
        if (normalized(g.title).find(app.match) != std::string::npos)
            return &g;
    return nullptr;
}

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
// Vitrine: the new Géode storefront look (Home only, for now). The owner's choice
// in Settings (Appearance > Background): the base tone of whichever background preset
// is chosen (flat presets are just one colour; animated ones use their darkest tone here).
ui::Color kVitrineBg()
{
    return appearance::backdrop(appearance::selected(), 0.0f).colors[0];
}
const ui::Color kVitrineBlue = ui::Color::rgb(0x0072ce); // PlayStation blue

// The flat colour a hero's bottom fade settles into. When the ambient glow (Settings >
// Appearance > Background > Ambient glow) is on, the page's real background there isn't
// kVitrineBg() any more — it's frame.backdrop painted in one of the 6 glow colour themes
// (Glow colour) — so the fade has to sink into that theme's own deep base tone (colors[0],
// the darkest of the four) instead of the chosen preset's. With the glow off, the page
// really is flat kVitrineBg() (the preset's own base tone), as before.
ui::Color kVitrineFadeColor()
{
    if (!look::prefs().geode_glow)
        return kVitrineBg();
    hui::gfx::BackdropSpec tmp;
    hui::gfx::apply_rays_theme(tmp, static_cast<hui::gfx::RaysTheme>(look::prefs().geode_glow_theme));
    return tmp.colors[0];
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

// The platform badge ("PS4"/"PS5") on a cover's top-left corner, same on every vitrine
// grid (Explorer, Rechercher, "Tout voir", and Home's New Releases rows).
// (x, y) is the badge's own top-left corner (mockup: 10,10 on a 260px cover). A plain
// dark text pill.
void draw_platform_badge(hui::gfx::DrawList &list, const ui::Type &type, const VitrineArt &, const std::string &platform, float x, float y)
{
    const std::string plat = platform == "ps4" ? "PS4" : "PS5";
    constexpr float kBadgeHeight = 22.0f;
    const float pw = type.semibold.measure(plat, 13.0f);
    list.rounded_rect({x, y, pw + 20.0f, kBadgeHeight}, 4.0f, ui::Color::rgb(0x0a0e28, 0.65f));
    ui::text(list, type.semibold, plat, x + 10.0f, y + 16.0f, 13.0f, kWhite);
}

// The bundled PEGI badge matching a game's own age_rating ("PEGI 16", server/lib/Igdb.php),
// or nullptr when it isn't a PEGI rating, or a value Géode doesn't carry an image for.
const VitrineImage *pegi_badge(const VitrineArt &art, const std::string &age_rating)
{
    constexpr const char kPrefix[] = "PEGI ";
    if (age_rating.rfind(kPrefix, 0) != 0)
        return nullptr;
    const std::string value = age_rating.substr(sizeof(kPrefix) - 1);
    if (value == "3")
        return &art.pegi_3;
    if (value == "7")
        return &art.pegi_7;
    if (value == "12")
        return &art.pegi_12;
    if (value == "16")
        return &art.pegi_16;
    if (value == "18")
        return &art.pegi_18;
    return nullptr;
}

// The generic PEGI content description shown next to pegi_badge() above, in place of
// IGDB's own age_rating_descriptors (e.g. "Violence, Fear"): a fixed, plain-language
// paragraph per rating value, not the scraped keyword list. Empty when age_rating
// isn't a PEGI value Géode carries one for (pegi_badge() returns nullptr too, then).
std::string_view pegi_description(const std::string &age_rating)
{
    constexpr const char kPrefix[] = "PEGI ";
    if (age_rating.rfind(kPrefix, 0) != 0)
        return {};
    const std::string value = age_rating.substr(sizeof(kPrefix) - 1);
    if (value == "3")
        return tr("PEGI 3 content description");
    if (value == "7")
        return tr("PEGI 7 content description");
    if (value == "12")
        return tr("PEGI 12 content description");
    if (value == "16")
        return tr("PEGI 16 content description");
    if (value == "18")
        return tr("PEGI 18 content description");
    return {};
}

} // namespace

// The DÉCOUVRIR / EXPLORER / RECHERCHER / SETTINGS tabs, identical on every vitrine
// screen (Home, Explorer, Search, Settings): same position, same tracked-caps style,
// the active one underlined.
// active: 0 Discover, 1 Explore, 2 Search, 3 Settings.
void draw_geode_tabs(hui::gfx::DrawList &list, const ui::Type &type, float x, float baseline, int active)
{
    const ui::Color inactive = ui::Color::rgb(0x6b7399);
    // Mockup's own separator colour between tab labels (Accueil-Vitrine's hero menu).
    const ui::Color pipe = ui::Color::rgb(0x55597a);
    constexpr float kGap = 36.0f, kSize = 18.0f;
    float ux = x, uw = 0.0f;
    float w = tabs_text(list, type.semibold, tr("Discover"), x, baseline, kSize, active == 0 ? kWhite : inactive);
    if (active == 0) { ux = x; uw = w; }
    x += w + kGap * 0.5f;
    ui::text(list, type.semibold, "|", x, baseline, kSize, pipe);
    x += kGap * 0.5f;
    w = tabs_text(list, type.semibold, tr("Explore"), x, baseline, kSize, active == 1 ? kWhite : inactive);
    if (active == 1) { ux = x; uw = w; }
    x += w + kGap * 0.5f;
    ui::text(list, type.semibold, "|", x, baseline, kSize, pipe);
    x += kGap * 0.5f;
    w = tabs_text(list, type.semibold, tr("Search"), x, baseline, kSize, active == 2 ? kWhite : inactive);
    if (active == 2) { ux = x; uw = w; }
    x += w + kGap * 0.5f;
    ui::text(list, type.semibold, "|", x, baseline, kSize, pipe);
    x += kGap * 0.5f;
    w = tabs_text(list, type.semibold, tr("Settings"), x, baseline, kSize, active == 3 ? kWhite : inactive);
    if (active == 3) { ux = x; uw = w; }
    list.rounded_rect({ux, baseline + 12.0f, uw, 3.0f}, 1.5f, kVitrineBlue);
}

// draw_geode_tabs, with its own frosted glass pill behind it — every vitrine
// screen (Home, Explorer, Search, a game's own page) gets this, not just Home.
void draw_geode_menu(Frame &frame, const ui::Type &type, float x, float baseline, int active)
{
    // No pill behind the tabs any more — they sit directly over the ambient
    // glow backdrop, like the reference.
    draw_geode_tabs(frame.overlay, type, x, baseline, active);
}

// The bar rect and the drawn (possibly truncated) width of the typed query, so a
// caller that also draws its own text cursor doesn't need to re-measure the text.
struct GeodeSearchRow
{
    ui::Rect bar;
    float typed_w = 0.0f;
};

// Search (both the keyboard screen and the results grid above it): a half-width
// search bar plus the same Tous/PS5/PS4 platform chips as "Voir tout" beside it,
// in that same chip style (thin border, filled pill when selected) rather than the
// bar's old heavier look — the whole row centred horizontally, at the bar's own
// original vertical placement (y=140, 64px tall).
GeodeSearchRow draw_geode_search_row(hui::gfx::DrawList &list, const ui::Type &type, const std::string &query, int platform, bool bar_on)
{
    constexpr float kBarW = 780.0f, kBarH = 64.0f, kChipH = 40.0f, kGap = 14.0f;
    const float centre_y = 140.0f + kBarH * 0.5f;

    struct Chip { std::string text; float w; };
    std::array<Chip, 3> chips;
    float chips_w = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        chips[static_cast<std::size_t>(i)].text = i == 0 ? std::string(tr("All")) : i == 1 ? std::string("PS5") : std::string("PS4");
        chips[static_cast<std::size_t>(i)].w = type.regular.measure(chips[static_cast<std::size_t>(i)].text, 18.0f) + 40.0f;
        chips_w += chips[static_cast<std::size_t>(i)].w + kGap;
    }
    const float total_w = kBarW + kGap + chips_w;
    float x = (1920.0f - total_w) * 0.5f;

    const ui::Rect bar{x, centre_y - kBarH * 0.5f, kBarW, kBarH};
    if (bar_on)
        list.rounded_rect(bar.inset(-4.0f), bar.h * 0.5f + 4.0f, ui::Color::rgb(0xffffff, 0.08f));
    list.bordered_rect(bar, bar.h * 0.5f, kClear, 1.0f, bar_on ? kWhite : ui::Color::rgb(0xffffff, 0.3f));
    icons::draw(list, icons::Icon::search, bar.x + 44.0f, bar.y + bar.h * 0.5f, 26.0f, ui::Color::rgb(0xaab4ea), 2.2f);
    const float typed_w = ui::text_fit(list, type.regular, query, bar.x + 80.0f, bar.y + bar.h * 0.5f + 10.0f, 28.0f, bar.w - 160.0f, kWhite);

    x += kBarW + kGap;
    for (int i = 0; i < 3; ++i)
    {
        const Chip &c = chips[static_cast<std::size_t>(i)];
        const bool on = i == platform;
        const ui::Rect chip{x, centre_y - kChipH * 0.5f, c.w, kChipH};
        if (on)
            list.rounded_rect(chip, kChipH * 0.5f, kVitrineBlue);
        else
            list.bordered_rect(chip, kChipH * 0.5f, kClear, 1.0f, ui::Color::rgb(0xffffff, 0.3f));
        ui::text(list, type.regular, c.text, chip.x + chip.w * 0.5f, chip.y + 27.0f, 18.0f, kWhite, ui::Align::center);
        x += c.w + kGap;
    }
    return {bar, typed_w};
}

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
        gh_new_visible_valid_ = false; // the source list just changed under the cache
        gh_new_tile_ = std::clamp(gh_new_tile_, 0, std::max(0, static_cast<int>(geode_new_visible().size()) - 1));
    }
    // Vitrine "Genres" grid: always the 12 fixed tiles (kFixedGenres), not derived
    // from the catalogue (Collections, Éditeur and Applications are fixed tiles too;
    // see draw_geode_home).
    gh_genre_tile_ = std::clamp(gh_genre_tile_, 0, 11);
    gh_app_tile_ = std::clamp(gh_app_tile_, 0, 11);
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

std::vector<std::string> DiscoverScreen::geode_pegi_ratings() const
{
    // Explorer's "PEGI" group of the Filtres panel: every PEGI value actually present in
    // the catalogue, low to high — only "PEGI N" is recognised (an ESRB or other board's
    // string, when a game has one instead, isn't a PEGI age and is left out of this filter).
    std::vector<std::string> out;
    if (gh_cat_ != 1 || gh_cat_ >= static_cast<int>(gh_cats_.size()))
        return out;
    const Snapshot &state = ctx_.store.state();
    constexpr const char kPrefix[] = "PEGI ";
    constexpr int kAges[] = {3, 7, 12, 16, 18};
    bool present[5] = {false, false, false, false, false};
    for (const int index : gh_cats_[static_cast<std::size_t>(gh_cat_)].games)
    {
        const std::string &rating = state.games[static_cast<std::size_t>(index)].age_rating;
        if (rating.rfind(kPrefix, 0) != 0)
            continue;
        const int age = std::atoi(rating.c_str() + (sizeof(kPrefix) - 1));
        for (int i = 0; i < 5; ++i)
            if (kAges[i] == age)
                present[i] = true;
    }
    for (int i = 0; i < 5; ++i)
        if (present[i])
            out.push_back("PEGI " + std::to_string(kAges[i]));
    return out;
}

std::vector<int> DiscoverScreen::geode_visible() const
{
    if (gh_cat_ < 0 || gh_cat_ >= static_cast<int>(gh_cats_.size()))
        return {};
    if (gh_cat_ == 4)
    {
        // Search results: the matches, same Tous/PS5/PS4 platform filter as "Voir tout".
        if (gh_search_platform_ == 0)
            return gh_cats_[4].games;
        std::vector<int> out;
        const Snapshot &state = ctx_.store.state();
        for (const int index : gh_cats_[4].games)
        {
            const Game &g = state.games[static_cast<std::size_t>(index)];
            if ((gh_search_platform_ == 2) != (g.platform == "ps4"))
                continue;
            out.push_back(index);
        }
        return out;
    }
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
        if (!gh_pegi_sel_.empty() &&
            std::find(gh_pegi_sel_.begin(), gh_pegi_sel_.end(), g.age_rating) == gh_pegi_sel_.end())
            continue;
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
    const std::vector<std::string> pegi = geode_pegi_ratings();
    for (int i = 0; i < static_cast<int>(pegi.size()); ++i)
    {
        const std::string &rating = pegi[static_cast<std::size_t>(i)];
        const bool on = std::find(gh_pegi_sel_.begin(), gh_pegi_sel_.end(), rating) != gh_pegi_sel_.end();
        out.push_back({4, i, rating, on});
    }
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
    // This list only changes when the user changes a filter or geode_rebuild() replaces
    // gh_new_games_ (which clears gh_new_visible_valid_) — every other call this frame,
    // of which there are several (update and draw both call it), reuses the cached result
    // instead of re-scanning the whole catalogue.
    if (gh_new_visible_valid_ && gh_new_visible_cache_platform_ == gh_new_platform_ &&
        gh_new_visible_cache_genre_ == gh_new_genre_ && gh_new_visible_cache_publisher_ == gh_new_publisher_ &&
        gh_new_visible_cache_collection_ == gh_new_collection_)
        return gh_new_visible_cache_;
    std::vector<int> out;
    const Snapshot &state = ctx_.store.state();
    const int genre_kind = genre_kind_of(gh_new_genre_); // invariant across the loop below
    for (const int index : gh_new_games_)
    {
        const Game &g = state.games[static_cast<std::size_t>(index)];
        if (gh_new_platform_ != 0 && (gh_new_platform_ == 2) != (g.platform == "ps4"))
            continue;
        if (!gh_new_genre_.empty() && genre_kind_of(first_genre(g)) != genre_kind)
            continue;
        if (!gh_new_publisher_.empty() && !has_publisher(g, gh_new_publisher_))
            continue;
        if (!gh_new_collection_.empty() && !has_collection(g.title, gh_new_collection_))
            continue;
        out.push_back(index);
    }
    gh_new_visible_cache_ = out;
    gh_new_visible_valid_ = true;
    gh_new_visible_cache_platform_ = gh_new_platform_;
    gh_new_visible_cache_genre_ = gh_new_genre_;
    gh_new_visible_cache_publisher_ = gh_new_publisher_;
    gh_new_visible_cache_collection_ = gh_new_collection_;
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

// Géode: entering Search from outside the vitrine (Settings' L1) — the same state
// set_cat(4)/open_search() reach internally, done here since that lambda only runs
// inside update_geode's own input handling.
void DiscoverScreen::open_search()
{
    gh_cat_ = 4;
    gh_tile_ = 0;
    gh_row_ = -1;
    gh_filter_row_ = 0;
    gh_filters_ = false;
    gh_ps5_ = true;
    gh_ps4_ = true;
    gh_genre_sel_.clear();
    gh_pegi_sel_.clear();
    gh_sort_ = 0;
    gh_query_.clear();
    geode_search();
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
    // An Applications tile: the one game app_game() found for it, by index — not a
    // list, just the single match recorded at confirm time (gh_app_game_).
    if (gh_screen_ >= 2 && gh_from_app_)
    {
        const auto &games = ctx_.store.state().games;
        if (gh_app_game_ < 0 || gh_app_game_ >= static_cast<int>(games.size()))
            return nullptr;
        return &games[static_cast<std::size_t>(gh_app_game_)];
    }
    // The hero row (gh_row_==-1): the first 8 New Releases games, keyed by its own
    // gh_trend_tile_, never the gh_tile_ that "home" below reads for every other row.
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
    const int trend_n = std::min(kHeroCols, static_cast<int>(ids.size()));
    if (trend_n == 0)
        return nullptr;
    const int trend_focus = std::clamp(gh_trend_tile_, 0, trend_n - 1);
    return &state.games[static_cast<std::size_t>(ids[static_cast<std::size_t>(trend_focus)])];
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
    if (gh_screen_ >= 2 && gh_screen_ != 4 && gh_screen_ != 6 && game == nullptr)
    {
        // The game is gone (the catalogue changed). Home (gh_cat_=0) is the only
        // gh_screen_==0 screen left; land there rather than on whatever category
        // this game's page was opened from. (Screen 6, the Applications tile's own
        // page, has no "game" at all — it's never affected by this.)
        gh_screen_ = 0;
        gh_cat_ = 0;
    }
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
        gh_row_ = -1; // vitrine Home resets to the hero row
        gh_filter_row_ = 0;
        gh_filters_ = false;
        gh_ps5_ = true;
        gh_ps4_ = true;
        gh_genre_sel_.clear();
        gh_pegi_sel_.clear();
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
        // page of 5 static sections (gh_row_: -1 New Releases (hero), 0 Genres,
        // 1 Éditeur, 2 Collections, 3 Applications), each a fixed grid — no
        // horizontal scrolling past its own tiles; "Voir tout" (gh_screen_==5) is the
        // only way to see more (Genres/Éditeur/Collections only — there's no plain,
        // unfiltered "Voir tout" since the old Nouveautés grid was removed). Row -1
        // (overlapping the hero's lower part) indexes its own slice of up to 8 New
        // Releases games through gh_trend_tile_ — the same gh_cats_[0].games
        // geode_game() reads for the home screen; Genres (row 0) indexes the 12
        // fixed kFixedGenres through gh_genre_tile_. Éditeur (row 1) isn't a
        // uniform grid — 3 wide banners over a row of 6 small icons — so it gets its
        // own stepping below instead of the generic kHomeCols one; gh_pub_tile_ is
        // 0-2 for the banners, 3-8 for the icons (offset by 3). Collections (row 2)
        // indexes its 5 fixed tiles through gh_coll_tile_. Applications (row 3)
        // is a uniform grid again, like Genres: 12 fixed kFixedApps through
        // gh_app_tile_. Row -1 drives the hero (background, platform badge) from
        // whichever of its games is focused (see draw_geode_home); Collections now
        // opens "Voir tout" filtered by kFixedCollections too (see the confirm
        // handling below), but confirm still refuses on Éditeur — opening a game
        // from there isn't wired up yet; confirming an Applications tile opens its
        // own simple page (gh_screen_==6, draw_geode_app).
        constexpr int kHomeCols = 6;
        constexpr int kPubBanners = 3, kPubIcons = 6, kPubCount = kPubBanners + kPubIcons;
        const int all_games_count = static_cast<int>(gh_cats_[0].games.size());
        const int trend_count = std::min(kHeroCols, all_games_count);
        constexpr int genres_count = 12;
        constexpr int coll_count = 5;
        constexpr int apps_count = 12;
        // Per-row column width for the row/col arithmetic below: every row uses the
        // shared kHomeCols (6) except the hero row, which is always one single line
        // of up to kHeroCols (8) — never two rows — so it needs its own width or
        // tiles 6-7 would wrongly fall into a "second row" (blocking left/right past
        // tile 5, and letting up/down jump straight to tile 6/7).
        const auto cols_of = [&](int row) { return row == -1 ? kHeroCols : kHomeCols; };
        const auto row_tile = [&]() -> int * {
            if (gh_row_ == -1)
                return &gh_trend_tile_;
            if (gh_row_ == 0)
                return &gh_genre_tile_;
            if (gh_row_ == 1)
                return &gh_pub_tile_;
            if (gh_row_ == 2)
                return &gh_coll_tile_;
            if (gh_row_ == 3)
                return &gh_app_tile_;
            return nullptr;
        };
        const auto row_count = [&]() {
            return gh_row_ == -1 ? trend_count : gh_row_ == 0 ? genres_count : gh_row_ == 1 ? kPubCount : gh_row_ == 2 ? coll_count : gh_row_ == 3 ? apps_count : 0;
        };
        // The column a row-switch (up/down past this section's own top/bottom) should carry
        // over, so the new section is entered under the same column instead of always its
        // first tile — like a single grid would, the way "Voir tout" (kNewColumns) already
        // works. Éditeur's "column" is the icon under each banner (banner i == icon 2i).
        const auto col_of = [&](int row) {
            if (row == 1)
                return gh_pub_tile_ < kPubBanners ? gh_pub_tile_ * 2 : gh_pub_tile_ - kPubBanners;
            if (row == -1)
                return gh_trend_tile_ % kHeroCols;
            if (row == 0)
                return gh_genre_tile_ % kHomeCols;
            if (row == 2)
                return gh_coll_tile_ % kHomeCols;
            if (row == 3)
                return gh_app_tile_ % kHomeCols;
            return 0;
        };
        // from_below: arriving because the player pressed up (so this section's *last* row —
        // closest to where they came from — not its first); Éditeur's "last row" is its icons.
        const auto enter_row = [&](int col, bool from_below) {
            if (gh_row_ == 2)
            {
                gh_pub_tile_ = from_below ? kPubBanners + std::clamp(col, 0, kPubIcons - 1)
                                          : std::clamp(col / 2, 0, kPubBanners - 1);
                return;
            }
            int *tile = row_tile();
            const int count = row_count();
            if (tile == nullptr || count <= 0)
                return;
            const int cols = cols_of(gh_row_);
            const int last_row = (count - 1) / cols;
            *tile = std::min((from_below ? last_row : 0) * cols + col, count - 1);
        };
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else if (up || down)
        {
            bool moved = false;
            if (gh_row_ == 1)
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
                    const int cols = cols_of(gh_row_);
                    const int to = *tile + (down ? cols : -cols);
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
            if (gh_row_ == 1)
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
                    const int cols = cols_of(gh_row_);
                    const int row_lo = (*tile / cols) * cols;
                    const int row_hi = std::min(count, row_lo + cols);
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
            if (gh_row_ == 0 && gh_genre_tile_ >= 0 && gh_genre_tile_ < genres_count)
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
            else if (gh_row_ == 1 && gh_pub_tile_ >= 0 && gh_pub_tile_ < 9 && *kFixedPublishers[gh_pub_tile_].id)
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
            else if (gh_row_ == 3 && gh_app_tile_ >= 0 && gh_app_tile_ < apps_count)
            {
                // An Applications tile: if a catalogue game names this app, open that
                // game's own page so its PKG can be downloaded from there, same as any
                // other game; otherwise fall back to the tile's own simple page.
                const Game *matched = app_game(state, kFixedApps[gh_app_tile_]);
                if (matched != nullptr)
                {
                    gh_app_game_ = static_cast<int>(matched - state.games.data());
                    gh_from_app_ = true;
                    gh_from_home_ = false;
                    gh_from_new_ = false;
                    gh_from_trending_ = false;
                    gh_screen_ = 2;
                    gh_page_row_ = 0;
                    gh_page_scroll_.snap(0.0f);
                    gh_media_tile_ = 0;
                    gh_dlc_tile_ = 0;
                    gh_about_tile_ = -1;
                }
                else
                    gh_screen_ = 6;
                feedback.play(hui::audio::Cue::select);
            }
            else if (gh_row_ == -1 && geode_trending_game() != nullptr)
            {
                // A hero-row card (or the hero itself): its game page — geode_game()
                // reads gh_trend_tile_'s game via gh_from_trending_, not gh_tile_.
                gh_from_home_ = false;
                gh_from_new_ = false;
                gh_from_trending_ = true;
                gh_from_app_ = false;
                gh_screen_ = 2;
                gh_page_row_ = 0;
                gh_page_scroll_.snap(0.0f);
                gh_media_tile_ = 0;
                gh_dlc_tile_ = 0;
                gh_about_tile_ = -1;
                feedback.play(hui::audio::Cue::select);
            }
            else
                refuse(feedback, input);
        }
        else if (back)
            refuse(feedback, input);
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
            if (event == hui::ui::Event::activated)
            {
                if (!gh_cats_[4].games.empty())
                {
                    gh_cat_ = 4;
                    gh_screen_ = 1;
                    gh_tile_ = 0;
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
        // Search results: the search bar above (confirm it to reopen the keyboard
        // and refine the query), the matches below — Up from the grid's first row
        // reaches the bar, Down from the bar reaches the grid.
        const int total = static_cast<int>(geode_visible().size());
        if (prev || next)
            set_cat(gh_cat_ + (next ? 1 : -1));
        else if (gh_filters_) // the bar is focused
        {
            // Left/Right cycle the Tous/PS5/PS4 platform filter beside the bar — same
            // 3-way choice and effect as "Voir tout"'s own (there on L1/R1, free here
            // since those already switch Explorer's own categories on this screen).
            if (left || right)
            {
                if (step_to(gh_search_platform_, gh_search_platform_ + (right ? 1 : -1), 3))
                {
                    gh_tile_ = 0;
                    gh_grid_.snap(0.0f);
                }
            }
            else if (down)
            {
                if (total > 0)
                {
                    gh_filters_ = false;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (up)
                refuse(feedback, input);
            else if (confirm)
                open_search(false);
        }
        else
        {
            if (left)
            {
                if (gh_tile_ % kNewColumns > 0)
                    --gh_tile_, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (right)
            {
                if (gh_tile_ % kNewColumns < kNewColumns - 1 && gh_tile_ + 1 < total)
                    ++gh_tile_, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (up)
            {
                if (gh_tile_ >= kNewColumns)
                    gh_tile_ -= kNewColumns, feedback.play(hui::audio::Cue::focus);
                else
                {
                    gh_filters_ = true;
                    feedback.play(hui::audio::Cue::focus);
                }
            }
            else if (down)
            {
                if (gh_tile_ + kNewColumns < total)
                    gh_tile_ += kNewColumns, feedback.play(hui::audio::Cue::focus);
                else if (gh_tile_ / kNewColumns < (total - 1) / kNewColumns)
                    gh_tile_ = total - 1, feedback.play(hui::audio::Cue::focus);
                else
                    refuse(feedback, input);
            }
            else if (confirm && game != nullptr)
            {
                gh_from_home_ = false;
                gh_from_new_ = false;
                gh_from_trending_ = false;
                gh_from_app_ = false;
                gh_screen_ = 2;
                gh_page_row_ = 0;
                gh_page_scroll_.snap(0.0f);
                gh_media_tile_ = 0;
                gh_dlc_tile_ = 0;
                gh_about_tile_ = -1;
                feedback.play(hui::audio::Cue::select);
            }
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
                else if (row.group == 4)
                {
                    const std::vector<std::string> pegi = geode_pegi_ratings();
                    const std::string &rating = pegi[static_cast<std::size_t>(row.index)];
                    const auto it = std::find(gh_pegi_sel_.begin(), gh_pegi_sel_.end(), rating);
                    if (it != gh_pegi_sel_.end())
                        gh_pegi_sel_.erase(it);
                    else
                        gh_pegi_sel_.push_back(rating);
                }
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
                gh_from_app_ = false;
                gh_screen_ = 2;
                gh_page_row_ = 0;
                gh_page_scroll_.snap(0.0f);
                gh_media_tile_ = 0;
                gh_dlc_tile_ = 0;
                gh_about_tile_ = -1;
                feedback.play(hui::audio::Cue::select);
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
            gh_from_app_ = false;
            gh_screen_ = 2;
            gh_page_row_ = 0;
            gh_page_scroll_.snap(0.0f);
            gh_media_tile_ = 0;
            gh_dlc_tile_ = 0;
            gh_about_tile_ = -1;
            feedback.play(hui::audio::Cue::select);
        }
        else if (back)
        {
            gh_screen_ = 0;
            gh_cat_ = 0;
            // Back to the tile that opened this "Voir tout" — a genre, a publisher or
            // a collection — not all the way back up to the hero row. Every entry
            // into this screen now sets one of the three, so the fallback (Genres)
            // is never actually used.
            gh_row_ = !gh_new_genre_.empty() ? 0 : !gh_new_collection_.empty() ? 2 : !gh_new_publisher_.empty() ? 1 : 0;
            feedback.play(hui::audio::Cue::modal_close);
        }
    }
    else if (focused && gh_screen_ == 6)
    {
        // An Applications tile's own page: just its art, nothing to navigate — Circle
        // is the only thing it does, back to the Applications row it came from.
        if (back)
        {
            gh_screen_ = 0;
            gh_cat_ = 0;
            gh_row_ = 3;
            feedback.play(hui::audio::Cue::modal_close);
        }
    }
    else if (focused && gh_screen_ == 2 && game != nullptr)
    {
        // Vitrine game page ("Jeu (Vitrine)"): header/download (0), the inline media
        // carousel (1), the About rectangle plus its 3 screenshots (or 4, with an update)
        // as a small grid (4), the inline Extensions/DLC grid (3) — each skipped when it
        // has nothing to show (row 4 never is), the same way vitrine Home skips an empty
        // row. Row 2 (a separate "Mise à jour" row) no longer exists: the update sits on
        // the same row as the 3 screenshots now, as their 4th tile (gh_about_tile_ == 3),
        // same size as the others, on the right (owner's request) — so it moves with row 4
        // and needs no row of its own any more. An application's own page (gh_from_app_)
        // only ever shows row 0 (just the Download button) — no info, no scrolling, so
        // none of the other rows apply to it either.
        const Release *media = gh_from_app_ ? nullptr : media_release(*game);
        const int total_shots = media == nullptr ? 0 : std::clamp(media->screenshots, 0, api::kMaxMedia);
        const AboutShotSplit shot_split = about_shot_split(total_shots);
        const int shots = shot_split.carousel_shots; // the carousel's own count (About/features kept out of it)
        const int videos = media == nullptr ? 0 : std::clamp(static_cast<int>(media->videos.size()), 0, api::kMaxMedia);
        const int media_count = shots + videos;
        static const GamePagePacks kEmptyPacks;
        const GamePagePacks &packs = gh_from_app_ ? kEmptyPacks : game_page_packs(state, *game);
        const std::vector<PackRow> &dlc = packs.dlc;
        const int dlc_count = static_cast<int>(dlc.size());
        const bool has_update = !gh_from_app_ && packs.has_update;
        std::vector<int> rows_here{0};
        if (media_count > 0)
            rows_here.push_back(1);
        // The About rectangle + its 3 (or 4, with an update) tiles (row 4): always shown
        // for a full game page (never on gh_from_app_'s own, header-only page), so it is
        // unconditional, the same as row 0.
        if (!gh_from_app_)
            rows_here.push_back(4);
        if (dlc_count > 0)
            rows_here.push_back(3);
        if (up || down)
        {
            // The Extensions grid is several rows tall (kCols in the draw code below);
            // Up/Down first walks it row by row, and only changes gh_page_row_ once at
            // its top or bottom edge, the same way the other rows hand off to it. The
            // About row (4) is the same idea with just two tiers: the rectangle (-1) and
            // its 3 screenshots below it (0-2), or 4 when the update's own tile joins
            // them (0-3, see has_update below).
            bool handled = false;
            if (gh_page_row_ == 4 && gh_about_tile_ == -1 && down)
            {
                gh_about_tile_ = 0;
                feedback.play(hui::audio::Cue::focus);
                handled = true;
            }
            else if (gh_page_row_ == 4 && gh_about_tile_ >= 0 && up)
            {
                // Back up onto the About rectangle itself.
                gh_about_tile_ = -1;
                feedback.play(hui::audio::Cue::focus);
                handled = true;
            }
            else if (gh_page_row_ == 3 && dlc_count > 0)
            {
                // The "Tout installer" card is now just the grid's own first tile (index
                // 0, drawn in its place below) instead of a separate row above it, so the
                // grid itself has dlc_count+1 tiles: Up/Down walk it exactly like the
                // About tiles' row - only falling through to the row above (media or
                // header) at its very top edge.
                constexpr int kDlcCols = 6; // must match the Extensions grid's own column count
                const int tile_count = dlc_count + 1;
                const int total_rows = (tile_count + kDlcCols - 1) / kDlcCols;
                const int cur_row = gh_dlc_tile_ / kDlcCols;
                const int cur_col = gh_dlc_tile_ % kDlcCols;
                if (down && cur_row + 1 < total_rows)
                {
                    gh_dlc_tile_ = std::min(tile_count - 1, (cur_row + 1) * kDlcCols + cur_col);
                    feedback.play(hui::audio::Cue::focus);
                    handled = true;
                }
                else if (up && cur_row > 0)
                {
                    gh_dlc_tile_ = (cur_row - 1) * kDlcCols + cur_col;
                    feedback.play(hui::audio::Cue::focus);
                    handled = true;
                }
            }
            if (!handled)
            {
                int at = 0;
                for (int k = 0; k < static_cast<int>(rows_here.size()); ++k)
                    if (rows_here[static_cast<std::size_t>(k)] == gh_page_row_)
                        at = k;
                int to = at;
                if (step_to(to, at + (down ? 1 : -1), static_cast<int>(rows_here.size())))
                    gh_page_row_ = rows_here[static_cast<std::size_t>(to)];
            }
        }
        else if (gh_page_row_ == 1 && (left || right) && media_count > 0)
        {
            // The selector stays put in the middle; the carousel loops around endlessly
            // instead of refusing at either end.
            gh_media_tile_ = ((gh_media_tile_ + (right ? 1 : -1)) % media_count + media_count) % media_count;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (gh_page_row_ == 4 && gh_about_tile_ == -1 && (left || right))
            refuse(feedback, input); // the About rectangle: nothing beside it to reach
        else if (gh_page_row_ == 4 && (left || right))
            step_to(gh_about_tile_, gh_about_tile_ + (right ? 1 : -1), has_update ? 4 : 3);
        else if (gh_page_row_ == 3 && (left || right))
            step_to(gh_dlc_tile_, gh_dlc_tile_ + (right ? 1 : -1), dlc_count + 1);
        else if (left || right)
            refuse(feedback, input);
        else if (confirm && gh_page_row_ == 0)
        {
            feedback.play(hui::audio::Cue::select);
            // Download just starts: the console runs its own queue. Installed: nothing
            // left for this button to do (an update, if any, is its own tile under row
            // 4, alongside the 3 screenshots — gh_about_tile_ == 3, below).
            const Snapshot &st = ctx_.store.state();
            const CollectionState owned = game_state(*game, st.jobs, st.library_games());
            if (owned.kind == CollectionState::Kind::library && owned.library != nullptr)
                refuse(feedback, input);
            else if (st.paired && !game->releases.empty() && !ctx_.store.action().busy)
            {
                const int di = default_drive(st.drives, st.system.preferred_storage);
                ctx_.store.download(game->releases.front().id, di >= 0 ? st.drives[static_cast<std::size_t>(di)].id : std::string());
                intent.toast = tr("Download requested from the console.");
            }
        }
        else if (confirm && gh_page_row_ == 1 && media_count > 0)
        {
            // The focused thumbnail — screenshots first, then videos — opens straight into
            // the existing popup viewer (gh_screen_==3), skipping its old list screen.
            const bool is_video = gh_media_tile_ >= shots;
            gh_tab_ = is_video ? 2 : 1;
            gh_item_ = is_video ? gh_media_tile_ - shots : gh_media_tile_;
            gh_screen_ = 3;
            gh_view_ = true;
            gh_full_ = false;
            gh_media_from_page_ = true;
            feedback.play(hui::audio::Cue::modal_open);
        }
        else if (confirm && gh_page_row_ == 4 && gh_about_tile_ == -1)
            refuse(feedback, input); // the rectangle already shows the full résumé itself
        else if (confirm && gh_page_row_ == 4 && has_update && gh_about_tile_ == 3)
        {
            // The update's own tile, alongside the 3 screenshots. A newer PKG on the NAS
            // itself (common on PS4 titles, off PSN) comes first: it is just another
            // release of this same game, started exactly like the ordinary Download
            // button; otherwise the console's own Updates queue.
            feedback.play(hui::audio::Cue::select);
            const Snapshot &st = ctx_.store.state();
            const CollectionState owned = game_state(*game, st.jobs, st.library_games());
            const std::vector<PackRow> update_packs = pack_list(st, *game, "UPDATES");
            const auto nas_pkg = std::find_if(update_packs.begin(), update_packs.end(),
                                              [](const PackRow &r) { return !r.id.empty(); });
            const GameUpdateItem *update_item = nas_pkg != update_packs.end() || owned.library == nullptr
                ? nullptr
                : find_game_update(st.game_update_status, owned.library->title_id);
            if (nas_pkg != update_packs.end())
            {
                if (st.paired && !ctx_.store.action().busy)
                {
                    const int di = default_drive(st.drives, st.system.preferred_storage);
                    ctx_.store.download(nas_pkg->id, di >= 0 ? st.drives[static_cast<std::size_t>(di)].id : std::string());
                    intent.toast = tr("Update requested from the console.");
                }
            }
            else if (update_item == nullptr)
                refuse(feedback, input);
            else if (update_item->blocked)
            {
                // Its newest patch needs a newer firmware: picking the version happens
                // in the console's browser, from the dedicated Updates screen.
                intent.kind = Intent::Kind::open_updates;
                intent.tab = 1;
            }
            else if (!ctx_.store.setting_result().busy)
            {
                // Another update already has the line: this one waits its turn, same
                // as pressing Confirm on it from the Updates screen would.
                const GameUpdateStatus &gu = st.game_update_status;
                const bool other_active = (gu.job.present && gu.job.active && gu.job.title_id != update_item->title_id) ||
                                           (gu.dlc_job.present && gu.dlc_job.active);
                ctx_.store.game_update_job(other_active ? "queue" : "download", update_item->title_id);
                intent.toast = tr("Update requested from the console.");
            }
        }
        else if (confirm && gh_page_row_ == 4 && gh_about_tile_ >= 0 && gh_about_tile_ < 3 && total_shots > 0)
        {
            // One of the 3 screenshots below it (its own index, past the carousel's own
            // share, wrapped the same way the draw does — see about_shot_split): the same
            // popup viewer as the carousel. Its 4th tile (gh_about_tile_ == 3, when there's
            // an update) is handled above instead — it's never a screenshot.
            gh_tab_ = 1;
            gh_item_ = (shot_split.about_base + 1 + gh_about_tile_) % total_shots;
            gh_screen_ = 3;
            gh_view_ = true;
            gh_full_ = false;
            gh_media_from_page_ = true;
            feedback.play(hui::audio::Cue::modal_open);
        }
        else if (confirm && gh_page_row_ == 4 && gh_about_tile_ >= 0)
            refuse(feedback, input); // no screenshots at all: nothing behind this slot
        else if (confirm && gh_page_row_ == 3 && dlc_count > 0 && gh_dlc_tile_ == 0)
        {
            // "Tout installer", the grid's own first tile now: queue every Extensions
            // card not already downloading or queued on that drive, same bulk logic as
            // the older panel's "all" button.
            const Snapshot &st = ctx_.store.state();
            if (!st.paired || ctx_.store.action().busy)
                refuse(feedback, input);
            else
            {
                const int di = default_drive(st.drives, st.system.preferred_storage);
                const std::string drive_id = di >= 0 ? st.drives[static_cast<std::size_t>(di)].id : std::string();
                int queued = 0;
                for (const PackRow &row : dlc)
                {
                    if (row.id.empty())
                        continue;
                    bool taken = false;
                    for (const auto &job : st.jobs)
                        if (job.release_id == row.id && job.storage_id == drive_id && job.status != "error" && job.status != "cancelled")
                            taken = true;
                    if (taken)
                        continue;
                    ctx_.store.download(row.id, drive_id);
                    ++queued;
                }
                feedback.play(hui::audio::Cue::select);
                intent.toast = queued > 0 ? tr("Download requested from the console.") : tr("Already downloading or installed.");
            }
        }
        else if (confirm && gh_page_row_ == 3 && dlc_count > 0 && gh_dlc_tile_ >= 1)
        {
            // The focused Extensions card starts that one DLC's download directly, same
            // as the old list's per-row confirm. Tile 0 is "Tout installer" (above);
            // every tile from 1 on is dlc[tile - 1].
            const Snapshot &st = ctx_.store.state();
            const PackRow &row = dlc[static_cast<std::size_t>(std::clamp(gh_dlc_tile_ - 1, 0, dlc_count - 1))];
            if (!st.paired || ctx_.store.action().busy || row.id.empty())
                refuse(feedback, input);
            else
            {
                const int di = default_drive(st.drives, st.system.preferred_storage);
                ctx_.store.download(row.id, di >= 0 ? st.drives[static_cast<std::size_t>(di)].id : std::string());
                feedback.play(hui::audio::Cue::select);
                intent.toast = tr("Download requested from the console.");
            }
        }
        else if (back)
        {
            gh_screen_ = (gh_from_home_ || gh_from_trending_ || gh_from_app_) ? 0 : gh_from_new_ ? 5 : 1;
            gh_bar_ = false;
            feedback.play(hui::audio::Cue::modal_close);
        }
        else if (input.is_pressed(Action::north))
            favourite();
    }
    else if (focused && gh_screen_ == 3 && game != nullptr)
    {
        // The only door into this screen is the vitrine game page's inline media
        // carousel (gh_media_from_page_, always true here) — there's no more separate
        // Screenshots/Videos/DLC/Updates list screen behind it, so the viewer (gh_view_)
        // is always open too. Left/Right browse the same screenshots-then-videos strip
        // the page shows; Circle returns straight to the page with that item focused.
        const Release *media = media_release(*game);
        const int shots = media == nullptr ? 0 : std::clamp(media->screenshots, 0, api::kMaxMedia);
        const int videos = media == nullptr ? 0 : std::clamp(static_cast<int>(media->videos.size()), 0, api::kMaxMedia);
        const int count = gh_tab_ == 2 ? videos : shots;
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
        if (back)
        {
            if (gh_full_)
                gh_full_ = false;
            else
            {
                gh_media_tile_ = gh_tab_ == 2 ? shots + gh_item_ : gh_item_;
                gh_screen_ = 2;
                gh_view_ = false;
                gh_media_from_page_ = false;
            }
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
    if (focused && game == nullptr && gh_screen_ >= 2 && gh_screen_ != 4 && gh_screen_ != 6)
    {
        gh_screen_ = 0;
        gh_cat_ = 0;
    }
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
    // Row -1 (the New Releases hero row) shows the hero at rest, no scroll; rows 0-4
    // scroll so their own label lands at kVitrineHomeRowPinY, near the top.
    gh_vscroll_.target = gh_cat_ != 0 || gh_row_ < 0 ? 0.0f : kVitrineHomeRowY[std::clamp(gh_row_, 0, 3)] - kVitrineHomeRowPinY;
    gh_vscroll_.update(dt, 10.0f);
    // Vitrine game page: same scroll-to-the-focused-row scheme, its own rows — header
    // (0), media carousel (1), Extensions (3). Row 2 (the update) no longer has its own
    // row: the update is now just a 4th tile alongside row 4's 3 screenshots (see
    // rows_here below), so row 2 is never reached any more and its own slot in the
    // array below is unused.
    {
        // Rows' own y: each row's target pins its own TITLE to the top (kGamePageRowPinY
        // below) — row 1 must use "Captures"'s own y (1160), not the carousel's (1225.33):
        // pinning the carousel instead left the title 17.33px above the pinned position,
        // clipped off the top of the screen.
        // "Captures" (row 1) is pushed 60px further down than the mockup's own conversion:
        // with the fanart now a full 1920x1080 (not the mockup's shorter crop), its
        // un-padded target used to leave a thin strip of the hero's own fade still inside
        // the screen, right above its title. Everything from "À propos" on is separately
        // pushed 40px further down than ITS OWN mockup conversion, at the owner's request —
        // purely a spacing choice, not tied to the fade: every absolute y in that part of
        // the page below carries the same +40 (title, rectangle, specs), so none of their
        // relative spacing changes.
        // Row 4 (the About rectangle plus its 3 or 4 tiles) isn't in this array — its own
        // target depends on which of its tiers is focused, so it's computed separately
        // below, as row 3 is.
        constexpr float kGamePageRowY[4] = {0.0f, 1160.0f, 1644.66f, 2409.33f};
        // These two must match the actual drawn positions below (about_y and kFeatY) —
        // same convention as kGamePageRowY for the other rows. They'd drifted 40px above
        // those, so the title only ever pinned 8px from the top (kGamePageRowPinY minus
        // that drift) instead of the full 48, leaving it cut off at the top of the screen.
        constexpr float kAboutRowY = 1604.66f, kAboutShotsRowY = 2100.66f;
        // Must match the drawn ext_y below (same convention again): row3's own target used
        // to skip the "- kGamePageRowPinY" every other row applies and jump straight to
        // kGamePageBaseMaxScroll instead, which happened to sit only 8px above this title's
        // own drawn y (2393.99) - 40px short of the full pin, so it was cut off at the top
        // the same way the About title once was.
        constexpr float kExtensionsRowY = 2393.99f;
        constexpr float kGamePageRowPinY = 48.0f, kGamePageBaseMaxScroll = 2385.99f, kDlcRowStep = 411.0f;
        constexpr int kDlcCols = 6;
        // The base max assumes one Extensions row (the common case); a catalogue with
        // more DLC gets extra scroll room so its later rows aren't left off-screen. The
        // grid itself has one tile more than the DLC count ("Tout installer" is now its
        // own first tile, not a separate row above it).
        int dlc_rows = 0;
        if (game != nullptr)
        {
            const int dlc_count = static_cast<int>(game_page_packs(state, *game).dlc.size());
            dlc_rows = dlc_count > 0 ? (dlc_count + 1 + kDlcCols - 1) / kDlcCols : 0;
        }
        const float kGamePageMaxScroll = kGamePageBaseMaxScroll + static_cast<float>(std::max(0, dlc_rows - 1)) * kDlcRowStep;
        const int row_idx = std::clamp(gh_page_row_, 0, 2);
        // Row 3 (Extensions) scrolls with the grid row actually focused - its first row
        // pins the "Extensions" title the same way every other row pins its own (title's
        // own y minus kGamePageRowPinY); each row further down adds one step, up to the
        // full max, so the later rows stay reachable without hiding the earlier ones.
        const int dlc_focus_row = gh_dlc_tile_ / kDlcCols;
        const float row3_target = std::clamp(kExtensionsRowY - kGamePageRowPinY + static_cast<float>(dlc_focus_row) * kDlcRowStep,
                                             0.0f, kGamePageMaxScroll);
        // Row 4: the rectangle's own top, or the screenshots' own top once focus has
        // moved down onto one of them.
        const float row4_target = std::clamp((gh_about_tile_ < 0 ? kAboutRowY : kAboutShotsRowY) - kGamePageRowPinY,
                                             0.0f, kGamePageMaxScroll);
        gh_page_scroll_.target = (gh_screen_ != 2 && gh_screen_ != 3 && gh_screen_ != 7) ? 0.0f
            : (gh_page_row_ == 3 ? row3_target
               : gh_page_row_ == 4 ? row4_target
                                   : std::clamp(kGamePageRowY[row_idx] - kGamePageRowPinY, 0.0f, kGamePageMaxScroll));
        gh_page_scroll_.update(dt, 10.0f);
    }
    // Explorer's grid is kColumns (5) wide, Search's is kNewColumns (6) wide — using
    // the wrong one here made the grid scroll a row early/late as focus crossed columns.
    gh_grid_.target = static_cast<float>(gh_tile_ / (gh_cat_ == 4 ? kNewColumns : kColumns));
    gh_grid_.update(dt, 12.0f);
    // "Voir tout" (gh_screen_==5): its own grid, its own scroll.
    if (gh_screen_ == 5)
        gh_new_tile_ = std::clamp(gh_new_tile_, 0, std::max(0, static_cast<int>(geode_new_visible().size()) - 1));
    gh_new_grid_.target = static_cast<float>(gh_new_tile_ / kNewColumns);
    gh_new_grid_.update(dt, 12.0f);
    gh_shift_.target = 0.0f;
    gh_shift_.update(dt, 12.0f);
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

void DiscoverScreen::draw_geode_home(Frame &frame, hui::gfx::DrawList &list, const ui::Type &type) const
{
    // Vitrine: the whole Home screen, edge to edge — no PlayStation top line, no
    // bottom category tile bar. Ported from the Figma mockup (Accueil-Vitrine):
    // a 900px hero (top tabs, game logo — no L1/R1 marks or platform/Télécharger
    // cluster, masked in the mockup), a New Releases row overlapping its lower
    // part, then 4 static sections, no horizontal scrolling in any of them
    // (kVitrineHomeRowY): Genres (every real genre), Éditeur, Collections (neither
    // wired to real data yet — the user will supply their own art for those
    // later), then Applications.
    // The whole page scrolls vertically between the four (gh_row_/gh_vscroll_).
    const Snapshot &state = ctx_.store.state();
    const std::vector<int> &ids = gh_cats_[0].games;
    const int n = static_cast<int>(ids.size());
    if (n == 0)
        return;
    // The hero row: the first up to 8 New Releases games (gh_cats_[0].games) — this
    // is the *only* thing that drives the hero (background, platform badge) —
    // whichever of these is focused (gh_trend_tile_), never Genres/Éditeur/etc.
    const int trend_n = std::min(kHeroCols, n);
    const int trend_focus = std::clamp(gh_trend_tile_, 0, trend_n - 1);
    const Game &g = state.games[static_cast<std::size_t>(ids[static_cast<std::size_t>(trend_focus)])];
    const float shift = gh_vscroll_.value;

    // Every section below the hero shares this left/right margin and the mockup's
    // uniform 74.6667px section-to-section gap (baked into kVitrineHomeRowY above).
    constexpr float kLeft = kVitrineMargin;
    constexpr int kCols = 6;
    // Every grid on this screen except the hero row shares the mockup's 170px
    // column (×4/3 = 226.667) and 30px gap (×4/3 = 40), filling the same 1560px
    // content width.
    constexpr float kGridTile = 226.667f, kGridGap = 40.0f, kGridStep = kGridTile + kGridGap;
    // The hero row's own, smaller column (mockup: 120px, ×4/3 = 160), same kGridGap:
    // 8×160+7×40=1560, the same content width as every other grid.
    constexpr float kHeroStep = kHeroTile + kGridGap;
    // Offset from a section's own label to its first row (mockup: 61px, ×4/3 = 81.333).
    constexpr float kRowOffset = 81.333f;

    // ---- Hero : 1920x900 (mockup: 1440x675, ×4/3), bord à bord ----
    constexpr float kHeroH = 900.0f;
    const hui::gfx::Rect hero{0.0f, 0.0f - shift, 1920.0f, kHeroH};
    // The focused game's fanart: no dedicated wide art per game yet, so its ordinary
    // hero/screenshot/cover art stands in (the mockup reuses the cover the same way).
    const Artwork *hero_art = ctx_.art.get(g.id, api::ArtKind::hero);
    if (hero_art == nullptr || hero_art->width <= 0)
        hero_art = ctx_.art.get(g.id, api::ArtKind::shot1);
    if (hero_art == nullptr || hero_art->width <= 0)
        hero_art = ctx_.art.get(g.id, api::ArtKind::cover);
    if (hero_art != nullptr && hero_art->width > 0 && hero_art->height > 0)
    {
        // The owner's own fanart, at the screen's full width and its own ratio — not
        // centre-cropped into the 900px hero band: scaled to 1920 wide and left at its
        // natural height, even when that runs taller than the hero (or the screen) and
        // the rest of the page draws on over its lower part.
        const float img_h = 1920.0f * static_cast<float>(hero_art->height) / static_cast<float>(hero_art->width);
        const hui::gfx::Rect img_rect{0.0f, 0.0f - shift, 1920.0f, img_h};
        list.image(hero_art->texture, img_rect, hui::gfx::kFullUv, kWhite, 0.0f);
    }
    else
        list.rounded_rect(hero, 0.0f, ui::Color::rgb(0x2a2f5a));
    // A dark gradient over the lower part of the hero, fading all the way to deep black
    // (the glow theme's own darkest tone, or flat kVitrineBg() with the glow off — see
    // kVitrineFadeColor()) by the bottom of the first screen (1080px, not just the
    // hero's own 900px) — the fanart itself can run taller than the hero box now (it's
    // no longer cropped to it), so stopping the fade at 900 left a lit band of raw
    // image between it and the shared bottom hint-bar fade further down. The start
    // point (35% into the hero) is unchanged; only how far down it reaches is.
    constexpr float kFadeBottom = 1080.0f;
    const ui::Color fade_color = kVitrineFadeColor();
    list.gradient_rect({hero.x, hero.y + hero.h * 0.35f, hero.w, kFadeBottom - hero.h * 0.35f}, 0.0f,
                        fade_color.with_alpha(0.0f), fade_color);
    // A solid cap well past the gradient's own end: a gradient's last row can land a
    // fraction short of full opacity, letting a hairline of the hero image show through
    // as a stray coloured (or white) seam right where the fade meets the page below.
    list.rounded_rect({hero.x, hero.y + kFadeBottom - 2.0f, hero.w, 60.0f}, 0.0f, fade_color);

    // Découvrir / Explorer / Rechercher — same tabs as Explorer, Découvrir underlined here.
    // Same kVitrineMargin as Explorer/Recherche below, so the tabs line up with
    // the grids' own left edge, at the same spot on every screen, and every
    // vitrine screen alike gets its own frosted-glass pill behind this menu.
    draw_geode_menu(frame, type, hero.x + kVitrineMargin, hero.y + 48.0f + 18.0f, 0);

    // ---- New Releases (hero row): overlapping the hero's lower part (mockup: frame
    // @135,567, ×4/3 = @180,756), 8 small covers with a platform badge only — no
    // title or publisher text under the cover (mockup keeps those off this row) ----
    {
        const float label_y = hero.y + 756.0f;
        // Same 30px as every other Home section title (Genres/Éditeur/Collections).
        ui::text(list, type.semibold, tr("New Releases"), hero.x + kLeft, label_y + kTitleBaselineY, 30.0f, kWhite);
        // Top kept where it was (not re-centred for the smaller tiles): leaves more
        // clearance below the row, before Genres, than centring would.
        const float cards_y = label_y + kRowOffset;
        for (int i = 0; i < trend_n; ++i)
        {
            const Game &tg = state.games[static_cast<std::size_t>(ids[static_cast<std::size_t>(i)])];
            const bool on = gh_row_ == -1 && i == gh_trend_tile_ && gh_focused_;
            // Same lift as "Voir tout": the focused cover sits a little higher than
            // the resting ones.
            const float x = hero.x + kLeft + static_cast<float>(i) * kHeroStep;
            const float top = on ? cards_y : cards_y + 14.0f;
            const ui::Rect tile{x, top, kHeroTile, kHeroTile};
            cn::Still still;
            still.game = &tg;
            still.cover = true;
            still.radius = 14.0f; // same corners as Genres
            cn::draw_tile(ctx_, list, still, tile);
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 15.0f, kClear, 4.0f, kWhite);
            draw_platform_badge(list, type, ctx_.vitrine, tg.platform, x + 9.333f, tile.y + 9.333f);
        }
    }

    // ---- Genres: always the 12 fixed tiles, image only — the art already carries
    // its own title, so nothing is drawn over it, and no tile is ever repeated.
    {
        const float label_y = kVitrineHomeRowY[0] - shift;
        // 22.5px in the mockup (×4/3 = 30), bigger than New Releases/Applications' 18px.
        ui::text(list, type.semibold, tr("Genres"), kLeft, label_y + kTitleBaselineY, 30.0f, kWhite);
        // Row-to-row gap: 192px in the mockup (×4/3 = 256).
        for (int i = 0; i < 12; ++i)
        {
            const VitrineImage &img = ctx_.vitrine.*kFixedGenres[static_cast<std::size_t>(i)].image;
            const float x = kLeft + static_cast<float>(i % kCols) * kGridStep;
            const float y = label_y + kRowOffset + static_cast<float>(i / kCols) * 256.0f;
            const bool on = gh_row_ == 0 && i == gh_genre_tile_ && gh_focused_;
            // Same lift as "Voir tout": the focused tile sits a little higher than
            // the resting ones.
            const ui::Rect tile{x, on ? y : y + 14.0f, kGridTile, kGridTile};
            ui::art_shadow(list, tile, 14.0f);
            if (img.valid())
                ui::image_cover(list, img.texture, img.width, img.height, tile, kWhite, 14.0f);
            else
                list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x2a2f5a));
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
    }

    // ---- Éditeur: 3 wide banners over a row of 6 small icons (gh_row_==1) ----
    {
        const float label_y = kVitrineHomeRowY[1] - shift;
        // 22.5px in the mockup (×4/3 = 30), bigger than New Releases/Applications' 18px.
        ui::text(list, type.semibold, tr("Publisher"), kLeft, label_y + kTitleBaselineY, 30.0f, kWhite);
        const VitrineImage *banners[3] = {&ctx_.vitrine.playstation_studios, &ctx_.vitrine.capcom, &ctx_.vitrine.ubisoft};
        // 370x200 banners, 30px gap (×4/3 = 493.333x266.667, 40px gap).
        constexpr float kBannerW = 493.333f, kBannerH = 266.667f, kBannerStep = kBannerW + 40.0f;
        for (int i = 0; i < 3; ++i)
        {
            const float x = kLeft + static_cast<float>(i) * kBannerStep;
            const bool on = gh_row_ == 1 && i == gh_pub_tile_ && gh_focused_;
            // Same lift as "Voir tout": the focused banner sits a little higher
            // than the resting ones.
            const ui::Rect tile{x, on ? label_y + kRowOffset : label_y + kRowOffset + 14.0f, kBannerW, kBannerH};
            ui::art_shadow(list, tile, 14.0f);
            list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x2a2f5a));
            if (!banners[i]->valid())
                continue;
            ui::image_cover(list, banners[i]->texture, banners[i]->width, banners[i]->height, tile, kWhite, 14.0f);
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
        // A plain row of 6, images only, no titles — the user will pick the art later.
        // Icon row offset from label: 283px in the mockup (×4/3 = 377.333).
        const float row_y = label_y + 377.333f;
        for (int i = 0; i < 6; ++i)
        {
            const float x = kLeft + static_cast<float>(i) * kGridStep;
            const bool on = gh_row_ == 1 && i + 3 == gh_pub_tile_ && gh_focused_;
            // Same lift as "Voir tout": the focused icon sits a little higher than
            // the resting ones.
            const ui::Rect tile{x, on ? row_y : row_y + 14.0f, kGridTile, kGridTile};
            ui::art_shadow(list, tile, 14.0f);
            const VitrineImage &img = ctx_.vitrine.row[i];
            if (img.valid())
                ui::image_cover(list, img.texture, img.width, img.height, tile, kWhite, 14.0f);
            else
                list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x3a3f7a));
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
    }

    // ---- Collections (kFixedCollections): one row, first tile wide (gh_row_==2) ----
    {
        const float label_y = kVitrineHomeRowY[2] - shift;
        // Each card's art already carries its own name (Open World, LEGO, ...), so there's no
        // separate text to draw here.
        const VitrineImage *tiles[5] = {&ctx_.vitrine.nfs, &ctx_.vitrine.lego, &ctx_.vitrine.call_of_duty,
                                        &ctx_.vitrine.assassins_creed, &ctx_.vitrine.resident_evil};
        // 22.5px in the mockup (×4/3 = 30), bigger than New Releases/Applications' 18px.
        ui::text(list, type.semibold, tr("Collections"), kLeft, label_y + kTitleBaselineY, 30.0f, kWhite);
        // First tile 370x170 (×4/3 = 493.333x226.667), the other 4 at the usual 226.667 square.
        constexpr float kWideW = 493.333f;
        for (int i = 0; i < 5; ++i)
        {
            const float w = i == 0 ? kWideW : kGridTile;
            const float x = i == 0 ? kLeft : kLeft + kWideW + kGridGap + static_cast<float>(i - 1) * kGridStep;
            const bool on = gh_row_ == 2 && i == gh_coll_tile_ && gh_focused_;
            // Same lift as "Voir tout": the focused tile sits a little higher than
            // the resting ones.
            const ui::Rect tile{x, on ? label_y + kRowOffset : label_y + kRowOffset + 14.0f, w, kGridTile};
            ui::art_shadow(list, tile, 14.0f);
            if (tiles[i]->valid())
                ui::image_cover(list, tiles[i]->texture, tiles[i]->width, tiles[i]->height, tile, kWhite, 14.0f);
            else
                list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x2a2f5a));
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
    }

    // ---- Applications: 12 fixed tiles, image only, 2 rows of 6 — the art is its
    // own 266x227 shape in the mockup (170x145, ×4/3 = 226.667x193.333), not
    // square like Genres/Collections.
    {
        const float label_y = kVitrineHomeRowY[3] - shift;
        // Same 30px as every other Home section title (Genres/Éditeur/Collections).
        ui::text(list, type.semibold, tr("Applications"), kLeft, label_y + kTitleBaselineY, 30.0f, kWhite);
        constexpr float kAppH = 193.333f;
        // Row step: 175px between row tops in the mockup (×4/3 = 233.333).
        for (int i = 0; i < 12; ++i)
        {
            const VitrineImage &img = ctx_.vitrine.*kFixedApps[static_cast<std::size_t>(i)].image;
            const float x = kLeft + static_cast<float>(i % kCols) * kGridStep;
            const float y = label_y + kRowOffset + static_cast<float>(i / kCols) * 233.333f;
            const bool on = gh_row_ == 3 && i == gh_app_tile_ && gh_focused_;
            // Same lift as "Voir tout": the focused tile sits a little higher than
            // the resting ones.
            const ui::Rect tile{x, on ? y : y + 14.0f, kGridTile, kAppH};
            ui::art_shadow(list, tile, 14.0f);
            if (img.valid())
                ui::image_cover(list, img.texture, img.width, img.height, tile, kWhite, 14.0f);
            else
                list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x2a2f5a));
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
        }
    }
}

void DiscoverScreen::draw_geode_new(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    const Snapshot &state = ctx_.store.state();

    icons::draw(list, icons::Icon::back, 146.0f, 92.0f, 26.0f, ui::Color::rgb(0xaab4ea), 2.4f);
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
    // Same 30px/semibold and left margin as the New Releases title on Home — this
    // screen is that same grid alone, filling the screen (kTitleBaselineY: 48 is this
    // screen's own header top, with no hero/row above it to carry over).
    ui::text(list, type.semibold, title, kVitrineMargin, 48.0f + kTitleBaselineY, 30.0f, kWhite);

    // The platform filter: Tous / PS5 / PS4, cycled by L1/R1 like Explorer's categories —
    // right-aligned flush with the grid's own right edge (kVitrineMargin on both sides).
    float cx = 1920.0f - kVitrineMargin;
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
    // This screen is the New Releases grid alone, full screen: same 226.667px covers,
    // 40px gap, 6 per row, same kVitrineMargin on both sides (6*226.667+5*40 = 1560,
    // 1920-2*180 = 1560), same row pitch, and the same title/publisher text below as
    // Home's own New Releases row (kGridTile/kGridGap/kRowOffset's row-to-row step).
    constexpr float kTile = 226.667f, kStep = kTile + 40.0f, kRowStep = 325.333f;
    for (int i = 0; i < static_cast<int>(visible.size()); ++i)
    {
        const int row = i / kNewColumns;
        const float y = 48.0f + 81.333f + (static_cast<float>(row) - gh_new_grid_.value) * kRowStep;
        if (y < 90.0f || y > 1080.0f)
            continue;
        const bool on = i == gh_new_tile_ && gh_focused_;
        const float x = kVitrineMargin + static_cast<float>(i % kNewColumns) * kStep;
        const Game &g = state.games[static_cast<std::size_t>(visible[static_cast<std::size_t>(i)])];
        const float top = on ? y : y + 14.0f;
        cn::Still still;
        still.game = &g;
        still.cover = true;
        still.radius = 14.0f; // same corners as Genres
        const ui::Rect tile{x, top, kTile, kTile};
        cn::draw_tile(ctx_, list, still, tile);
        if (on)
            list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite); // same ring as Genres
        draw_platform_badge(list, type, ctx_.vitrine, g.platform, x + 9.333f, top + 9.333f);
        ui::text_fit(list, type.regular, g.title, x + 8.0f, top + kTile + 13.333f + 16.0f, 16.0f, kTile - 16.0f, kWhite);
        ui::text_fit(list, type.regular, g.publisher, x + 8.0f, top + kTile + 13.333f + 33.333f, 13.333f, kTile - 16.0f, ui::Color::rgb(0xffffff, 0.6f));
    }
    if (visible.empty())
        ui::text(list, type.regular, tr("Nothing here yet"), kVitrineMargin, 260.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));
}

void DiscoverScreen::draw_geode_search(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    // The same Découvrir/Explorer/Rechercher tabs as every other vitrine screen,
    // Rechercher underlined; the search bar below already leaves room for them.
    draw_geode_menu(frame, type, kVitrineMargin, 48.0f + 18.0f, 2);
    // Half-width search bar + the Tous/PS5/PS4 platform chips, centred as one row.
    // The chips only reflect the filter here (every input on this screen goes to
    // the on-screen keyboard below) — Left/Right cycle them for real once "Rechercher"
    // is confirmed and the results grid (with its own bar) takes over.
    const GeodeSearchRow row = draw_geode_search_row(list, type, gh_query_, gh_search_platform_, false);
    const float tx = row.bar.x + 80.0f;
    list.rounded_rect({tx + row.typed_w + 3.0f, row.bar.y + 14.0f, 2.0f, 36.0f}, 0.0f, kWhite);
    hui::ui::Canvas canvas{list, ctx_.fonts, frame.glass_texture, ctx_.clock};
    gh_kb_.draw(canvas);
}

void DiscoverScreen::draw_geode_app(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const ui::Type &type = ctx_.type;
    // An Applications tile's own page: these aren't real games or console apps, so
    // there's nothing to show but the tile's own bundled art — contained, not
    // cropped, since it's a whole designed page (hero + logo band) rather than a
    // photo to fill a frame with.
    icons::draw(list, icons::Icon::back, 116.0f, 92.0f, 26.0f, ui::Color::rgb(0xaab4ea), 2.4f);
    const int index = std::clamp(gh_app_tile_, 0, 11);
    ui::text(list, type.semibold, kFixedApps[static_cast<std::size_t>(index)].label, 150.0f, 102.0f, 40.0f, kWhite);
    const VitrineImage &img = ctx_.vitrine.*kFixedApps[static_cast<std::size_t>(index)].image;
    if (img.valid())
    {
        constexpr float kAvailH = 900.0f;
        const float scale = kAvailH / static_cast<float>(img.height);
        const float w = static_cast<float>(img.width) * scale;
        const ui::Rect box{(1920.0f - w) * 0.5f, 160.0f, w, kAvailH};
        ui::image_cover(list, img.texture, img.width, img.height, box, kWhite, 16.0f);
    }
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
    const bool vitrine_screen = (home && gh_cat_ == 0) || gh_screen_ == 1 || gh_screen_ == 2 || gh_screen_ == 3 || gh_screen_ == 4 || gh_screen_ == 5 || gh_screen_ == 6;

    // ---- the sky, and the game's background faint behind a game's pages ----
    if (vitrine_screen)
    {
        // Settings > Appearance > Background: App::draw_backdrop_look() already set
        // frame.backdrop to the chosen preset (flat, gradient or animated) before this
        // screen drew, or to the ambient glow effect with its own colour theme — either
        // way the engine paints it behind frame.scene, at full strength: nothing is
        // drawn over it here, no tinted fade at the top either.
        if (look::prefs().geode_glow)
        {
            hui::gfx::apply_rays_theme(frame.backdrop, static_cast<hui::gfx::RaysTheme>(look::prefs().geode_glow_theme));
            frame.backdrop.time = ctx_.clock;
        }
    }
    if (game != nullptr && !vitrine_screen)
    {
        const Artwork *art = ctx_.art.get(game->id, api::ArtKind::hero);
        if (art != nullptr && art->width > 0 && art->height > 0)
            ui::image_cover(list, art->texture, art->width, art->height, {0.0f, 0.0f, 1920.0f, 1080.0f}, ui::Color::rgb(0xffffff, gh_screen_ == 1 ? 0.0f : 0.13f), 0.0f);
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
    if (gh_screen_ == 6)
    {
        draw_geode_app(frame);
        return;
    }
    // ---- home ---- (gh_screen_==0 is Home alone now: L1/R1 jump straight into a
    // category's own screen, so there's no other gh_cat_ left to draw here)
    if (home)
        draw_geode_home(frame, list, type);

    // ---- Search results (gh_cat_==4): the same search bar as the keyboard screen,
    // now just a button — confirm it to reopen the keyboard and refine the query —
    // with the matches in a full-width grid below it. ----
    if (gh_screen_ == 1 && gh_cat_ == 4)
    {
        draw_geode_menu(frame, type, kVitrineMargin, 48.0f + 18.0f, 2);
        const bool bar_on = gh_filters_ && gh_focused_;
        // Half-width search bar + the Tous/PS5/PS4 platform chips, centred as one
        // row, same style for all 4: Left/Right cycle the chips while the bar/row
        // is focused (gh_filters_), filtering geode_visible() the same way "Voir
        // tout"'s own chips filter its grid.
        draw_geode_search_row(list, type, gh_query_, gh_search_platform_, bar_on);

        // Same 226.667px covers, 40px gap and 6-per-row layout as Home's New Releases /
        // "Voir tout" grid: same tile size, spacing, kVitrineMargin on both sides, and
        // title/publisher text/badge styling as every other vitrine grid.
        constexpr float kTile = 226.667f, kStep = kTile + 40.0f, kRowStep = 325.333f;
        // The grid's own top sits at y=250 (below). The clip's top is 12px above
        // that — the same margin Explorer uses above its own grid's y=140 — so a
        // resting first-row tile's focus ring isn't clipped. Starting the clip at
        // the bar's own bottom edge (204) instead used to leave a 46px gap between
        // it and the grid's top: while scrolling, a row above the grid — its cover
        // already carried fully out of view — could still have its title/publisher
        // text (drawn kTile+46.667px below the row's own y) land inside that gap,
        // showing under the bar with no cover above it.
        list.push_clip({0.0f, 250.0f - 12.0f, 1920.0f, 1080.0f - (250.0f - 12.0f)});
        const std::vector<int> visible = geode_visible();
        for (int i = 0; i < static_cast<int>(visible.size()); ++i)
        {
            const int row = i / kNewColumns;
            const float y = 250.0f + (static_cast<float>(row) - gh_grid_.value) * kRowStep;
            if (y < -kRowStep || y > 1080.0f)
                continue;
            const bool on = i == gh_tile_ && !gh_filters_ && gh_focused_;
            const float x = kVitrineMargin + static_cast<float>(i % kNewColumns) * kStep;
            const Game &g = state.games[static_cast<std::size_t>(visible[static_cast<std::size_t>(i)])];
            // Same lift as "Voir tout": the focused cover and its text sit a little
            // higher than the resting ones.
            const float top = on ? y : y + 14.0f;
            cn::Still still;
            still.game = &g;
            still.cover = true;
            still.radius = 14.0f; // same corners as Genres
            const ui::Rect tile{x, top, kTile, kTile};
            cn::draw_tile(ctx_, list, still, tile);
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite); // same ring as Genres
            draw_platform_badge(list, type, ctx_.vitrine, g.platform, x + 9.333f, top + 9.333f);
            ui::text_fit(list, type.regular, g.title, x + 8.0f, top + kTile + 13.333f + 16.0f, 16.0f, kTile - 16.0f, kWhite);
            const std::string dev = !g.publishers.empty() ? g.publishers : g.publisher;
            if (!dev.empty())
                ui::text_fit(list, type.regular, dev, x + 8.0f, top + kTile + 13.333f + 33.333f, 13.333f, kTile - 16.0f, ui::Color::rgb(0xffffff, 0.6f));
        }
        list.pop_clip();
        if (visible.empty())
            ui::text(list, type.regular, tr("Nothing here yet"), kVitrineMargin, 300.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));
    }

    // ---- Explorer (gh_cat_==1): the Explorer-Vitrine mockup — DÉCOUVRIR/EXPLORER/
    // RECHERCHER tabs and a sort button up top, the catalogue grid on the left (260px
    // covers, 5 columns, platform badge, title and publisher under each), "Filtres"
    // on the right (Plateforme and Genre, both real; see geode_filter_rows()). ----
    if (gh_screen_ == 1 && gh_cat_ == 1)
    {
        draw_geode_menu(frame, type, kVitrineMargin, 48.0f + 18.0f, 1);
        // The grid scrolls (gh_grid_) under the tabs above; clip it so a row sliding up
        // out of view is cut off before it reaches them. The top is a little above the
        // grid's own y=140 so the focus ring (tile.inset(-5), plus its stroke) on a
        // resting first-row tile is never itself clipped.
        // Same 226.667px covers and 40px gap as Home's own grids (kGridTile/kGridGap);
        // only the column count (5, kColumns) and the "Filtres" panel stay Explorer's own.
        constexpr float kTile = 226.667f, kStep = kTile + 40.0f, kRowStep = 325.333f;
        list.push_clip({0.0f, 128.0f, 1920.0f, 1080.0f - 128.0f});
        const std::vector<int> visible = geode_visible();
        for (int i = 0; i < static_cast<int>(visible.size()); ++i)
        {
            const int row = i / kColumns, col = i % kColumns;
            const float y = 140.0f + (static_cast<float>(row) - gh_grid_.value) * kRowStep;
            if (y < -kRowStep || y > 1080.0f)
                continue;
            const bool on = i == gh_tile_ && !gh_filters_ && gh_focused_;
            const float x = kVitrineMargin + static_cast<float>(col) * kStep;
            const Game &g = state.games[static_cast<std::size_t>(visible[static_cast<std::size_t>(i)])];
            // Same lift as "Voir tout": the focused cover and its text sit a little
            // higher than the resting ones. (No distance-from-focus opacity fade here
            // any more — every row stays at full opacity, unlike Search/"Voir tout".)
            const float top = on ? y : y + 14.0f;
            cn::Still still;
            still.game = &g;
            still.cover = true;
            still.radius = 14.0f; // same corners as Genres on Home
            const ui::Rect tile{x, top, kTile, kTile};
            cn::draw_tile(ctx_, list, still, tile);
            if (on)
                list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite); // same ring as Genres
            draw_platform_badge(list, type, ctx_.vitrine, g.platform, x + 9.333f, top + 9.333f);
            ui::text_fit(list, type.regular, g.title, x + 8.0f, top + kTile + 13.333f + 16.0f, 16.0f, kTile - 16.0f, kWhite);
            const std::string dev = !g.publishers.empty() ? g.publishers : g.publisher;
            if (!dev.empty())
                ui::text_fit(list, type.regular, dev, x + 8.0f, top + kTile + 13.333f + 33.333f, 13.333f, kTile - 16.0f, ui::Color::rgb(0xffffff, 0.6f));
        }
        list.pop_clip();
        if (visible.empty())
            ui::text(list, type.regular, tr("Nothing here yet"), kVitrineMargin, 200.0f, 30.0f, ui::Color::rgb(0xffffff, 0.6f));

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
                ui::text(list, type.semibold, row.group == 0 ? tr("Platform") : row.group == 4 ? tr("PEGI") : tr("Genre"), 1553.0f, fy + 16.0f, 16.0f, ui::Color::rgb(0xaab4ea));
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
    // Also drawn (unfocused) while the media popup (gh_screen_==3) is open: it is only
    // ever reached from this page, so it is what should show dimmed behind it — not a
    // leftover of some other screen.
    if ((gh_screen_ == 2 || gh_screen_ == 3) && game != nullptr)
    {
        // Vitrine game page ("Jeu (Vitrine)"): a tall page that scrolls vertically,
        // the same way vitrine Home does (gh_vscroll_/kVitrineHomeRowY) — here with
        // 3 rows (gh_page_row_): header/download, the inline media carousel, the
        // inline Extensions/DLC grid. "Fonctionnalités clés" from the design is left
        // out; Extensions moves up into the space it would have used.
        // An application's own page (gh_from_app_, from an Applications tile) shows the
        // hero, cover, title/platform/date/favourite and the Download button, same as a
        // full game page's own header — but no media/About/Extensions below it, and no
        // vertical scroll: there is nothing past the header to scroll to.
        const bool app_page = gh_from_app_;
        const Release *main = main_release(*game);
        const Release *media = app_page ? nullptr : media_release(*game);
        static const GamePagePacks kEmptyPacks;
        const GamePagePacks &packs = app_page ? kEmptyPacks : game_page_packs(state, *game);
        const std::vector<PackRow> &dlc = packs.dlc;
        // Matches the scroll-target clamp in update_geode (kGamePageBaseMaxScroll): one
        // Extensions row is the common case, more DLC earns extra scroll room so later
        // rows aren't cut off. This base must equal that one exactly - they clamp the same
        // page's scroll, just on two sides (the target there, the actual drawn offset
        // here) - it had drifted out of step before (an older +40 never mirrored here),
        // silently capping how far the page could actually scroll short of where the
        // lower rows really sit.
        // +1: the grid's own first tile is "Tout installer", not a DLC.
        const int dlc_row_count = dlc.empty() ? 0 : (static_cast<int>(dlc.size()) + 1 + 5) / 6;
        const float kMaxScroll = 2385.99f + static_cast<float>(std::max(0, dlc_row_count - 1)) * 411.0f;
        const float shift = app_page ? 0.0f : std::clamp(gh_page_scroll_.value, 0.0f, kMaxScroll);
        const CollectionState owned = game_state(*game, state.jobs, state.library_games());
        const bool installed = owned.kind == CollectionState::Kind::library && owned.library != nullptr;
        // A patch waiting on Sony's servers for this exact installed copy (same list the
        // dedicated Updates screen shows), matched by the Library's own title_id.
        const GameUpdateItem *update_item = installed
            ? find_game_update(state.game_update_status, owned.library->title_id)
            : nullptr;
        // A newer PKG for this exact game sitting on the NAS itself (the "updates/" folder,
        // same mechanism as Extensions' own DLC, just the other tag) — common on PS4 titles,
        // which Sony's own patch service (above) never reaches since they're off PSN.
        const std::vector<PackRow> &update_packs = installed && !app_page ? packs.updates : kEmptyPacks.updates;

        // ---- hero + info row — every position below is the Jeu (Vitrine) mockup's own
        // (1440-wide canvas), multiplied by 4/3 for the real 1920-wide screen ----
        {
            const Artwork *band = ctx_.art.get(game->id, api::ArtKind::hero);
            if (band == nullptr || band->width <= 0)
                band = ctx_.art.get(game->id, api::ArtKind::shot1);
            if (band == nullptr || band->width <= 0)
                band = ctx_.art.get(game->id, api::ArtKind::cover);
            // Hero/fanart: full screen, edge to edge, same ratio as the screen itself
            // (1920x1080) rather than the mockup's own shorter crop — the fanart fills
            // the whole first page exactly like the console's own 1920x1080 panel.
            // Anchored top-left (not centre) so the crop doesn't slide down/zoom as the
            // box grows taller.
            const ui::Rect hero{0.0f, 0.0f - shift, 1920.0f, 1080.0f};
            if (band != nullptr && band->width > 0 && band->height > 0)
                ui::image_cover(list, band->texture, band->width, band->height, hero, kWhite, 0.0f, 0.0f, 0.0f);
            else
                list.rounded_rect(hero, 0.0f, ui::Color::rgb(0x2a2f5a));
            // The mockup's own gradient is a dark overlay, opaque at the hero's bottom
            // edge and fully clear from 65% of its height up — the hero now reaches the
            // screen's own bottom (1080) by itself, so the fade needs only a small safety
            // cap just past it (a gradient's last row can land a fraction short of full
            // opacity, letting a hairline of the hero image show through as a stray
            // coloured seam right at the fade's own edge), not a long reach further down:
            // a longer one used to keep dragging back into view, well past the header,
            // while scrolling down to Captures/À propos below. Settles into deep black —
            // the glow theme's own darkest tone with the ambient glow on, flat kVitrineBg()
            // with it off (kVitrineFadeColor()) — not a flat grey cutting the glow dead.
            const ui::Color fade_color = kVitrineFadeColor();
            list.gradient_rect({hero.x, hero.y + hero.h * 0.65f, hero.w, hero.h * 0.35f}, 0.0f,
                                fade_color.with_alpha(0.0f), fade_color);
            list.rounded_rect({hero.x, hero.y + hero.h - 2.0f, hero.w, 4.0f}, 0.0f, fade_color);

            // Jaquette + titre + infos: mockup 135,535,600x170 -> 180,713,800x227, puis
            // descendu légèrement de 40px réels au total (mockup +30px).
            const float info_y = 753.0f - shift;
            {
                // The cover, title, platform/date and Favourite heart: shown here too on an
                // app's own page (gh_from_app_) — only the media/About/Extensions further
                // down stay exclusive to a full game page.
                const ui::Rect pic{180.0f, info_y, 227.0f, 227.0f};
                list.shadow(pic, 24.0f, 32.0f, ui::Color::rgb(0x0e123c, 0.6f));
                const Artwork *art = ctx_.art.get(game->id, api::ArtKind::cover);
                if (art != nullptr && art->width > 0 && art->height > 0)
                    ui::image_cover(list, art->texture, art->width, art->height, pic, kWhite, 10.0f);
                else
                    ui::cover_placeholder(list, type, pic, game->title, 10.0f);
                const float tx = pic.x + pic.w + 12.0f;
                // The title/platform/publisher column is shorter than the cover (pic) beside
                // it; centred against it vertically rather than pinned to its top — roughly
                // 60px lower than the title's own old baseline.
                const float ty = info_y + 60.0f;
                ui::text_fit(list, type.semibold, game->title, tx, ty + 46.0f, 34.0f, 1100.0f, kWhite);
                const std::string publisher = !game->publishers.empty() ? game->publishers : !game->publisher.empty() ? game->publisher : (main != nullptr ? main->publisher : std::string());
                const std::string date = format_date(!game->release_date.empty() ? game->release_date : (main != nullptr ? main->release_date : std::string()));
                list.bordered_rect({tx, ty + 62.0f, 56.0f, 24.0f}, 3.0f, kClear, 1.0f, ui::Color::rgb(0xffffff, 0.4f));
                ui::text(list, type.semibold, game->platform == "ps4" ? "PS4" : "PS5", tx + 28.0f, ty + 78.0f, 14.0f, kWhite, ui::Align::center);
                std::string line = publisher;
                if (!date.empty())
                    line += (line.empty() ? "" : " \xC2\xB7 ") + date;
                ui::text_fit(list, type.regular, line, tx + 70.0f, ty + 80.0f, 18.0f, 1000.0f, ui::Color::rgb(0xaab4d6));

                // Age rating (PEGI/ESRB/…, server/lib/Igdb.php): the badge next to its content
                // descriptors, only when the server found one for this game — mockup's own
                // ESRB row, 7.5px below the platform/publisher line -> 10px real, below the
                // platform pill above it. A PEGI rating gets Géode's own bundled badge
                // (assets/vitrine/pegi/, same 56px width as the platform pill so both
                // columns line up, height kept to its own ratio) plus the rating itself as
                // text; any other organisation falls back to the server's downloaded logo.
                if (!game->age_rating.empty())
                {
                    constexpr float kPegiW = 56.0f;
                    const VitrineImage *pegi = pegi_badge(ctx_.vitrine, game->age_rating);
                    float desc_x = tx, desc_y = ty + 100.0f;
                    if (pegi != nullptr && pegi->width > 0 && pegi->height > 0)
                    {
                        const float pegi_h = kPegiW * static_cast<float>(pegi->height) / static_cast<float>(pegi->width);
                        ui::image_cover(list, pegi->texture, pegi->width, pegi->height, {tx, ty + 96.0f, kPegiW, pegi_h}, kWhite);
                        // The rating itself ("PEGI 16") sits level with the icon's own top;
                        // the descriptors paragraph (below) has the rest of its height.
                        ui::text(list, type.semibold, game->age_rating, tx + kPegiW + 14.0f, ty + 96.0f + 15.0f, 15.0f, kWhite);
                        desc_x = tx + kPegiW + 14.0f;
                        desc_y = ty + 96.0f + 33.0f;
                    }
                    else
                    {
                        const Artwork *badge = ctx_.art.get(game->id, api::ArtKind::age_rating_logo);
                        if (badge != nullptr && badge->width > 0 && badge->height > 0)
                        {
                            constexpr float kBadgeH = 46.0f;
                            const float badge_w = kBadgeH * static_cast<float>(badge->width) / static_cast<float>(badge->height);
                            ui::image_cover(list, badge->texture, badge->width, badge->height, {tx, ty + 96.0f, badge_w, kBadgeH}, kWhite);
                            desc_x = tx + badge_w + 14.0f;
                        }
                    }
                    // A recognised PEGI rating gets its own fixed, plain-language paragraph
                    // (pegi_description()) instead of IGDB's scraped keyword list (e.g.
                    // "Violence, Fear"); anything else keeps that list, if the server sent one.
                    const std::string_view pegi_text = pegi_description(game->age_rating);
                    const std::string_view descriptors =
                        !pegi_text.empty() ? pegi_text : std::string_view(game->age_rating_descriptors);
                    if (!descriptors.empty())
                        ui::paragraph(list, type.regular, descriptors, desc_x, desc_y, 13.0f,
                                     560.0f, 17.0f, ui::Color::rgb(0x8a92b6), 4);
                }

                // The Favourite heart: top-right of the Download button, same 180px margin
                // from the screen's right edge as it (mockup's own right:135, matching its
                // Télécharger) — mockup's own right:135,top:645.75, button padding 3px around
                // a 25.5x25.5 svg -> div right edge 1740 real, div width 42 real (31.5x4/3),
                // so icon centre x = 1740-42+4+17 = 1719; div top 861 real (645.75x4/3), icon
                // centre y = 861+4+17 = 882. Size 34 (same as the game's title).
                const bool fav = state.favourite(game->id);
                icons::draw(list, fav ? icons::Icon::heart_fill : icons::Icon::heart, 1719.0f, 882.0f - shift, 34.0f,
                            fav ? ui::Color::rgb(0xe84a6b) : ui::Color::rgb(0xffffff, 0.7f), 2.2f);
            }

            // Télécharger: right edge 135px (mockup) from the screen's own right edge ->
            // 180px real, so x = 1920 - 180 - width. y: mockup 665 -> 887, descendu de 40px
            // réels au total (mockup +30px) -> 927. Size 200x40,
            // corners 5px (mockup) -> 266.67x53.33, corners 6.67px. Download/Installed only —
            // an update waiting (Sony's servers, or a newer PKG on the NAS itself) has its
            // own separate "Mettre à jour" button, drawn with the About section below
            // (same spot the mockup puts it in, beside the title).
            const bool on = gh_page_row_ == 0 && gh_focused_;
            const ui::Rect dl{1920.0f - 180.0f - 266.67f, 927.0f - shift, 266.67f, 53.33f};
            list.rounded_rect(dl, 6.67f, installed ? ui::Color::rgb(0xffffff, 0.1f) : kVitrineBlue);
            if (on)
                list.bordered_rect(dl.inset(-4.0f), 10.0f, kClear, 3.0f, kWhite);
            // Bold, 16px (mockup) -> 21.33px.
            const std::string label = tr(installed ? "Installed" : "Download");
            ui::text_fit(list, type.semibold, label, dl.cx(), dl.y + 34.0f, 21.33f, dl.w - 32.0f,
                         installed ? ui::Color::rgb(0xffffff, 0.5f) : kWhite, ui::Align::center);
        }

        // ---- media carousel: screenshots then videos, inline — confirm opens the
        // existing popup viewer directly (gh_media_from_page_) ----
        const int total_shots = media == nullptr ? 0 : std::clamp(media->screenshots, 0, api::kMaxMedia);
        const AboutShotSplit shot_split = about_shot_split(total_shots);
        const int shots = shot_split.carousel_shots; // the carousel's own count (About/features kept out of it)
        const int videos = media == nullptr ? 0 : std::clamp(static_cast<int>(media->videos.size()), 0, api::kMaxMedia);
        const int media_count = shots + videos;
        if (!app_page && media_count > 0)
        {
            // "Captures" title at the top of the second screen (the page-1 fold, mockup's
            // own +49px x4/3), same size as "About"'s own title below; the carousel and
            // everything after it is pushed down to make room for it. All of it (from here
            // to Extensions) is then pushed down a further 20px réels (mockup +15px), plus
            // another 60px on top of that (row 1's own target below, and every other
            // absolute y from here on): with the fanart now a full 1920x1080, its fade's
            // own tail needs that much more scroll before it's fully off the top of the
            // screen — the un-padded target used to leave a thin strip of it still showing,
            // right above this title.
            // Clipped a few px above the screen's own bottom edge (1080): unscrolled (row
            // 0, shift 0) its baseline sits 80px past that edge, close enough for the
            // text's own ascent to still poke onto the screen otherwise.
            list.push_clip({0.0f, 0.0f, 1920.0f, 1072.0f});
            ui::text(list, type.semibold, tr("Captures"), 180.0f, 1160.0f - shift, 28.0f, kWhite);
            list.pop_clip();
            // The selector stays fixed at the row's own top (mockup 790 -> 1053.33, pushed
            // down to 1080 so the carousel's own top landed right on the page-1 fold, then
            // a further 65.33px for the title above it, then 20px more below, then the 60px
            // header-clearance pad above); the images scroll under it.
            // Mockup: normal thumbs 360x200, the one centred under the selector 400x225,
            // 12px gaps -> 480x266.67 / 533.33x300, 16px gaps.
            constexpr int kVisible = 5;
            constexpr int kMid = kVisible / 2; // the selector's own, fixed slot
            constexpr float kThumbW = 480.0f, kThumbH = 266.67f;
            constexpr float kFocusW = 533.33f, kFocusH = 300.0f;
            constexpr float kGap = 16.0f;
            constexpr float kRowW = kFocusW + static_cast<float>(kVisible - 1) * (kThumbW + kGap);
            const float row_y = 1225.33f - shift;
            // The selector never moves (always kMid); the carousel loops endlessly — idx
            // wraps with modulo instead of clamping at either end of the media list.
            const int focus = ((gh_media_tile_ % media_count) + media_count) % media_count;
            const int start = focus - kMid;
            float x = 960.0f - kRowW * 0.5f;
            for (int i = 0; i < kVisible; ++i)
            {
                const int idx = ((start + i) % media_count + media_count) % media_count;
                const bool is_focus = i == kMid;
                const bool on = gh_page_row_ == 1 && is_focus && gh_focused_;
                const float w = is_focus ? kFocusW : kThumbW;
                const float h = is_focus ? kFocusH : kThumbH;
                // Vertically centred against the focused item's own height, which sets the
                // row's height (its top is the row's own top, at 1080 — row_y above).
                const ui::Rect thumb{x, row_y + (kFocusH - h) * 0.5f, w, h};
                ui::art_shadow(list, thumb, 10.0f);
                const bool is_video = idx >= shots;
                const api::ArtKind kind = is_video ? api::video_kind(idx - shots) : api::shot_kind(idx);
                const Artwork *art = ctx_.art.get(game->id, kind);
                if (art != nullptr && art->width > 0 && art->height > 0)
                    ui::image_cover(list, art->texture, art->width, art->height, thumb, kWhite, 10.0f);
                else
                    list.rounded_rect(thumb, 10.0f, ui::Color::rgb(0xffffff, 0.08f));
                if (is_video)
                {
                    list.circle(thumb.cx(), thumb.cy(), 35.0f, ui::Color::rgb(0x000000, 0.45f));
                    icons::draw(list, icons::Icon::play, thumb.cx(), thumb.cy(), 26.0f, kWhite);
                }
                if (on)
                    list.bordered_rect(thumb.inset(-4.0f), 13.0f, kClear, 3.0f, kWhite);
                x += w + kGap;
            }
            // Dots, centred in the gap between the focused thumbnail's own bottom (kFocusH,
            // 300 past row_y) and "À propos"'s row above it (about_y - 26.67, the update
            // button's own top, at row_y + 328): a flat +352 put them 24px past that row's
            // own top — on the same line as its title and button, not below the carousel at
            // all. +314 centres the (up to 18px-wide, "on" state) dot in that 28px gap instead.
            const float dots_y = row_y + 314.0f;
            const float dots_w = static_cast<float>(media_count) * 25.0f;
            for (int i = 0; i < media_count; ++i)
            {
                const bool on = i == focus;
                list.circle(960.0f - dots_w * 0.5f + static_cast<float>(i) * 25.0f + 12.5f, dots_y, on ? 9.0f : 6.0f,
                            on ? kVitrineBlue : ui::Color::rgb(0xffffff, 0.4f));
            }
            // Prev/next arrows: mockup's own 30,969 and 1375,969, 35x35 -> 40,1292 and
            // 1833.33,1292, 46.67x46.67 (×4/3, straight off the mockup's current position).
            const VitrineImage &arrow_left = ctx_.vitrine.media_arrow_left;
            const VitrineImage &arrow_right = ctx_.vitrine.media_arrow_right;
            if (arrow_left.valid())
                ui::image_cover(list, arrow_left.texture, arrow_left.width, arrow_left.height,
                               {40.0f, 1292.0f - shift, 46.67f, 46.67f}, kWhite);
            if (arrow_right.valid())
                ui::image_cover(list, arrow_right.texture, arrow_right.width, arrow_right.height,
                               {1833.33f, 1292.0f - shift, 46.67f, 46.67f}, kWhite);
        }

        // ---- about: tagline + description overlaid on the image, specs on the right ----
        if (!app_page)
        {
            // "À propos" title: mockup's own y (1101) -> 1468, then +26.67 and +65.33 (see
            // kGamePageRowY above) -> 1560, then +20 réels (mockup +15px) -> 1580, then a
            // further +24.66 so the gap above it (from the dots, at row_y + 314) matches the
            // 65.33 gap "Captures" leaves above its own carousel. Everything below (image,
            // specs, the 3 screenshots) carries the same +24.66 so none of their own
            // relative spacing changes. The update button used to sit beside this title —
            // it now has its own "Mise à jour" section below the 3 screenshots instead.
            const float about_y = 1604.66f - shift;
            ui::text(list, type.semibold, tr("About"), 180.0f, about_y, 28.0f, kWhite);

            // About image: mockup's own 135,1234,870x302 -> 180,1645.33,1160x402.67 (×4/3,
            // straight off the mockup's current position), then the same +24.66 as about_y.
            const ui::Rect img{180.0f, 1669.99f - shift, 1160.0f, 402.67f};
            ui::art_shadow(list, img, 10.0f);
            // The background's own screenshot: the first one past the carousel's own share
            // (shot_split.about_base — see about_shot_split), not shot1, so it isn't also
            // the carousel's first image.
            const Artwork *about_art = total_shots > 0 ? ctx_.art.get(game->id, api::shot_kind(shot_split.about_base)) : nullptr;
            if (about_art == nullptr || about_art->width <= 0)
                about_art = ctx_.art.get(game->id, api::ArtKind::hero);
            if (about_art != nullptr && about_art->width > 0 && about_art->height > 0)
                ui::image_cover(list, about_art->texture, about_art->width, about_art->height, img, kWhite, 10.0f);
            else
                list.rounded_rect(img, 10.0f, ui::Color::rgb(0xffffff, 0.08f));
            // The mockup darkens the whole image with one flat overlay (not a bottom
            // gradient) and fills the whole card with the résumé text — no separate
            // tagline column any more: a margin on the four sides so the text never
            // touches the card's edge, at the largest size (22 down to 14) whose
            // wrapped line count still fits the available height, centred within it.
            list.rounded_rect(img, 10.0f, ui::Color::rgb(0x15161d, 0.75f));
            const float pad = 40.0f;
            const ui::Rect content{img.x + pad, img.y + pad, img.w - pad * 2.0f, img.h - pad * 2.0f};
            if (!game->description.empty())
            {
                constexpr float kLineRatio = 1.45f;
                float size = 22.0f;
                std::vector<std::string> fit_lines;
                for (; size >= 14.0f; size -= 1.0f)
                {
                    fit_lines = type.regular.font->wrap(game->description, size, content.w);
                    if (static_cast<float>(fit_lines.size()) * (size * kLineRatio) <= content.h)
                        break;
                }
                const float line_h = size * kLineRatio;
                const float text_h = static_cast<float>(fit_lines.size()) * line_h;
                const float start_y = content.y + std::max(0.0f, (content.h - text_h) * 0.5f) + size * 0.82f;
                ui::paragraph(list, type.regular, game->description, content.x, start_y, size, content.w, line_h,
                             kWhite, static_cast<int>(fit_lines.size()));
            }
            // Selected (row 4, its own rectangle tile): just a focus ring now — the
            // rectangle already shows the full résumé itself, no popup to open.
            if (gh_page_row_ == 4 && gh_about_tile_ == -1 && gh_focused_)
                list.bordered_rect(img.inset(-4.0f), 14.0f, kClear, 3.0f, kWhite);

            // Specs column.
            const std::string genres = !game->genres.empty() ? game->genres : game->genre;
            const std::string developer = !game->developers.empty() ? game->developers : std::string();
            const std::string publisher = !game->publishers.empty() ? game->publishers : !game->publisher.empty() ? game->publisher : (main != nullptr ? main->publisher : std::string());
            const std::string date = format_date(!game->release_date.empty() ? game->release_date : (main != nullptr ? main->release_date : std::string()));
            const std::string size = main != nullptr && main->size_bytes > 0.0 ? format_bytes(main->size_bytes) : std::string();
            // The modes text is the server's free-form summary ("Single player / Co-operative"):
            // its own icon when it says plainly which, the generic one when it says both or neither.
            const std::string modes_lower = normalized(game->modes);
            const bool modes_multi = modes_lower.find("multiplayer") != std::string::npos || modes_lower.find("co-operative") != std::string::npos ||
                                      modes_lower.find("cooperative") != std::string::npos || modes_lower.find("online") != std::string::npos;
            const bool modes_single = modes_lower.find("single player") != std::string::npos;
            VitrineImage VitrineArt::*modes_icon = modes_multi && !modes_single ? &VitrineArt::spec_multiplayer
                                                   : modes_single && !modes_multi ? &VitrineArt::spec_single_player
                                                                                   : &VitrineArt::spec_modes;
            struct Spec { VitrineImage VitrineArt::*icon; const char *label; std::string value; };
            // Série dropped; Storage and the rest each move up one slot to close the gap.
            const Spec specs[6] = {
                {&VitrineArt::spec_developer, "Developer", developer},
                {&VitrineArt::spec_publisher, "Publisher", publisher},
                {&VitrineArt::spec_release_date, "Release date", date},
                {&VitrineArt::spec_genres, "Genres", genres},
                {&VitrineArt::spec_storage, "Storage", size},
                {modes_icon, "Modes", game->modes}};
            // Specs panel: its own x/width (independent of the About image, not nested under
            // it), but now top-aligned with the About rectangle's own top instead of offset
            // below it — and, like the mockup's space-between column, spaced out to span
            // exactly the About rectangle's own height rather than growing downward from a
            // fixed per-row offset.
            constexpr float kSpecX = 1380.0f, kSpecW = 360.0f;
            // Descendu légèrement de 20px réels de plus (mockup +15px), indépendamment du
            // cadre du résumé à côté (lui ne bouge pas en plus).
            const float specs_top = img.y + 20.0f;
            // Row content is normally 56px tall (one line of value text); a value that
            // doesn't fit on one line (Genres with several entries, say) wraps onto a
            // second line instead of being cut off with an ellipsis.
            constexpr float kSpecRowH = 56.0f, kValueSize = 15.0f, kValueLineH = 19.0f;
            struct SpecRow { int index; float h; };
            std::vector<SpecRow> visible_specs;
            float specs_content_h = 0.0f;
            for (int i = 0; i < 6; ++i)
            {
                if (specs[i].value.empty())
                    continue;
                constexpr float kIconH = 28.0f;
                const VitrineImage &icon = ctx_.vitrine.*specs[i].icon;
                const float icon_w = icon.valid() && icon.height > 0
                    ? kIconH * static_cast<float>(icon.width) / static_cast<float>(icon.height)
                    : kIconH;
                const float value_w = kSpecX + kSpecW - (kSpecX + icon_w + 14.0f);
                const std::size_t value_lines =
                    std::min<std::size_t>(2, type.regular.font->wrap(specs[i].value, kValueSize, value_w).size());
                const float row_h = kSpecRowH + (value_lines > 1 ? kValueLineH : 0.0f);
                visible_specs.push_back({i, row_h});
                specs_content_h += row_h;
            }
            // Gaps only between rows (none above the first or below the last), like
            // CSS's space-between, so the column's first row stays level with the About
            // rectangle's own top and the last lands on its bottom.
            const float specs_gap = visible_specs.size() > 1
                ? std::max(0.0f, (img.h - specs_content_h) / static_cast<float>(visible_specs.size() - 1))
                : 0.0f;
            float y = specs_top;
            for (const SpecRow &row : visible_specs)
            {
                const int i = row.index;
                // Kept at the source image's own width/height ratio (never stretched),
                // top-aligned with the label beside it (not centred over the whole row).
                // The label's own y (below) is its BASELINE, not its top — a 13px line's
                // visible top sits about 9px above that, so the icon's top is raised by
                // the same amount to actually land level with the letters, not under them.
                constexpr float kIconH = 28.0f;
                const VitrineImage &icon = ctx_.vitrine.*specs[i].icon;
                const float icon_w = icon.valid() && icon.height > 0
                    ? kIconH * static_cast<float>(icon.width) / static_cast<float>(icon.height)
                    : kIconH;
                if (icon.valid())
                    ui::image_cover(list, icon.texture, icon.width, icon.height,
                                   {kSpecX, y - 3.0f, icon_w, kIconH}, ui::Color::rgb(0xffffff, 0.85f));
                const float text_x = kSpecX + icon_w + 14.0f;
                const float value_w = kSpecX + kSpecW - text_x;
                ui::text(list, type.regular, tr(specs[i].label), text_x, y + 6.0f, 13.0f, ui::Color::rgb(0x7a82a6));
                ui::paragraph(list, type.regular, specs[i].value, text_x, y + 30.0f, kValueSize, value_w,
                             kValueLineH, kWhite, 2);
                y += row.h + specs_gap;
            }
        }

        // ---- three screenshots under the About rectangle, plus a 4th tile for the
        // update when there is one (mockup's "Fonctionnalités clés" row; this app has no
        // separate feature-image data, so it's filled from the game's own screenshots
        // instead). Mockup: 135,1473 / 435,1473 / 735,1473 / 1035,1473, each 270x160 ->
        // 180,1964 / 580,1964 / 980,1964 / 1380,1964, each 360x213.33, then +24.66 as
        // kFeatY. The 4th tile used to be its own dedicated section below Extensions
        // (owner's request, moved here instead): same résumé-rectangle look (image + dark
        // overlay) at this smaller size, same width as the other 3 (owner's request), with
        // the update's own info centred on top of it instead of the game's description.
        const bool has_pkg_update = std::any_of(update_packs.begin(), update_packs.end(),
                                                 [](const PackRow &r) { return !r.id.empty(); });
        const bool has_update = has_pkg_update || update_item != nullptr;
        if (!app_page)
        {
            constexpr float kFeatY = 2100.66f, kFeatW = 360.0f, kFeatH = 213.33f; // same +24.66 as about_y
            constexpr float kFeatX[4] = {180.0f, 580.0f, 980.0f, 1380.0f};
            const int tile_count = has_update ? 4 : 3;
            for (int i = 0; i < tile_count; ++i)
            {
                const ui::Rect feat{kFeatX[i], kFeatY - shift, kFeatW, kFeatH};
                ui::art_shadow(list, feat, 10.0f);
                if (i == 3)
                {
                    const api::ArtKind kind = api::shot_kind(shot_split.about_base);
                    const Artwork *art = total_shots > 0 ? ctx_.art.get(game->id, kind) : nullptr;
                    if (art == nullptr || art->width <= 0)
                        art = ctx_.art.get(game->id, api::ArtKind::hero);
                    if (art != nullptr && art->width > 0 && art->height > 0)
                        ui::image_cover(list, art->texture, art->width, art->height, feat, kWhite, 10.0f);
                    else
                        list.rounded_rect(feat, 10.0f, ui::Color::rgb(0xffffff, 0.08f));
                    list.rounded_rect(feat, 10.0f, ui::Color::rgb(0x15161d, 0.75f));
                    // Which update: the NAS's own PKG (update_packs) over Sony's patch
                    // (update_item) — the NAS one is the one a person actually asked to be
                    // put there, when both exist.
                    const PackRow *pkg = nullptr;
                    for (const PackRow &r : update_packs)
                        if (!r.id.empty()) { pkg = &r; break; }
                    const std::string version = pkg != nullptr ? pkg->version
                                                : update_item != nullptr ? update_item->version : std::string();
                    const double size_bytes = pkg != nullptr ? pkg->size : update_item != nullptr ? update_item->size : 0.0;
                    // Same centred layout as the dedicated card this used to be, scaled
                    // down to this tile's own, smaller size (14/6/12 margins and gaps
                    // instead of 28/8/18) — same content and text sizes, just packed in.
                    constexpr float kMargin = 14.0f, kGapSm = 6.0f, kGapMd = 12.0f;
                    constexpr float kPillH = 18.67f, kNameH = 20.0f, kStorageLabelH = 15.0f, kStorageValueH = 19.0f,
                                   kVersionH = 17.0f, kButtonH = 38.0f;
                    const float col_x0 = feat.x + kMargin;
                    const float col_x1 = feat.x + feat.w - kMargin;
                    const float col_w = col_x1 - col_x0;
                    const float col_cx = (col_x0 + col_x1) * 0.5f;
                    const bool has_storage = size_bytes > 0.0;
                    const bool has_version = !version.empty();
                    float total_h = kPillH + kGapSm + kNameH;
                    if (has_storage)
                        total_h += kGapMd + kStorageLabelH + kStorageValueH;
                    if (has_version)
                        total_h += kGapMd + kVersionH;
                    total_h += kGapMd + kButtonH;
                    float y = feat.y + (feat.h - total_h) * 0.5f;

                    const ui::Rect plat{col_cx - 18.67f, y, 37.33f, kPillH};
                    list.bordered_rect(plat, 3.0f, kClear, 1.0f, ui::Color::rgb(0xffffff, 0.4f));
                    ui::text(list, type.semibold, game->platform == "ps4" ? "PS4" : "PS5", plat.cx(), plat.cy() + 4.0f, 11.0f, kWhite, ui::Align::center);
                    y += kPillH + kGapSm;
                    ui::text_fit(list, type.medium, game->title, col_cx, y + kNameH * 0.78f, 15.0f, col_w, kWhite, ui::Align::center);
                    y += kNameH;

                    if (has_storage)
                    {
                        y += kGapMd;
                        ui::text(list, type.regular, tr("Storage"), col_cx, y + kStorageLabelH * 0.85f, 13.0f, ui::Color::rgb(0x7a82a6),
                                 ui::Align::center);
                        y += kStorageLabelH;
                        ui::text(list, type.regular, format_bytes(size_bytes), col_cx, y + kStorageValueH * 0.78f, 15.0f, kWhite,
                                 ui::Align::center);
                        y += kStorageValueH;
                    }
                    if (has_version)
                    {
                        y += kGapMd;
                        ui::text(list, type.regular, tr("Version {version}", {{"version", version}}), col_cx, y + kVersionH * 0.8f,
                                 13.0f, ui::Color::rgb(0x9aa2c4), ui::Align::center);
                        y += kVersionH;
                    }
                    y += kGapMd;
                    const float btn_w = std::min(227.0f, col_w);
                    const ui::Rect dl{col_cx - btn_w * 0.5f, y, btn_w, kButtonH};
                    list.rounded_rect(dl, 6.0f, kVitrineBlue);
                    ui::text_fit(list, type.semibold, tr("Download"), dl.cx(), dl.y + 25.0f, 16.0f, dl.w - 20.0f, kWhite, ui::Align::center);
                    if (gh_page_row_ == 4 && gh_about_tile_ == 3 && gh_focused_)
                        list.bordered_rect(feat.inset(-4.0f), 13.0f, kClear, 3.0f, kWhite);
                    continue;
                }
                // Right after the About background's own index (shot_split.about_base),
                // never one the carousel already shows (see about_shot_split) — wrapped
                // (modulo) so a game with too few screenshots still gets a picture here
                // instead of a blank tile, reusing one rather than leaving it empty.
                const Artwork *art = total_shots > 0
                    ? ctx_.art.get(game->id, api::shot_kind((shot_split.about_base + 1 + i) % total_shots))
                    : nullptr;
                if (art != nullptr && art->width > 0 && art->height > 0)
                    ui::image_cover(list, art->texture, art->width, art->height, feat, kWhite, 10.0f);
                else
                    list.rounded_rect(feat, 10.0f, ui::Color::rgb(0xffffff, 0.08f));
                // Selected (row 4, this screenshot's own tile): Confirm opens the same
                // popup viewer as the media carousel.
                if (gh_page_row_ == 4 && gh_about_tile_ == i && gh_focused_)
                    list.bordered_rect(feat.inset(-4.0f), 13.0f, kClear, 3.0f, kWhite);
            }
        }

        // ---- extensions (DLC), where "Fonctionnalités clés" sat in the design ----
        if (!app_page && !dlc.empty())
        {
            // Mockup: header at 135,1693 -> 180,2257.33, then +26.67 and +65.33 (see
            // kGamePageRowY above) -> 2349.33.
            const float ext_y = 2393.99f - shift;
            ui::text(list, type.semibold, tr("Extensions"), 180.0f, ext_y, 28.0f, kWhite);
            // Grid: mockup's own 135,1844.5 -> 180,2459.33 (×4/3, straight off the mockup's
            // current position); cards 170x170 with a 30px gap -> 227x227 with a 40px gap
            // (kDlcRowStep below, used by the scroll target too, is this per-row step:
            // card + its title/platform/button block + the gap). Owner's request: "Tout
            // installer" is no longer its own row above the grid - it's the grid's own
            // first tile (i==0) now, same width as any DLC card (kCardW) but the height
            // of a full card (image + title/platform/button, kInstallAllH), filled with
            // the game's own fanart top to bottom (cropped left/right, same ratio-aware
            // cover fit as every other card here) and the same dark overlay the About card
            // and the Update tile use, with the count centred on top of it.
            const float ext_grid_y = 2483.99f - shift;
            constexpr float kCardW = 227.0f, kCardStep = kCardW + 40.0f, kDlcRowStep = 411.0f;
            constexpr float kInstallAllH = 338.0f;
            constexpr int kCols = 6;
            const int tile_count = static_cast<int>(dlc.size()) + 1;
            const int focus = std::clamp(gh_dlc_tile_, 0, tile_count - 1);
            const Artwork *thumb_art = ctx_.art.get(game->id, api::ArtKind::thumbnail);
            const Artwork *fanart = ctx_.art.get(game->id, api::ArtKind::hero);
            for (int i = 0; i < tile_count; ++i)
            {
                const float x = 180.0f + static_cast<float>(i % kCols) * kCardStep;
                const float y = ext_grid_y + static_cast<float>(i / kCols) * kDlcRowStep;
                const bool on = gh_page_row_ == 3 && i == focus && gh_focused_;
                if (i == 0)
                {
                    const ui::Rect tile{x, y, kCardW, kInstallAllH};
                    ui::art_shadow(list, tile, 14.0f);
                    if (fanart != nullptr && fanart->width > 0 && fanart->height > 0)
                        ui::image_cover(list, fanart->texture, fanart->width, fanart->height, tile, kWhite, 14.0f);
                    else
                        list.rounded_rect(tile, 14.0f, ui::Color::rgb(0xffffff, 0.08f));
                    list.rounded_rect(tile, 14.0f, ui::Color::rgb(0x15161d, 0.75f));
                    if (on)
                        list.bordered_rect(tile.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
                    // Same string the older panel's own "Install all" button used, count
                    // included. Bold, 16px (mockup) -> 21.33px.
                    ui::text_fit(list, type.semibold, tr("Install all ({count})", {{"count", std::to_string(dlc.size())}}),
                                 tile.cx(), tile.cy() + 7.0f, 21.33f, tile.w - 28.0f, kWhite, ui::Align::center);
                    continue;
                }
                const ui::Rect cover{x, y, kCardW, kCardW};
                ui::art_shadow(list, cover, 14.0f);
                if (thumb_art != nullptr && thumb_art->width > 0 && thumb_art->height > 0)
                    ui::image_cover(list, thumb_art->texture, thumb_art->width, thumb_art->height, cover, kWhite, 14.0f);
                else
                    list.rounded_rect(cover, 14.0f, ui::Color::rgb(0xffffff, 0.08f));
                if (on)
                    list.bordered_rect(cover.inset(-5.0f), 19.0f, kClear, 4.0f, kWhite);
                const PackRow &row = dlc[static_cast<std::size_t>(i - 1)];
                ui::text_fit(list, type.medium, row.name, x, y + kCardW + 27.0f, 18.0f, kCardW, kWhite);
                ui::text_fit(list, type.regular, game->title, x, y + kCardW + 43.0f, 14.0f, kCardW, ui::Color::rgb(0x9aa2c4));
                list.bordered_rect({x, y + kCardW + 49.0f, 39.0f, 17.0f}, 3.0f, kClear, 1.0f, ui::Color::rgb(0xffffff, 0.4f));
                ui::text(list, type.semibold, game->platform == "ps4" ? "PS4" : "PS5", x + 19.5f, y + kCardW + 62.0f, 11.0f, kWhite, ui::Align::center);
                const ui::Rect btn{x, y + kCardW + 73.0f, kCardW, 38.0f};
                list.rounded_rect(btn, 6.0f, kVitrineBlue);
                if (on)
                    list.bordered_rect(btn.inset(-4.0f), 10.0f, kClear, 3.0f, kWhite);
                ui::text_fit(list, type.medium, tr("Download"), btn.cx(), btn.y + 28.0f, 16.0f, btn.w - 20.0f, kWhite, ui::Align::center);
            }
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
        return {{Button::cross, tr("Type")}, {Button::square, tr("Delete")}, {Button::triangle, tr("Space")}, {Button::l2, tr("Capitals")}, {Button::r2, tr("Symbols")}};
    if (gh_screen_ == 5)
        return {{Button::cross, tr("Open")}, {Button::circle, tr("Back")}, {Button::l1, tr("Platform"), Button::r1}};
    if (gh_screen_ == 6)
        return {{Button::circle, tr("Back")}};
    if (gh_screen_ == 0)
        return {{Button::cross, tr("Select")}, {Button::l1, tr("Categories"), Button::r1}};
    if (gh_screen_ <= 1)
        return {{Button::cross, tr("Open")}, {Button::triangle, tr("Favourite")}, {Button::l1, tr("Categories"), Button::r1}};
    if (gh_screen_ == 2)
        return {{Button::cross, tr("Select")}, {Button::circle, tr("Back")}, {Button::triangle, tr("Favourite")}};
    if (gh_view_)
        return {{Button::circle, tr("Close")}, {Button::triangle, tr(gh_full_ ? "Reduce" : "Full screen")}, {Button::l1, tr("Games"), Button::r1}};
    if (gh_tab_ == 1 || gh_tab_ == 2)
        return {{Button::cross, tr("Open")}, {Button::circle, tr("Back")}};
    return {{Button::circle, tr("Back")}};
}

bool DiscoverScreen::glass_hints() const
{
    // Every vitrine screen (Home, Explorer/category, the game's own page, Search,
    // "Voir tout") gets the glass pill instead of the solid fade — the same
    // screens draw_geode() itself treats as "vitrine_screen".
    const bool home = gh_screen_ == 0;
    return (home && gh_cat_ == 0) || gh_screen_ == 1 || gh_screen_ == 2 || gh_screen_ == 3 ||
           gh_screen_ == 4 || gh_screen_ == 5 || gh_screen_ == 6;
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
// The Géode mark (the cube from the app's own icon): a line-art hexagon with three
// inner struts meeting at its centre, traced on screen rather than drawn whole. t is
// how much of it is traced (0: nothing, 1: complete); the outer hexagon goes first,
// then the three struts, in the same order and proportion as the mock-up.
void draw_geode_mark(hui::gfx::DrawList &list, float cx, float cy, float t, ui::Color color)
{
    struct Pt
    {
        float x, y;
    };
    constexpr float w = 102.0f, h = 115.0f, hs = 57.5f, thick = 10.0f;
    const Pt top{0.0f, -h}, ur{w, -hs}, lr{w, hs}, bot{0.0f, h}, ll{-w, hs}, ul{-w, -hs}, mid{0.0f, 0.0f};
    const Pt segs[9][2] = {{top, ur}, {ur, lr}, {lr, bot}, {bot, ll}, {ll, ul}, {ul, top},
                           {mid, ur}, {mid, ul}, {mid, bot}};
    float lens[9];
    float total = 0.0f;
    for (int i = 0; i < 9; ++i)
    {
        const float dx = segs[i][1].x - segs[i][0].x, dy = segs[i][1].y - segs[i][0].y;
        lens[i] = std::sqrt(dx * dx + dy * dy);
        total += lens[i];
    }
    const float reveal = std::clamp(t, 0.0f, 1.0f) * total;
    float before = 0.0f;
    for (int i = 0; i < 9; ++i)
    {
        const float drawn = std::clamp(reveal - before, 0.0f, lens[i]);
        before += lens[i];
        if (drawn <= 0.0f)
            continue;
        const float u = lens[i] > 0.0f ? drawn / lens[i] : 1.0f;
        const float ex = segs[i][0].x + (segs[i][1].x - segs[i][0].x) * u;
        const float ey = segs[i][0].y + (segs[i][1].y - segs[i][0].y) * u;
        list.circle(cx + segs[i][0].x, cy + segs[i][0].y, thick * 0.5f, color);
        list.line(cx + segs[i][0].x, cy + segs[i][0].y, cx + ex, cy + ey, thick, color);
        list.circle(cx + ex, cy + ey, thick * 0.5f, color);
    }
}

} // namespace

void draw_startup_screen(hui::gfx::DrawList &list, const ui::Type &type, int step, float progress, const std::string &note,
                         const std::string &title, const std::string &body, float clock)
{
    if (title.empty())
    {
        (void)note; // the plain boot screen carries no text beside the bar
        (void)step; // nor any per-stage icon
        // Just the Géode mark, centred both ways, tracing itself in over the
        // console's own boot pace, in a soft halo that breathes; the bar only
        // fades in once the mark is fully drawn, with a thin rail underneath it
        // and nothing else on screen.
        constexpr float kCx = 960.0f, kCy = 540.0f, kHaloR = 140.0f;
        constexpr float kDrawSeconds = 1.05f, kBarDelay = kDrawSeconds + 0.1f, kBarFade = 0.4f;
        const float logo_t = std::clamp(clock / kDrawSeconds, 0.0f, 1.0f);
        const float pulse = 0.5f + 0.5f * std::sin(clock * 2.1f);
        // A wide, gentle falloff (spread far larger than the radius) so the glow
        // thins out gradually and never reaches the hard cut-off that read as a
        // circle traced on the background; the mark's own light simply dissolves
        // into the page. A second, tighter pass keeps a bit of brightness right
        // at the mark itself, under the wide diffuse one.
        list.glow({kCx - kHaloR, kCy - kHaloR, 2.0f * kHaloR, 2.0f * kHaloR}, kHaloR, kHaloR * 3.4f,
                  ui::Color::rgb(0xffffff, 0.12f + 0.09f * pulse));
        list.glow({kCx - kHaloR * 0.5f, kCy - kHaloR * 0.5f, kHaloR, kHaloR}, kHaloR * 0.5f, kHaloR * 1.1f,
                  ui::Color::rgb(0xffffff, 0.14f + 0.1f * pulse));
        draw_geode_mark(list, kCx, kCy, logo_t, kWhite);
        const float bar_in = std::clamp((clock - kBarDelay) / kBarFade, 0.0f, 1.0f);
        if (progress >= 0.0f && bar_in > 0.0f)
        {
            list.push_opacity(bar_in);
            const float p = std::clamp(progress, 0.0f, 1.0f);
            constexpr float bw = 300.0f, by = 900.0f;
            const float bx = kCx - bw * 0.5f;
            list.rounded_rect({bx, by, bw, 4.0f}, 2.0f, ui::Color::rgb(0xffffff, 0.18f));
            if (p > 0.0f)
                list.rounded_rect({bx, by, std::max(4.0f, bw * p), 4.0f}, 2.0f, kWhite);
            list.pop_opacity();
        }
        return;
    }
    (void)clock; // the error layout below has no breathing glow to animate

    // The top line: the mark, the name and the time.
    draw_playstation_mark(list, 101.0f, 77.0f, 62.0f, kWhite);
    ui::text(list, type.regular, "PlayStation", 185.0f, 88.0f, 33.0f, kWhite);
    {
        // The Wi-Fi mark, left of the time.
        const std::string now = clock_text();
        const float w = ui::text(list, type.regular, now, 1822.0f, 88.0f, 33.0f, kWhite, ui::Align::right);
        icons::draw(list, icons::Icon::wifi, 1822.0f - w - 38.0f, 74.5f, 34.0f, kWhite, 2.6f);
    }
    ui::text_fit(list, type.semibold, title + ".", 101.0f, 404.0f, 124.0f, 1500.0f, kWhite);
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
}

void draw_fading_line(hui::gfx::DrawList &list, float x, float top, float height)
{
    fading_line(list, x, top, height);
}

} // namespace orbit::geode
