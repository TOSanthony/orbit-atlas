// Orbit Store TV app - Artwork-led game hub and controller download sheets.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "orbit/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/look.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <limits>

namespace orbit
{
namespace
{
constexpr float kLeft = 70.0f;
// ---- the badges of "About this game" ----
enum class FactIcon { platform, platform4, genre, calendar, publisher, download, disk, globe, version, format, source, title_id };

void fact_icon(hui::gfx::DrawList &list, const ui::Type &type, FactIcon icon, float cx, float cy,
               float size, ui::Color ink)
{
    (void)type;
    const float k = size / 40.0f;
    const float t = 2.4f * k;
    const auto line = [&](float x1, float y1, float x2, float y2, float w = 0.0f)
    { list.line(cx + x1 * k, cy + y1 * k, cx + x2 * k, cy + y2 * k, w > 0 ? w * k : t, ink); };
    const auto box = [&](float x, float y, float w, float h, float radius)
    {
        list.bordered_rect({cx + x * k, cy + y * k, w * k, h * k}, radius * k, ui::Color{0, 0, 0, 0}, t, ink);
    };
    const auto dot = [&](float x, float y, float r) { list.circle(cx + x * k, cy + y * k, r * k, ink); };
    // An elliptical arc as a polyline, angles in radians from the right, clockwise.
    const auto arc = [&](float x, float y, float rx, float ry, float from, float to)
    {
        constexpr int kSteps = 20;
        float px = x + rx * std::cos(from), py = y + ry * std::sin(from);
        for (int i = 1; i <= kSteps; ++i)
        {
            const float a = from + (to - from) * static_cast<float>(i) / kSteps;
            const float nx = x + rx * std::cos(a), ny = y + ry * std::sin(a);
            line(px, py, nx, ny);
            px = nx;
            py = ny;
        }
    };
    constexpr float kPi = 3.14159265f;
    switch (icon)
    {
    case FactIcon::platform:
    case FactIcon::platform4:
        // The four PlayStation shapes: triangle, circle, square and cross.
        line(-9, -15, -3, -5);
        line(-3, -5, -15, -5);
        line(-15, -5, -9, -15);
        list.ring(cx + 8 * k, cy - 10 * k, 5.5f * k, t, ink);
        box(-14.5f, 3, 11, 11, 2.5f);
        line(3, 3, 14, 14);
        line(14, 3, 3, 14);
        break;
    case FactIcon::genre:
    {
        // A game controller, outlined; the d-pad and four buttons inside.
        static const float kBody[] = {
            18.0f,5.0f, 17.7f,2.4f, 17.3f,-0.2f, 16.8f,-2.6f, 16.0f,-5.1f, 14.9f,-7.7f, 13.6f,-9.8f, 11.7f,-11.9f, 9.6f,-13.3f, 6.9f,-13.8f, 4.3f,-13.4f, 2.0f,-12.0f, 0.0f,-11.0f, -2.7f,-12.5f, -4.9f,-13.6f, -7.7f,-13.8f, -10.2f,-13.0f, -12.2f,-11.4f, -13.8f,-9.5f, -15.1f,-7.2f, -16.1f,-4.7f, -16.9f,-2.0f, -17.4f,0.5f, -17.8f,3.2f, -18.0f,5.8f, -17.8f,8.5f, -16.6f,10.8f, -14.5f,12.3f, -11.9f,12.6f, -9.6f,11.7f, -7.4f,9.9f, -5.7f,7.9f, -4.1f,5.8f, -2.2f,4.0f, 0.4f,3.3f, 2.6f,4.3f, 4.5f,6.2f, 6.2f,8.5f, 8.0f,10.4f, 10.1f,11.9f, 12.5f,12.7f, 15.0f,12.1f, 16.9f,10.4f, 17.9f,8.0f};
        constexpr int kCount = static_cast<int>(sizeof(kBody) / sizeof(kBody[0])) / 2;
        for (int i = 0; i < kCount; ++i)
        {
            const int j = (i + 1) % kCount;
            line(kBody[i * 2], kBody[i * 2 + 1], kBody[j * 2], kBody[j * 2 + 1]);
        }
        line(-12.2f, -2.3f, -4.6f, -2.3f, 2.6f);
        line(-8.4f, -6.1f, -8.4f, 1.5f, 2.6f);
        dot(8.3f, -5.6f, 1.4f);
        dot(8.3f, 1.7f, 1.4f);
        dot(11.9f, -2.0f, 1.4f);
        dot(4.6f, -2.0f, 1.4f);
        break;
    }
    case FactIcon::calendar:
        box(-14, -12, 28, 26, 5);
        line(-14, -4, 14, -4, 2.2f);
        line(-7, -16, -7, -9);
        line(7, -16, 7, -9);
        for (int i = 0; i < 3; ++i) dot(-7.0f + 7.0f * static_cast<float>(i), 5, 1.4f);
        break;
    case FactIcon::publisher:
    {
        dot(0, -6, 6);
        float xy[34];
        for (int i = 0; i < 17; ++i)
        {
            const float a = kPi + kPi * static_cast<float>(i) / 16.0f;
            xy[i * 2] = cx + 13.0f * k * std::cos(a);
            xy[i * 2 + 1] = cy + 14.0f * k + 13.0f * k * std::sin(a);
        }
        list.polygon(xy, 17, ink);
        break;
    }
    case FactIcon::download:
        line(0, -14, 0, 4, 2.6f);
        line(-7, -3, 0, 4, 2.6f);
        line(7, -3, 0, 4, 2.6f);
        line(-14, 4, -14, 13, 2.6f);
        line(-14, 13, 14, 13, 2.6f);
        line(14, 13, 14, 4, 2.6f);
        break;
    case FactIcon::disk:
        ui::icon_storage(list, cx, cy, size, ink);
        break;
    case FactIcon::globe:
        // The globe of the Language setting: the rim, two meridians that stop short of the
        // poles and two parallels, with finer inner strokes.
        list.ring(cx, cy, 15 * k, t, ink);
        arc(0, 0, 5.4f, 15, -0.5f * kPi + 0.45f, 0.5f * kPi - 0.45f);
        arc(0, 0, 5.4f, 15, 0.5f * kPi + 0.45f, 1.5f * kPi - 0.45f);
        line(-13.6f, -4.5f, 13.6f, -4.5f, 2.0f);
        line(-13.6f, 4.5f, 13.6f, 4.5f, 2.0f);
        break;
    case FactIcon::version:
        line(-14, -3, -3, -14);
        line(-3, -14, 14, -14);
        line(14, -14, 14, 3);
        line(14, 3, 3, 14);
        line(3, 14, -14, -3);
        dot(7, -7, 2);
        break;
    case FactIcon::format:
        line(0, -14, 14, -7);
        line(14, -7, 14, 7);
        line(14, 7, 0, 14);
        line(0, 14, -14, 7);
        line(-14, 7, -14, -7);
        line(-14, -7, 0, -14);
        line(-14, -7, 0, 0, 2.2f);
        line(0, 0, 14, -7, 2.2f);
        line(0, 0, 0, 14, 2.2f);
        break;
    case FactIcon::source:
        // A server: two stacked units with a light and a slot each.
        box(-16, -16, 32, 14, 5);
        box(-16, 2, 32, 14, 5);
        dot(-9, -9, 1.8f);
        dot(-9, 9, 1.8f);
        line(-2, -9, 9, -9, 2.0f);
        line(-2, 9, 9, 9, 2.0f);
        break;
    case FactIcon::title_id:
        box(-16, -11, 32, 22, 5);
        list.ring(cx - 8 * k, cy - 1 * k, 3.4f * k, 2.0f * k, ink);
        line(-13, 7, -3, 7, 2.0f);
        line(1, -4, 11, -4, 2.0f);
        line(1, 2, 9, 2, 2.0f);
        break;
    }
}

// Disk images (exFAT, FFPKG) from older catalogue entries land on the disk as
// they are; PKG releases are downloads.
FactIcon size_icon(const Release &release)
{
    std::string upper = release.format;
    for (char &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const bool disk_image = upper == "EXFAT" || upper == "FFPKG" || upper == "FFPFSC";
    return disk_image ? FactIcon::disk : FactIcon::download;
}

struct Fact { FactIcon icon; std::string label; std::string value; };

// "Shooter / Arcade" as "Shooter, Arcade", each name in the language of the interface.
std::string genre_list(const std::string &genres, std::size_t most = 0)
{
    std::string out;
    std::size_t from = 0, count = 0;
    while (from < genres.size() && (most == 0 || count < most))
    {
        std::size_t to = genres.find(" / ", from);
        if (to == std::string::npos) to = genres.size();
        const std::string one = genres.substr(from, to - from);
        if (!one.empty()) { out += (out.empty() ? "" : ", ") + i18n::genre(one); ++count; }
        from = to + 3;
    }
    return out;
}
// "90.8" as "91/100".
std::string rating_text(const std::string &rating)
{
    if (rating.empty()) return {};
    char *end = nullptr;
    const double value = std::strtod(rating.c_str(), &end);
    if (end == rating.c_str() || value <= 0.0 || value > 100.0) return {};
    return std::to_string(static_cast<int>(value + 0.5)) + "/100";
}
std::string modes_text(const std::string &modes)
{
    std::string out;
    for (std::size_t from = 0; from < modes.size();)
    {
        std::size_t to = modes.find(" / ", from);
        if (to == std::string::npos) to = modes.size();
        out += (out.empty() ? "" : ", ") + modes.substr(from, to - from);
        from = to + 3;
    }
    return out;
}

// The facts of About this game, in every look, each with its badge.
std::vector<Fact> about_facts(const Game &game, const Release &release)
{
    std::vector<Fact> facts;
    if (!game.developers.empty()) facts.push_back({FactIcon::publisher, tr("Developer"), game.developers});
    const std::string &publishers = game.publishers.empty() ? game.publisher : game.publishers;
    if (!publishers.empty()) facts.push_back({FactIcon::publisher, tr("Publisher"), publishers});
    if (!game.release_date.empty()) facts.push_back({FactIcon::calendar, tr("Release date"), format_date(game.release_date)});
    const std::string genres = genre_list(game.genres.empty() ? game.genre : game.genres);
    if (!genres.empty()) facts.push_back({FactIcon::genre, tr("Genre"), genres});
    if (!game.modes.empty()) facts.push_back({FactIcon::platform, tr("Modes"), modes_text(game.modes)});
    if (!rating_text(game.rating).empty()) facts.push_back({FactIcon::version, tr("Rating"), rating_text(game.rating)});
    facts.push_back({FactIcon::title_id, tr("Title ID"), release.title_id});
    if (!release.version.empty()) facts.push_back({FactIcon::version, tr("Version"), release.version});
    if (!release.region.empty()) facts.push_back({FactIcon::globe, tr("Region"), release.region});
    facts.push_back({size_icon(release), tr("Download size"), format_bytes(release.size_bytes)});
    return facts;
}

} // namespace

// Who made a game and how it plays, as label/value pairs; only what the server knows.
std::vector<std::pair<std::string, std::string>> game_info_pairs(const Game &game)
{
    std::vector<std::pair<std::string, std::string>> info;
    if (!game.developers.empty()) info.push_back({tr("Developer"), game.developers});
    const std::string &makers = game.publishers.empty() ? game.publisher : game.publishers;
    if (!makers.empty() && makers != game.developers) info.push_back({tr("Publisher"), makers});
    const std::string kinds = genre_list(game.genres.empty() ? game.genre : game.genres, 3);
    if (!kinds.empty()) info.push_back({tr("Genre"), kinds});
    if (!game.modes.empty()) info.push_back({tr("Modes"), modes_text(game.modes)});
    if (!rating_text(game.rating).empty()) info.push_back({tr("Rating"), rating_text(game.rating)});
    return info;
}

namespace
{

std::string primary_label(const Release &, bool again, bool waiting,
                         const CollectionState &collection, const Snapshot &state)
{
    if (!state.paired) return tr("Opening console session\xE2\x80\xA6");
    if (waiting) return tr("Please wait\xE2\x80\xA6");
    if (!again && collection.job != nullptr) return tr("View download");
    if (!again && collection.kind == CollectionState::Kind::library && collection.library != nullptr)
        return tr("View in Library");
    return collection.job != nullptr || again ? tr("Download again") : tr("Download to PS5");
}
std::string heading(std::string value)
{
    // Preserve UTF-8; uppercase ASCII just as the browser's title treatment.
    for (char &c : value) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    return value;
}
// What to do on a provider's page, as the Store's sheet lists it.
std::vector<std::string> provider_steps(const Release &release)
{
    if (release.source_id == "vikingfile") return {
        tr("First, choose your drive and select {button}.", {{"button", tr("Download to PS5")}}),
        tr("The service uses your Vikingfile sign-in when requesting download links. If verification is needed, its page opens."),
        tr("Complete verification if shown, then wait. The service will check the generated download link automatically."),
        tr("The service returns automatically when the file is ready. Follow progress in Downloads.")};
    return {tr("1. Select Open {provider} on PS5. Your selected game and drive are kept.", {{"provider", release.provider}}),
            release.source_id == "akirabox" || release.source_id == "vikingfile"
                ? std::string(tr("Complete verification if shown, then wait. The service will check the generated download link automatically."))
            : release.source_id == "datanodes"
                ? std::string(tr("Scroll to the bottom, select Continue to Download, then Free Download. Wait for the countdown and select Start Download."))
                : tr("2. On {provider}, complete any verification and select Download.", {{"provider", release.provider}}),
            release.source_id == "akirabox" || release.source_id == "vikingfile"
                ? tr("The service returns automatically when the file is ready. Follow progress in Downloads.")
                : tr("3. Return to the app. The service checks the file and adds it to Downloads.")};
}
}

static std::string download_notes(const Release &release, const std::vector<LibraryGame> &library)
{
    const auto requirements = addon_requirements(release, library);
    return requirements + (requirements.empty() || release.notes.empty() ? "" : "\n") + release.notes;
}
int GamePage::addon_count() const {
    const auto &addons=ctx_.store.state().addons;
    return static_cast<int>(std::count_if(addons.begin(), addons.end(), [this](const Game &g){return g.base_game_id==game_id_;}));
}
std::string GamePage::addon_label() const {return tr("Add-ons ({count})", {{"count", i18n::count(addon_count())}});}

GamePage::GamePage(Context &context) : Screen(context) {}

void GamePage::open(const std::string &game_id)
{
    game_id_ = game_id;
    cn_zone_ = CnZone::buttons;
    cn_view_ = CnView::main;
    cn_sheet_ = false;
    cn_scroll_ = 0.0f;
    for (int &at : cn_at_)
        at = 0;
    option_ = focus_ = 0;
    sheet_ = Sheet::none;
    download_again_ = waiting_ = all_ = false;
    error_.clear();
    page_scroll_.snap(0);
    sheet_scroll_.snap(0);
    action_serial_ = ctx_.store.action().serial;
    favourite_serial_ = ctx_.store.favourite_action().serial;
    const auto &state = ctx_.store.state();
    const int at = default_drive(state.drives, state.system.preferred_storage);
    drive_id_ = at >= 0 ? state.drives[static_cast<std::size_t>(at)].id : std::string();
}

void GamePage::show_about()
{
    // The sheet opens on About.
    cn_view_ = CnView::about;
}

const Drive *GamePage::drive() const
{
    const auto &state = ctx_.store.state();
    for (const auto &d : state.drives) if (d.id == drive_id_) return &d;
    // A disconnected destination must be chosen explicitly, never substituted.
    if (!drive_id_.empty()) return nullptr;
    const int at = default_drive(state.drives, state.system.preferred_storage);
    return at >= 0 ? &state.drives[static_cast<std::size_t>(at)] : nullptr;
}

bool GamePage::choosing(const Game &game) const
{
    return is_pack(game) && game.releases.size() > 1 && ctx_.store.state().paired;
}

GamePage::Offer GamePage::offer(const Release &release) const
{
    const auto &state = ctx_.store.state();
    Offer out;
    out.collection = release_state(release, state.jobs, state.library_games());
    out.show_download = download_again_ || out.collection.kind == CollectionState::Kind::none ||
                        out.collection.kind == CollectionState::Kind::related;
    out.drive = drive();
    if (out.drive != nullptr) out.plan = plan_space(release, *out.drive, state.jobs);
    return out;
}

bool GamePage::primary_enabled(const Release &, const Offer &now) const
{
    const auto &state = ctx_.store.state();
    if (!state.paired || waiting_) return false;
    if (!now.show_download) return true;
    return now.drive != nullptr && now.plan.enough && state.system.platform != "desktop";
}

// One measured layout supplies drawing, focus and scroll bounds. No notes are truncated.
GamePage::Layout GamePage::compose(hui::gfx::DrawList *list, Sheet sheet, bool focused) const
{
    Layout out;
    const auto &state = ctx_.store.state();
    const auto &type = ctx_.type;
    const Game *game = state.game(game_id_);
    if (game == nullptr || game->releases.empty()) return out;
    const int selected = std::clamp(option_, 0, static_cast<int>(game->releases.size()) - 1);
    const auto &release = game->releases[static_cast<std::size_t>(selected)];
    const Offer now = offer(release);
    const auto paragraph = [&](const std::string &text, float x, float &y, float width,
                               float size = 22.0f, ui::Color ink = ui::color::text2)
    {
        if (text.empty()) return;
        const auto lines = type.regular.font->wrap(text, size, width);
        if (list) ui::paragraph(*list, type.regular, text, x, y + size, size, width, size * 1.45f,
                               ink, static_cast<int>(lines.size()));
        y += size * 1.45f * static_cast<float>(lines.size());
    };
    const auto control = [&](Slot slot, int index, ui::Rect r, const std::string &label,
                             bool enabled = true, bool fixed = false, bool primary = false)
    {
        const float focus = focused && static_cast<int>(out.controls.size()) == focus_ ? 1.0f : 0.0f;
        out.controls.push_back({slot, index, r, enabled, fixed});
        if (list && !fixed)
        {
            ui::button(*list, type, r, label, primary ? ui::ButtonKind::light : ui::ButtonKind::secondary,
                       focus, enabled, 23);
        }
        return focus;
    };
    const auto card = [&](Slot slot, int index, float x, float y, float width,
                          const std::string &title, const std::string &detail,
                          bool checked, bool enabled = true)
    {
        const float text_width = width - 110;
        const float title_height = 27 * 1.3f * static_cast<float>(type.medium.font->wrap(title, 27, text_width).size());
        const float detail_height = detail.empty() ? 0 : 21 * 1.45f * static_cast<float>(type.regular.font->wrap(detail, 21, text_width).size());
        const float height = std::max(112.0f, 38 + title_height + detail_height);
        const ui::Rect r{x, y, width, height};
        const float focus = focused && static_cast<int>(out.controls.size()) == focus_ ? 1.0f : 0.0f;
        out.controls.push_back({slot, index, r, enabled, false});
        if (list)
        {
            ui::focus_ring(*list, r, 20, focus);
            ui::surface(*list, r, 20, checked ? ui::color::field_open : ui::color::field);
            list->push_opacity(enabled ? 1 : 0.4f);
            if (checked)
            {
                list->circle(x + 34, y + 44, 15, ui::color::text);
                ui::icon_check(*list, x + 34, y + 44, 18, ui::color::night1);
            }
            else list->ring(x + 34, y + 44, 14, 1, ui::color::text3);
            ui::paragraph(*list, type.medium, title, x + 68, y + 47, 27, text_width, 35, ui::color::text, 999);
            if (!detail.empty())
                ui::paragraph(*list, type.regular, detail, x + 68, y + 35 + title_height, 21,
                              text_width, 30.45f, ui::color::text2, 999);
            list->pop_opacity();
        }
        return height;
    };
    const auto budget = [&](float x, float &y, float width)
    {
        if (now.drive == nullptr) return;
        const std::pair<std::string, std::string> cells[] = {
            {tr("Free now"), format_bytes(now.drive->free_bytes)},
            {tr("Unfinished downloads"), format_bytes(now.drive->pending_bytes)},
            {now.plan.planned ? tr("After your queue") : tr("After queue + this download"),
             now.plan.after < 0 ? tr("{size} short", {{"size",format_bytes(-now.plan.after)}}) : format_bytes(now.plan.after)}};
        for (const auto &cell : cells)
        {
            if (list)
            {
                ui::text_fit(*list, type.regular, cell.first, x, y + 22, 20, width - 230, ui::color::text2);
                ui::text(*list, type.medium, cell.second, x + width, y + 22, 21, ui::color::text, ui::Align::right);
            }
            y += 40;
        }
    };
    if (sheet == Sheet::none)
    {
        const std::string title = heading(game->title);
        const float size = game->title.size() > 34 ? 68.0f : 92.0f;
        const float width = 960;
        float y = 185;
        // Screenshots published by a Géode server: up to three small tiles, bottom right.
        if (list && release.screenshots > 0)
        {
            const int shown = std::min(release.screenshots, 3);
            const float tile_w = 224.0f, tile_h = 126.0f, gap = 16.0f;
            const float first_x = 1820.0f - static_cast<float>(shown) * tile_w - static_cast<float>(shown - 1) * gap;
            for (int i = 0; i < shown; ++i)
            {
                const ui::Rect tile{first_x + static_cast<float>(i) * (tile_w + gap), 770.0f, tile_w, tile_h};
                const api::ArtKind kind = api::shot_kind(i);
                list->rounded_rect(tile, ui::kArtRadius, ui::color::glass);
                const Artwork *shot = ctx_.art.get(game->id, kind);
                if (shot != nullptr)
                    ui::image_cover(*list, shot->texture, shot->width, shot->height, tile, ui::Color::rgb(0xffffff), ui::kArtRadius);
                list->bordered_rect(tile, ui::kArtRadius, ui::Color{0, 0, 0, 0}, 1, ui::color::line);
            }
        }
        if (!game->addon_id.empty() && !game->base_title.empty())
        {
            paragraph(game->base_title, kLeft, y, width, 26, ui::color::text);
            y += 12;
        }
        const auto lines = type.medium.font->wrap(title, size, width);
        if (list) ui::paragraph(*list, type.medium, title, kLeft, y + size * 0.85f, size,
                               width, size * 1.04f, ui::color::text, static_cast<int>(lines.size()));
        y += static_cast<float>(lines.size()) * size * 1.04f + 25;
        paragraph(game->tagline, kLeft, y, width, 25, ui::color::text);
        if (!game->tagline.empty()) y += 15;
        paragraph(game->description, kLeft, y, std::min(width, type.regular.measure("0", 22) * 54), 22);
        y += 24;
        // Server, format, size and platform as pills, each with its badge.
        {
            const struct { FactIcon icon; std::string text; } pills[] = {
                {FactIcon::version, rating_text(game->rating)},
                {FactIcon::format, release.version},
                {size_icon(release), format_bytes(release.size_bytes)},
                {release.platform == "ps4" ? FactIcon::platform4 : FactIcon::platform, release.platform == "ps4" ? "PS4" : "PS5"}};
            float px = kLeft, py = y + 6;
            for (const auto &pill : pills)
            {
                if (pill.text.empty()) continue;
                const float text_w = type.medium.measure(pill.text, 23);
                const float w = 22 + 32 + 12 + text_w + 28;
                if (px > kLeft && px + w > kLeft + 1000) { px = kLeft; py += 76; }
                if (list)
                {
                    const ui::Rect r{px, py, w, 64};
                    list->rounded_rect(r, 32, ui::Color::rgb(0xffffff, 0.157f));
                    list->bordered_rect(r, 32, ui::Color{0, 0, 0, 0}, 1, ui::color::text.with_alpha(0.35f));
                    fact_icon(*list, type, pill.icon, px + 22 + 16, r.cy(), 36, ui::color::text);
                    ui::text(*list, type.medium, pill.text, px + 22 + 32 + 12, r.cy() + 8, 23, ui::color::text);
                }
                px += w + 12;
            }
            y = py + 64 + 18;
        }
        std::string meta;
        meta = genre_list(game->genres.empty() ? game->genre : game->genres, 3);
        if (!game->release_date.empty()) meta += (meta.empty() ? "" : " \xC2\xB7 ") + game->release_date.substr(0, 4);
        paragraph(meta, kLeft, y, width, 22);
        y = std::max(830.0f, y + 60);
        const std::string label = primary_label(release, download_again_, waiting_, now.collection, state);
        const float button_width = std::clamp(type.medium.measure(label, 23) + 76, 460.0f, 800.0f);
        control(Slot::primary, 0, {kLeft,y,button_width,88}, label, !waiting_, false, true);
        for (int i=game->addon_id.empty() ? 0 : 1;i<2;++i)
        {
            const ui::Rect r{kLeft + button_width + 24 + (i - (game->addon_id.empty() ? 0 : 1)) * 108.0f,y,88,88};
            const Slot slot = i == 0 ? Slot::favourite : Slot::about;
            const float focus = control(slot,0,r,"",!waiting_);
            if (list)
            {
                list->bordered_rect(r,44,ui::Color{0,0,0,0},1,ui::color::text.with_alpha(0.35f));
                if (i == 0) icons::draw(*list, state.favourite(game->id) ? icons::Icon::heart_fill : icons::Icon::heart, r.cx(),r.cy(),36,ui::color::text);
                else for (int d=-1;d<=1;++d) list->circle(r.cx()+d*12,r.cy(),3,ui::color::text);
                if (focus > 0)
                    ui::text(*list,type.regular,i == 0 ? (state.favourite(game->id) ? tr("Saved to favourites") : tr("Add to favourites")) : tr("About this game"),
                             r.cx(),y+123,18,ui::color::text2,ui::Align::center);
            }
        }
        y += 140;
        if (addon_count() > 0) { control(Slot::addons,0,{kLeft,y,460,70},addon_label()); y += 90; }
        paragraph(addon_requirements(release, ctx_.store.state().library_games()),kLeft,y,1000,21);
        paragraph(error_,kLeft,y,1000,21);
        out.end = y;
        return out;
    }
    // Header/footer controls are fixed; all body content can scroll independently.
    control(Slot::back,0,{116,350,120,50},tr("Back"),true,true);
    control(Slot::close,0,{1730,350,66,50},tr("Close"),true,true);
    float y = 0;
    if (sheet == Sheet::downloads)
    {
        const float width = 554;
        const auto setting = [&](Slot slot,FactIcon icon,float x,const std::string &label,const std::string &value,const std::string &note)
        {
            const ui::Rect r{x,0,width,128};
            const float f = focused && static_cast<int>(out.controls.size()) == focus_ ? 1 : 0;
            out.controls.push_back({slot,0,r,!waiting_,false});
            if (list)
            {
                ui::focus_ring(*list,r,20,f);ui::surface(*list,r,20,ui::color::field);
                // The badge of the setting, as on the download options before.
                list->circle(x+50,64,24,ui::Color::rgb(0xffffff,0.14f));
                fact_icon(*list,type,icon,x+50,64,30,ui::color::text);
                ui::text(*list,type.regular,label,x+92,36,21,ui::color::text2);
                ui::text_fit(*list,type.medium,value,x+92,76,26,width-131,ui::color::text);
                ui::text_fit(*list,type.regular,note,x+92,108,20,width-151,ui::color::text2);
                const float cx = x + width - 30;
                list->line(cx-4,57,cx+3,64,2,ui::color::text2);
                list->line(cx+3,64,cx-4,71,2,ui::color::text2);
            }
        };
        if (now.show_download)
        {
            setting(Slot::drive,FactIcon::disk,116,tr("Save to"),now.drive ? i18n::place(now.drive->label) : tr("Select storage"),
                    now.drive ? tr("{size} free",{{"size",format_bytes(now.drive->free_bytes)}}) : "");
        }
        y=162;
        const float width_notes=1040;
        if (!firmware_warning(release, state.system.firmware).empty()) {
            paragraph(firmware_warning(release, state.system.firmware),116,y,width_notes,20,ui::color::text); y+=16;
        }
        if (!download_notes(release, ctx_.store.state().library_games()).empty()) { paragraph(download_notes(release, ctx_.store.state().library_games()),116,y,width_notes,20); y+=16; }
        if (now.collection.library)
        {
            paragraph(now.collection.kind == CollectionState::Kind::related
                ? tr("A related copy is in Library. Its format, filename or version does not confirm a match for this option.")
                : tr("In your Library on {location}.",{{"location",i18n::place(now.collection.library->location)}}),116,y,width_notes);
            y+=16;
            if (now.collection.kind == CollectionState::Kind::related)
            { control(Slot::related,0,{116,y,450,58},tr("View related copy"));y+=80; }
        }
        if (!download_again_ && (now.collection.kind == CollectionState::Kind::library ||
            (now.collection.job && now.collection.job->status == "complete")))
        { control(Slot::again,0,{116,y,450,58},tr("Download another copy"));y+=80; }
        if (now.collection.job && now.collection.job->status == "complete")
        { paragraph(tr("Download history records a completed transfer. Find it in Library to check its current location."),116,y,width_notes,20);y+=16; }
        if (now.show_download && (!now.drive || !now.plan.enough))
        {
            paragraph(!now.drive ? tr("Connect a writable drive to your PS5.") :
                tr("Not enough space after unfinished downloads. Free space or cancel an item in Downloads."),116,y,width_notes);
            y+=16;
        }
        paragraph(error_,116,y,width_notes);
        control(Slot::primary,0,{1252,842,554,84},"",primary_enabled(release,now),true,true);
    }
    else if (sheet == Sheet::source)
    {
        paragraph(game->releases.size()>1 ? tr("Choose a source and format for this game.") : tr("Available from your enabled sources."),116,y,1650);y+=22;
        const bool pack=is_pack(*game);
        if (choosing(*game) && now.drive)
        {
            double total=0;
            for (const auto &r:game->releases) total+=r.size_bytes;
            y+=card(Slot::install_all,0,116,y,1690,tr("Install all ({count})",{{"count",std::to_string(game->releases.size())}}),
                    format_bytes(total),all_,!waiting_)+18;
        }
        for (int i=0;i<static_cast<int>(game->releases.size());++i)
        {
            const auto &r=game->releases[static_cast<std::size_t>(i)];
            const auto presence=release_state(r,state.jobs,state.library_games());
            std::string detail=r.title_id + (r.version.empty()?"":" \xC2\xB7 v"+r.version) + " \xC2\xB7 " + format_bytes(r.size_bytes);
            if (!r.region.empty()) detail += " \xC2\xB7 " + r.region;
            if (presence.label) detail += " \xC2\xB7 " + std::string(presence.label);
            if (!firmware_label(r).empty()) detail += " \xC2\xB7 " + firmware_label(r);
            y+=card(Slot::choice,i,116,y,1690,pack && !r.filename.empty() ? r.filename : r.provider+" \xC2\xB7 "+format_label(r),detail,!all_ && i==selected,!waiting_)+18;
        }
    }
    else if (sheet == Sheet::storage)
    {
        for(int i=0;i<static_cast<int>(state.drives.size());++i)
        {
            const auto &d=state.drives[static_cast<std::size_t>(i)];
            y+=card(Slot::choice,i,116,y,1690,i18n::place(d.label),tr("{size} free",{{"size",format_bytes(d.free_bytes)}})+"\n"+
                    tr("Saves to {path}",{{"path",d.path}}),now.drive && d.id==now.drive->id,!waiting_)+18;
        }
        if (state.drives.empty()) paragraph(tr("Connect a writable drive to your PS5."),116,y,1690);
        y+=12;budget(116,y,1690);
        if (now.drive && list)
            ui::progress_bar(*list,{116,y,1690,10},now.drive->total_bytes>0 ? static_cast<float>(1-now.drive->free_bytes/now.drive->total_bytes) : 0,ui::color::text);
        y+=34;
        paragraph(tr("Estimates include paused and failed downloads. Other apps can change free space."),116,y,1690,20);
    }
    else if (sheet == Sheet::about)
    {
        paragraph(game->description,116,y,1650,25);y+=30;
        const std::vector<Fact> facts=about_facts(*game,release);
        for(std::size_t first=0;first<facts.size();first+=3)
        {
            float bottom=y;
            for(std::size_t i=first;i<std::min(first+3,facts.size());++i)
            {
                const float x=116+static_cast<float>(i-first)*568;
                float fy=y;
                if(list)
                {
                    list->circle(x+26,fy+22,24,ui::Color::rgb(0xffffff,0.14f));
                    fact_icon(*list,type,facts[i].icon,x+26,fy+22,30,ui::color::text);
                }
                paragraph(facts[i].label,x+68,fy,452,19,ui::color::text3);fy+=10;
                paragraph(facts[i].value,x+68,fy,452,24,ui::color::text);
                bottom=std::max(bottom,fy+12);
            }
            y=bottom+35;
        }
        paragraph(tr("Saves a file to your console. Installation and launching are separate."),116,y,1690,20);
    }
    out.end=y+20;
    return out;
}

void GamePage::show_sheet(Sheet sheet, Slot preferred, int index)
{
    sheet_=sheet;
    sheet_scroll_.snap(0);
    const auto where=compose(nullptr,sheet,false);
    focus_=0;
    for(std::size_t i=0;i<where.controls.size();++i)
        if(where.controls[i].slot==preferred && where.controls[i].index==index && where.controls[i].enabled)
        {focus_=static_cast<int>(i);return;}
    for(std::size_t i=0;i<where.controls.size();++i)
        if(where.controls[i].enabled && where.controls[i].slot!=Slot::back && where.controls[i].slot!=Slot::close)
        {focus_=static_cast<int>(i);return;}
}
void GamePage::back_sheet()
{
    const auto previous=sheet_;
    if(previous==Sheet::source)show_sheet(Sheet::downloads,Slot::source);
    else if(previous==Sheet::storage)show_sheet(Sheet::downloads,Slot::drive);
    else show_sheet(Sheet::none,previous==Sheet::about?Slot::about:Slot::primary);
}

Intent GamePage::activate(const Control &control,const Game &game,const Release &release,
                          const Offer &now,Feedback &feedback)
{
    Intent intent;
    const auto &state=ctx_.store.state();
    if(!control.enabled)return intent;
    feedback.play(hui::audio::Cue::select);
    switch(control.slot)
    {
    case Slot::reading: break;
    case Slot::back: back_sheet();break;
    case Slot::close: show_sheet(Sheet::none,sheet_==Sheet::about?Slot::about:Slot::primary);break;
    case Slot::addons: intent.kind=Intent::Kind::open_addons; intent.id=game.id; break;
    case Slot::favourite:
        if(game.addon_id.empty() && state.paired && !ctx_.store.favourite_action().busy)ctx_.store.set_favourite(game.id,!state.favourite(game.id));
        break;
    case Slot::about: show_sheet(Sheet::about,Slot::back);break;
    case Slot::source: show_sheet(Sheet::source,Slot::choice,option_);break;
    case Slot::drive:
    {
        int at=0;
        for(std::size_t i=0;i<state.drives.size();++i)if(now.drive && now.drive->id==state.drives[i].id)at=static_cast<int>(i);
        show_sheet(Sheet::storage,Slot::choice,at);break;
    }
    case Slot::choice:
        if(sheet_==Sheet::source)
        {
            if(all_||option_!=control.index){option_=control.index;all_=false;download_again_=false;}
        }
        else if(sheet_==Sheet::storage)drive_id_=state.drives[static_cast<std::size_t>(control.index)].id;
        error_.clear();back_sheet();break;
    case Slot::install_all: all_=true;error_.clear();back_sheet();break;
    case Slot::again:
        download_again_=true;error_.clear();
        if(primary_enabled(release,now) && now.drive)
        {waiting_=true;action_serial_=ctx_.store.action().serial;ctx_.store.download(release.id,now.drive->id);}
        break;
    case Slot::related:
        if(now.collection.library)
        {intent.kind=Intent::Kind::show_library;intent.id=now.collection.library->title_id;intent.detail=now.collection.library->source_key;}
        break;
    case Slot::primary:
        // Opening/reviewing a sheet never executes these actions.
        if(!primary_enabled(release,now))break;
        if(all_ && choosing(game))
        {
            error_.clear();
            int queued=0;
            for(const auto &r:game.releases)
            {
                bool taken=false;
                for(const auto &job:state.jobs)
                    if(job.release_id==r.id && job.storage_id==now.drive->id && job.status!="error" && job.status!="cancelled")taken=true;
                if(taken)continue;
                if(!queued){waiting_=true;action_serial_=ctx_.store.action().serial;}
                ctx_.store.download(r.id,now.drive->id);
                ++queued;
            }
            if(!queued)intent.toast=tr("Download requested from the console.");
            break;
        }
        if(!download_again_ && now.collection.job)
        {intent.kind=Intent::Kind::show_job;intent.id=now.collection.job->id;}
        else if(!download_again_ && now.collection.kind==CollectionState::Kind::library && now.collection.library)
        {intent.kind=Intent::Kind::show_library;intent.id=now.collection.library->title_id;intent.detail=now.collection.library->source_key;}
        else
        {
            error_.clear();waiting_=true;action_serial_=ctx_.store.action().serial;
            ctx_.store.download(release.id,now.drive->id);
        }
        break;
    }
    return intent;
}

Intent GamePage::update(const InputFrame &input,float dt,Feedback &feedback,bool focused)
{
    return update_cinema(input, dt, feedback, focused);
}

void GamePage::draw(Frame &frame,bool) const
{
    draw_cinema(frame);
    if (waiting_)
    {
        // The download was asked for and the console has not taken it yet: a veil, a spinner and a line, until it has.
        hui::gfx::DrawList &list = frame.scene;
        list.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, ui::color::night0.with_alpha(0.94f));
        cn::spinner(ctx_, list, 960.0f, 470.0f, 92.0f, 8.0f);
        ui::text(list, ctx_.type.light, tr("Download getting ready\xE2\x80\xA6"), 960.0f, 612.0f, 46.0f, ui::Color::rgb(0xffffff),
                 ui::Align::center);
    }
}
std::vector<hui::ui::Hint> GamePage::hints() const
{
    return cinema_hints();
}


std::vector<std::string> GamePage::situation(const Release &release, const Offer &now) const
{
    // What the page says about this option: its format, the delivery, where
    // a copy already is, the drive, and an error.
    const auto &state = ctx_.store.state();
    std::vector<std::string> notes;
    if (const std::string warning = firmware_warning(release, state.system.firmware); !warning.empty())
        notes.push_back(warning);
    if (now.collection.library != nullptr)
        notes.push_back(now.collection.kind == CollectionState::Kind::related
                            ? tr("A related copy is in Library. Its format, filename or version does not confirm a match for this option.")
                            : tr("In your Library on {location}.", {{"location", i18n::place(now.collection.library->location)}}));
    if (now.collection.job != nullptr && now.collection.job->status == "complete")
        notes.push_back(tr("Download history records a completed transfer. Find it in Library to check its current location."));
    if (now.show_download && (now.drive == nullptr || !now.plan.enough))
        notes.push_back(now.drive == nullptr ? tr("Connect a writable drive to your PS5.")
                                             : tr("Not enough space after unfinished downloads. Free space or cancel an item in Downloads."));
    if (!error_.empty())
        notes.push_back(error_);
    return notes;
}

bool GamePage::follow(Intent &intent)
{
    // A download that was asked for, and a favourite: their results.
    if (waiting_ && ctx_.store.action().serial != action_serial_ && !ctx_.store.action().busy)
    {
        waiting_ = false;
        action_serial_ = ctx_.store.action().serial;
        if (ctx_.store.action().error.empty())
        {
            // Stay on the page: the download runs, a toast says so.
            intent.toast = tr("Download requested from the console.");
            return true;
        }
        error_ = ctx_.store.action().error;
    }
    if (ctx_.store.favourite_action().serial != favourite_serial_ && !ctx_.store.favourite_action().busy)
    {
        favourite_serial_ = ctx_.store.favourite_action().serial;
        if (!ctx_.store.favourite_action().error.empty())
            error_ = ctx_.store.favourite_action().error;
    }
    return false;
}

// ---------------------------------------------------------------- Cinema

std::vector<GamePage::CnButton> GamePage::cinema_buttons(bool extras) const
{
    // The page's buttons: the download, the heart, About and the provider's
    // notes; under them, what else this game offers. In the download's
    // sheet, only the button that starts it.
    std::vector<CnButton> out;
    const auto &state = ctx_.store.state();
    const Game *game = state.game(game_id_);
    if (game == nullptr || game->releases.empty())
        return out;
    const auto &release = game->releases[static_cast<std::size_t>(std::clamp(option_, 0, static_cast<int>(game->releases.size()) - 1))];
    const Offer now = offer(release);
    const bool steps = false; // only My NAS: no provider pages to walk through
    if (extras && cn_sheet_)
        return out;
    if (extras)
    {
        if (now.collection.kind == CollectionState::Kind::related && now.collection.library != nullptr)
            out.push_back({Slot::related, cn::button(tr("View related copy"), icons::Icon::books)});
        if (!download_again_ && (now.collection.kind == CollectionState::Kind::library ||
                                 (now.collection.job != nullptr && now.collection.job->status == "complete")))
            out.push_back({Slot::again, cn::button(tr("Download another copy"), icons::Icon::copy)});
        for (CnButton &b : out)
            b.look.small = true;
        return out;
    }
    cn::Button primary = cn::button(primary_label(release, download_again_, waiting_, now.collection, state),
                                    steps ? icons::Icon::send
                                    : !download_again_ && now.collection.kind == CollectionState::Kind::library ? icons::Icon::books
                                                                                                                : icons::Icon::down,
                                    true);
    primary.enabled = !waiting_ && (primary_enabled(release, now) || !now.show_download);
    if (!cn_sheet_ && now.show_download && state.paired)
    {
        // On the page, Download · size raises the sheet with its choices.
        primary = cn::button(release.size_bytes > 0.0 ? std::string(tr("Download")) + " \xC2\xB7 " + format_bytes(release.size_bytes)
                                                      : std::string(tr("Download")),
                             icons::Icon::down, true);
        primary.enabled = !waiting_;
    }
    out.push_back({Slot::primary, primary});
    if (cn_sheet_)
        return out;
    cn::Button heart;
    heart.has_icon = true;
    heart.icon = state.favourite(game->id) ? icons::Icon::heart_fill : icons::Icon::heart;
    heart.enabled = !waiting_ && state.paired;
    if (game->addon_id.empty()) out.push_back({Slot::favourite, heart});
    if (addon_count()>0) out.push_back({Slot::addons, cn::button(addon_label(), icons::Icon::grid)});
    out.push_back({Slot::about, cn::button(tr("About"), icons::Icon::info)});
    if (steps || !download_notes(release, ctx_.store.state().library_games()).empty())
        out.push_back({Slot::reading, cn::button(tr("Source notes"), icons::Icon::list)});
    return out;
}

int GamePage::cinema_count(CnZone zone) const
{
    const auto &state = ctx_.store.state();
    const Game *game = state.game(game_id_);
    if (game == nullptr || game->releases.empty())
        return 0;
    const auto &release = game->releases[static_cast<std::size_t>(std::clamp(option_, 0, static_cast<int>(game->releases.size()) - 1))];
    const Offer now = offer(release);
    // The cards are in the download's sheet only.
    if (!cn_sheet_ && zone != CnZone::buttons && zone != CnZone::extras)
        return 0;
    switch (zone)
    {
    case CnZone::buttons:
        return static_cast<int>(cinema_buttons(false).size());
    case CnZone::extras:
        return static_cast<int>(cinema_buttons(true).size());
    case CnZone::versions:
        return 0; // one .pkg per game: no version to choose
    default:
        return now.show_download ? static_cast<int>(state.drives.size()) : 0;
    }
}

Intent GamePage::update_cinema(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    (void)dt;
    Intent intent;
    const auto &state = ctx_.store.state();
    const Game *game = state.game(game_id_);
    if (game == nullptr || game->releases.empty())
    {
        if (focused && (input.is_pressed(Action::back) || input.is_pressed(Action::confirm)))
            intent.kind = Intent::Kind::close;
        return intent;
    }
    option_ = std::clamp(option_, 0, static_cast<int>(game->releases.size()) - 1);
    if (follow(intent) || !focused)
        return intent;
    const auto &release = game->releases[static_cast<std::size_t>(option_)];
    const auto run = [&](Slot slot, int index, Sheet context)
    {
        // A choice applies in its sheet's context, as the Store's sheets do.
        sheet_ = context;
        intent = activate({slot, index, {}, true, false}, *game, release, offer(release), feedback);
        sheet_ = Sheet::none;
    };
    if (cn_view_ != CnView::main)
    {
        if (input.is_pressed(Action::back))
        {
            cn_view_ = CnView::main;
            feedback.play(hui::audio::Cue::back);
        }
        else if (input.is_pressed(Action::menu))
        {
            cn_scroll_ = cn_scroll_ >= cn_scroll_end_ ? 0.0f : std::min(cn_scroll_ + 260.0f, cn_scroll_end_);
            feedback.play(hui::audio::Cue::focus);
        }
        return intent;
    }
    // Zones without anything to focus are skipped.
    if (cinema_count(cn_zone_) == 0)
        cn_zone_ = CnZone::buttons;
    int &at = cn_at_[static_cast<int>(cn_zone_)];
    at = std::clamp(at, 0, std::max(0, cinema_count(cn_zone_) - 1));
    const auto enter = [&](CnZone zone)
    {
        cn_zone_ = zone;
        // A row of choices starts on the chosen one.
        if (zone == CnZone::versions)
            cn_at_[static_cast<int>(zone)] = option_;
        else if (zone == CnZone::drives)
        {
            const Offer now = offer(release);
            for (int i = 0; i < static_cast<int>(state.drives.size()); ++i)
                if (now.drive != nullptr && state.drives[static_cast<std::size_t>(i)].id == now.drive->id)
                    cn_at_[static_cast<int>(zone)] = i;
        }
        feedback.play(hui::audio::Cue::focus);
    };
    const bool cards = cn_zone_ == CnZone::versions || cn_zone_ == CnZone::drives;
    if (cn_zone_ == CnZone::versions && input.nav != Direction::none &&
        ((input.nav == Direction::left && at % 2 == 1) || (input.nav == Direction::right && at % 2 == 0) ||
         (input.nav == Direction::up && at >= 2) || (input.nav == Direction::down && at + 2 < cinema_count(CnZone::versions))))
    {
        // The versions are two to a row.
        const int to = at + (input.nav == Direction::left ? -1 : input.nav == Direction::right ? 1 : input.nav == Direction::up ? -2 : 2);
        if (to >= 0 && to < cinema_count(CnZone::versions))
        {
            at = to;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::left || input.nav == Direction::right)
    {
        const int to = at + (input.nav == Direction::right ? 1 : -1);
        if (to >= 0 && to < cinema_count(cn_zone_))
        {
            at = to;
            feedback.play(hui::audio::Cue::focus);
        }
        else if (input.nav == Direction::right && !cards && cinema_count(CnZone::versions) > 0)
            enter(CnZone::versions);
        else if (input.nav == Direction::left && cards)
            enter(CnZone::buttons);
        else
            refuse(feedback, input);
    }
    else if (input.nav == Direction::up || input.nav == Direction::down)
    {
        const bool down = input.nav == Direction::down;
        CnZone to = cn_zone_;
        if (cn_zone_ == CnZone::buttons)
            to = down && cinema_count(CnZone::extras) > 0 ? CnZone::extras : cn_zone_;
        else if (cn_zone_ == CnZone::extras)
            to = down ? cn_zone_ : CnZone::buttons;
        else
        {
            // The card rows, top to bottom: versions, drives.
            static constexpr CnZone kRows[] = {CnZone::versions, CnZone::drives};
            int row = cn_zone_ == CnZone::versions ? 0 : 1;
            for (int r = row + (down ? 1 : -1); r >= 0 && r < 2; r += down ? 1 : -1)
                if (cinema_count(kRows[r]) > 0)
                {
                    to = kRows[r];
                    break;
                }
        }
        if (to != cn_zone_)
            enter(to);
        else
            refuse(feedback, input);
    }
    else if (input.is_pressed(Action::back))
    {
        // Circle closes the download's sheet, then the page.
        if (cn_sheet_)
        {
            cn_sheet_ = false;
            cn_zone_ = CnZone::buttons;
            cn_at_[0] = 0;
        }
        else
            intent.kind = Intent::Kind::close;
        feedback.play(hui::audio::Cue::back);
    }
    else if (input.is_pressed(Action::north) && !waiting_)
        run(Slot::favourite, 0, Sheet::none);
    else if (input.is_pressed(Action::confirm))
    {
        if (cn_zone_ == CnZone::buttons || cn_zone_ == CnZone::extras)
        {
            const std::vector<CnButton> buttons = cinema_buttons(cn_zone_ == CnZone::extras);
            const CnButton &b = buttons[static_cast<std::size_t>(at)];
            if (!b.look.enabled)
                refuse(feedback, input);
            else if (b.slot == Slot::about || b.slot == Slot::reading)
            {
                cn_view_ = b.slot == Slot::about ? CnView::about : CnView::notes;
                cn_scroll_ = 0.0f;
                feedback.play(hui::audio::Cue::select);
            }
            else
                run(b.slot, 0, b.slot == Slot::favourite ? Sheet::none : Sheet::downloads);
        }
        else if (waiting_)
            refuse(feedback, input);
        else
            run(Slot::choice, at,
                cn_zone_ == CnZone::versions ? Sheet::source : Sheet::storage);
    }
    return intent;
}

void GamePage::draw_cinema(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const auto &state = ctx_.store.state();
    const auto &type = ctx_.type;
    const Game *game = state.game(game_id_);
    if (game == nullptr || game->releases.empty())
    {
        cn::backdrop(ctx_, list, game, cn::Veil::dim);
        cn::Hero gone;
        gone.title = tr("This game is no longer available");
        gone.body = tr("Its download source was turned off. Press Circle to go back.");
        gone.size = 110.0f;
        gone.y = 400.0f;
        cn::draw_hero(ctx_, list, gone);
        return;
    }
    const auto &release = game->releases[static_cast<std::size_t>(std::clamp(option_, 0, static_cast<int>(game->releases.size()) - 1))];
    const Offer now = offer(release);
    const bool steps = false; // only My NAS: no provider pages to walk through
    cn::backdrop(ctx_, list, game, cn::Veil::detail);
    // Over the art: the game's genre, year, platform and source, and its title.
    std::string kicker = game->addon_id.empty() ? std::string() : game->base_title;
    const std::string kicker_genres = genre_list(game->genres.empty() ? game->genre : game->genres, 2);
    if (!kicker_genres.empty())
        kicker += (kicker.empty() ? "" : " · ") + kicker_genres;
    if (game->release_date.size() >= 4)
        kicker += (kicker.empty() ? "" : " \xC2\xB7 ") + game->release_date.substr(0, 4);
    kicker += (kicker.empty() ? "" : " \xC2\xB7 ") + std::string(release.platform == "ps4" ? "PS4" : "PS5");
    cn::kick(ctx_, list, 100.0f, 150.0f, kicker, 20.0f);
    const auto &title_font = ui::face(type.cinema, type.semibold, game->title);
    const float title_size = ui::fit_size(title_font, game->title, 112.0f, 72.0f, 1720.0f);
    ui::text(list, title_font, game->title, 100.0f, 150.0f + 32.0f + 12.0f + title_size * 0.82f, title_size, cn::kInk);
    const auto notes_card = [&](hui::gfx::DrawList &out, float x, float y, float width)
    {
        // What matters about this option now, in one card, as the web's.
        std::string notes;
        for (const std::string &note : situation(release, now))
            notes += (notes.empty() ? "" : " ") + note;
        if (notes.empty())
            return y;
        const int n = std::min(3, static_cast<int>(type.regular.font->wrap(notes, 19.0f, width - 44.0f).size()));
        const ui::Rect card{x, y + 22.0f, width, 36.0f + 28.5f * static_cast<float>(n)};
        out.rounded_rect(card, 20.0f, ui::Color::rgb(0xffffff, 0.06f));
        out.bordered_rect(card, 20.0f, ui::Color{0, 0, 0, 0}, 1.0f, ui::Color::rgb(0xffffff, 0.1f));
        const bool warn = now.show_download && (now.drive == nullptr || !now.plan.enough);
        ui::paragraph(out, type.regular, notes, card.x + 22.0f, card.y + 18.0f + 14.25f + 6.65f, 19.0f, width - 44.0f, 28.5f,
                      warn ? cn::kWarn : cn::kInk, 3);
        return card.y + card.h;
    };
    const auto button_row = [&](hui::gfx::DrawList &out, float x, float y, bool extras)
    {
        const std::vector<CnButton> buttons = cinema_buttons(extras);
        std::vector<cn::Button> looks;
        for (int i = 0; i < static_cast<int>(buttons.size()); ++i)
        {
            cn::Button b = buttons[static_cast<std::size_t>(i)].look;
            b.focus = cn_zone_ == (extras ? CnZone::extras : CnZone::buttons) && i == cn_at_[extras ? 1 : 0];
            looks.push_back(b);
        }
        if (!looks.empty())
            cn::draw_buttons(ctx_, out, x, y, looks);
        return !looks.empty();
    };
    const bool sheet = cn_sheet_ || cn_view_ != CnView::main;
    if (cn_view_ == CnView::main)
    {
        // The page under the title: the line, a few lines about the game, what
        // matters now and the buttons (dimmed under the download's sheet).
        if (sheet)
            list.push_opacity(0.3f);
        const float page_w = 1000.0f;
        float y = 150.0f + 32.0f + 12.0f + title_size + 30.0f;
        if (!game->tagline.empty())
        {
            const int n = std::min(2, static_cast<int>(type.medium.font->wrap(game->tagline, 32.0f, page_w).size()));
            ui::paragraph(list, type.medium, game->tagline, 100.0f, y + 21.6f + 11.2f, 32.0f, page_w, 43.2f, cn::kInk, 2);
            y += 43.2f * static_cast<float>(n);
        }
        if (!game->description.empty())
        {
            const int n = std::min(3, static_cast<int>(type.regular.font->wrap(game->description, 21.0f, page_w).size()));
            ui::paragraph(list, type.regular, game->description, 100.0f, y + 16.0f + 16.8f + 7.35f, 21.0f, page_w, 33.6f, cn::kDim, n);
            y += 16.0f + 33.6f * static_cast<float>(n);
        }
        if (!cn_sheet_)
        {
            // Who made it and how it plays: gold labels over values, side by side.
            const std::vector<std::pair<std::string, std::string>> info = game_info_pairs(*game);
            if (!info.empty())
            {
                y += 22.0f;
                const float column = 1500.0f / 5.0f;
                for (std::size_t i = 0; i < info.size(); ++i)
                {
                    const float cx = 100.0f + static_cast<float>(i) * column;
                    const float cy = y;
                    cn::kick(ctx_, list, cx, cy, info[i].first, 13.0f);
                    ui::text_fit(list, type.regular, info[i].second, cx, cy + 20.8f + 6.0f + 21.0f * 0.8f + 4.0f, 21.0f,
                                 column - 24.0f, cn::kInk);
                }
                y += 64.0f - 14.0f;
            }
            y = notes_card(list, 100.0f, y, page_w);
            if (button_row(list, 100.0f, y + 30.0f, false))
                y += 30.0f + 66.0f;
            button_row(list, 100.0f, y + 16.0f, true);
        }
        if (sheet)
            list.pop_opacity();
    }
    if (!sheet)
        return;
    // The sheet: the download's choices, About or the provider's notes.
    const float top = cn::draw_sheet(list, 690.0f) + 56.0f;
    const float left = 100.0f, left_w = 560.0f;
    const float right = left + left_w + 70.0f, right_w = 1820.0f - right;
    const auto kv = [&](hui::gfx::DrawList &out, float x, float y, float width, const std::vector<std::pair<std::string, std::string>> &pairs,
                        const std::function<void(hui::gfx::DrawList &, std::size_t, float, float, float)> &badge)
    {
        // Gold labels over values, three to a row; a badge at the left of each when given.
        const float inset = badge ? 54.0f : 0.0f;
        const float column = (width - 60.0f) / 3.0f - inset;
        for (std::size_t i = 0; i < pairs.size(); ++i)
        {
            const float cx = x + inset + static_cast<float>(i % 3) * (column + inset + 30.0f);
            const float cy = y + static_cast<float>(i / 3) * (20.8f + 6.0f + 33.6f + 18.0f);
            if (badge)
                badge(out, i, cx - inset + 22.0f, cy + 28.0f, 44.0f);
            cn::kick(ctx_, out, cx, cy, pairs[i].first, 13.0f);
            ui::text_fit(out, type.regular, pairs[i].second, cx, cy + 20.8f + 6.0f + 21.0f * 0.8f + 4.0f, 21.0f, column, cn::kInk);
        }
        return y + static_cast<float>((pairs.size() + 2) / 3) * (20.8f + 6.0f + 33.6f + 18.0f) - 18.0f;
    };
    const auto step_list = [&](hui::gfx::DrawList &out, float x, float y, float width)
    {
        // The provider's steps, numbered in gold italics.
        const std::vector<std::string> list_of = provider_steps(release);
        for (std::size_t i = 0; i < list_of.size(); ++i)
        {
            std::string_view text = list_of[i];
            const std::size_t dot = text.find(". ");
            if (dot != std::string_view::npos && dot <= 2)
                text.remove_prefix(dot + 2);
            ui::text(out, ui::face(type.cinema, type.semibold, "1"), std::to_string(i + 1), x, y + 30.0f * 0.85f, 30.0f, cn::kGold);
            const int n = static_cast<int>(type.regular.font->wrap(text, 21.0f, width - 44.0f).size());
            ui::paragraph(out, type.regular, text, x + 44.0f, y + 15.75f + 7.35f, 21.0f, width - 44.0f, 31.5f, cn::kInk, 4);
            y += 31.5f * static_cast<float>(std::max(1, n)) + 14.0f;
        }
        return y - 14.0f;
    };
    if (cn_view_ == CnView::notes)
    {
        // The provider's steps, and the notes for this option.
        list.push_clip({0.0f, top - 56.0f, 1920.0f, 690.0f});
        float y = top - cn_scroll_;
        float bottom = y;
        if (steps)
        {
            cn::kick(ctx_, list, left, y, tr("{provider}: start here", {{"provider", release.provider}}));
            bottom = step_list(list, left, y + 25.6f + 14.0f, 700.0f);
        }
        if (!download_notes(release, ctx_.store.state().library_games()).empty())
        {
            const float x = steps ? left + 770.0f : left;
            const float w = steps ? 1820.0f - x : 1720.0f;
            cn::kick(ctx_, list, x, y, tr("Notes for this option"));
            bottom = std::max(bottom, ui::paragraph(list, type.regular, download_notes(release, ctx_.store.state().library_games()), x, y + 25.6f + 14.0f + 17.6f + 7.7f, 22.0f, w, 35.2f,
                                                    cn::kInk, 40));
        }
        list.pop_clip();
        cn_scroll_end_ = std::max(0.0f, bottom + cn_scroll_ - (1080.0f - 60.0f));
        return;
    }
    // Moving onto the versions or the drives turns the sheet to them.
    const auto version_card = [&](int i)
    {
        const Release &r = game->releases[static_cast<std::size_t>(i)];
        cn::Card card;
        card.kicker = r.provider;
        card.title = format_label(r);
        card.sub = format_bytes(r.size_bytes) + (r.version.empty() ? "" : " \xC2\xB7 v" + r.version) + (r.region.empty() ? "" : " \xC2\xB7 " + r.region);
        const auto presence = release_state(r, state.jobs, state.library_games());
        if (presence.label != nullptr && presence.label[0] != '\0')
            card.foot = tr(presence.label);
        if (!firmware_label(r).empty())
            card.foot += (card.foot.empty() ? "" : " \xC2\xB7 ") + firmware_label(r);
        card.chosen = i == option_;
        card.focus = cn_zone_ == CnZone::versions && i == cn_at_[2];
        card.enabled = !waiting_;
        return card;
    };
    const auto drive_cards = [&]
    {
        std::vector<cn::Card> cards;
        for (int i = 0; i < static_cast<int>(state.drives.size()); ++i)
        {
            const Drive &d = state.drives[static_cast<std::size_t>(i)];
            const SpacePlan plan = plan_space(release, d, state.jobs);
            cn::Card card;
            card.title = i18n::place(d.label);
            card.sub = tr("{size} free", {{"size", format_bytes(d.free_bytes)}}) + " \xC2\xB7 " +
                       (plan.after < 0 ? tr("{size} short", {{"size", format_bytes(-plan.after)}})
                                       : tr("{size} after queue", {{"size", format_bytes(plan.after)}}));
            card.bar = d.total_bytes > 0.0 ? static_cast<float>(1.0 - d.free_bytes / d.total_bytes) : 0.0f;
            card.foot = d.path;
            card.chosen = now.drive != nullptr && d.id == now.drive->id;
            card.focus = cn_zone_ == CnZone::drives && i == cn_at_[3];
            card.enabled = !waiting_;
            cards.push_back(std::move(card));
        }
        if (cards.empty())
        {
            cn::Card none;
            none.title = tr("Connect a writable drive to your PS5.");
            none.enabled = false;
            cards.push_back(none);
        }
        return cards;
    };
    if (cn_view_ == CnView::main && cn_zone_ == CnZone::versions)
    {
        // Every version, two to a row, three rows at a time.
        const int count = static_cast<int>(game->releases.size());
        const int row = cn_at_[2] / 2;
        const int first_row = std::clamp(row - 1, 0, std::max(0, (count + 1) / 2 - 3));
        std::vector<cn::Card> cards;
        for (int i = first_row * 2; i < std::min(count, first_row * 2 + 6); ++i)
            cards.push_back(version_card(i));
        cn::kick(ctx_, list, left, top, tr("Version"));
        const float end = cn::draw_cards(ctx_, &list, left, top + 25.6f + 16.0f, 1720.0f, cards, 2);
        ui::text(list, type.regular, tr("Choose a source and format for this game."), left, end + 20.0f + 18.0f, 18.0f, cn::kFaint);
        return;
    }
    if (cn_view_ == CnView::main && cn_zone_ == CnZone::drives)
    {
        // The drives, and the chosen one's space before and after the queue.
        cn::kick(ctx_, list, left, top, tr("Save to"));
        float y = cn::draw_cards(ctx_, &list, left, top + 25.6f + 16.0f, 1720.0f, drive_cards(), 2);
        if (now.drive != nullptr)
            y = kv(list, left, y + 16.0f, 1720.0f,
                   {{tr("Free now"), format_bytes(now.drive->free_bytes)},
                    {tr("Unfinished downloads"), format_bytes(now.drive->pending_bytes)},
                    {now.plan.planned ? tr("After your queue") : tr("After queue + this download"),
                     now.plan.after < 0 ? tr("{size} short", {{"size", format_bytes(-now.plan.after)}}) : format_bytes(now.plan.after)}},
                   {});
        ui::text(list, type.regular, tr("Estimates include paused and failed downloads. Other apps can change free space."), left,
                 y + 20.0f + 17.0f, 17.0f, cn::kFaint);
        return;
    }
    // The left column. About: the line and the description; the download:
    // the provider's steps, what matters now and the button that starts it.
    float y = top;
    if (cn_view_ == CnView::about)
    {
        if (!game->tagline.empty())
        {
            const int n = static_cast<int>(type.medium.font->wrap(game->tagline, 32.0f, left_w).size());
            ui::paragraph(list, type.medium, game->tagline, left, y + 21.6f + 11.2f, 32.0f, left_w, 43.2f, cn::kInk, 2);
            y += 43.2f * static_cast<float>(std::min(2, n));
        }
        if (!game->description.empty())
        {
            const int n = std::min(8, static_cast<int>(type.regular.font->wrap(game->description, 21.0f, left_w).size()));
            ui::paragraph(list, type.regular, game->description, left, y + 16.0f + 16.8f + 7.35f, 21.0f, left_w, 33.6f, cn::kDim, n);
        }
    }
    else
    {
        if (steps)
        {
            cn::kick(ctx_, list, left, y, tr("{provider}: start here", {{"provider", release.provider}}));
            y = step_list(list, left, y + 25.6f + 14.0f, left_w);
        }
        y = notes_card(list, left, y, left_w);
        button_row(list, left, y + 30.0f, false);
        ui::text_fit(list, type.regular, tr("Saves a file to your console. Installation and launching are separate."), left,
                     y + 30.0f + 66.0f + 24.0f + 17.0f, 17.0f, left_w, cn::kFaint);
    }
    // The right column: About; or the versions (but for choosing the
    // delivery), the delivery and the drives, as cards.
    if (cn_view_ == CnView::about)
    {
        const std::vector<Fact> fact_list = about_facts(*game, release);
        std::vector<std::pair<std::string, std::string>> facts;
        for (const Fact &f : fact_list) facts.emplace_back(f.label, f.value);
        const auto badge = [&](hui::gfx::DrawList &out, std::size_t i, float bx, float by, float bs)
        {
            out.circle(bx, by, bs * 0.5f, ui::Color::rgb(0xffffff, 0.14f));
            fact_icon(out, ctx_.type, fact_list[i].icon, bx, by, bs * 0.75f, ui::color::text);
        };
        cn::kick(ctx_, list, right, top, tr("About this game"));
        const float end = kv(list, right, top + 25.6f + 16.0f, right_w, facts, badge);
        ui::text_fit(list, type.regular, tr("Saves a file to your console. Installation and launching are separate."), right,
                     end + 24.0f + 17.0f, 17.0f, right_w, cn::kFaint);
        cn_scroll_end_ = 0.0f;
        return;
    }
    float ry = top;
    if (now.show_download)
    {
        cn::kick(ctx_, list, right, ry, tr("Save to"));
        const std::vector<cn::Card> cards = drive_cards();
        cn::draw_cards(ctx_, &list, right, ry + 25.6f + 14.0f, right_w, cards, std::max(2, std::min(3, static_cast<int>(cards.size()))));
    }
}

std::vector<hui::ui::Hint> GamePage::cinema_hints() const
{
    if (cn_view_ != CnView::main)
        return {{hui::ui::Button::options, tr("Scroll")}, {hui::ui::Button::circle, tr("Back")}};
    return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Close")}};
}

} // namespace orbit
