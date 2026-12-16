// Géode TV app - The app's own answers to the service API, so it needs no payload to browse.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/direct.hpp"

#include "orbit/json.hpp"

#include <arpa/inet.h>
#include <dirent.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <chrono>
#include <cstdio>
#include <set>
#include <thread>
#include <vector>

namespace orbit::direct
{

namespace
{

constexpr long long kIndexTtl = 300;        // seconds between two reads of the server's index
constexpr std::size_t kIndexLimit = 24u << 20;
constexpr std::size_t kPictureLimit = 12u << 20;
constexpr int kPrefetchThreads = 16;

long long now_seconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool starts_with(const std::string &s, const char *prefix)
{
    return s.rfind(prefix, 0) == 0;
}

std::string upper(std::string s)
{
    for (char &c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// The title ("PPSA01605") of a game id: "PPSA01605" itself, or the part before the first '-' of an add-on's.
std::string title_of(const std::string &game_id)
{
    const std::size_t dash = game_id.find('-');
    return dash == std::string::npos ? game_id : game_id.substr(0, dash);
}

bool safe_name(const std::string &s)
{
    if (s.empty() || s.size() > 64)
        return false;
    for (const char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-')
            return false;
    return true;
}

std::string member(const std::string &key, const std::string &value)
{
    return json::quote(key) + ":" + json::quote(value);
}

bool write_file(const std::string &path, const std::string &bytes)
{
    const std::string temp = path + ".part";
    std::FILE *f = std::fopen(temp.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    std::fclose(f);
    if (!ok || std::rename(temp.c_str(), path.c_str()) != 0)
    {
        std::remove(temp.c_str());
        return false;
    }
    return true;
}

bool read_file(const std::string &path, std::string *bytes)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    bytes->clear();
    char buffer[16384];
    std::size_t n;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0)
        bytes->append(buffer, n);
    std::fclose(f);
    return true;
}

const char *extension(const char *type)
{
    const std::string t = type;
    return t == "image/png" ? "png" : t == "image/webp" ? "webp" : t == "image/jpeg" ? "jpg" : "";
}

} // namespace

std::string Transport::resolve(const std::string &base, const std::string &reference)
{
    if (reference.find("://") != std::string::npos)
        return reference;
    const std::size_t scheme = base.find("://");
    if (scheme == std::string::npos || reference.empty())
        return {};
    const std::size_t host_end = base.find('/', scheme + 3);
    const std::string origin = host_end == std::string::npos ? base : base.substr(0, host_end);
    if (reference[0] == '/')
        return origin + reference;
    std::string path = host_end == std::string::npos ? "/" : base.substr(host_end);
    const std::size_t cut = path.find_first_of("?#");
    if (cut != std::string::npos)
        path.resize(cut);
    path.resize(path.rfind('/') + 1);
    return origin + path + reference;
}

const char *Transport::picture_type(const std::string &b)
{
    if (b.size() > 8 && b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0)
        return "image/png";
    if (b.size() > 3 && static_cast<unsigned char>(b[0]) == 0xFF && static_cast<unsigned char>(b[1]) == 0xD8)
        return "image/jpeg";
    if (b.size() > 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WEBP") == 0)
        return "image/webp";
    return "";
}

Transport::Transport(http::Transport &service, starter::Starter *starter, std::string dir, Fetch fetch)
    : service_(service), starter_(starter), dir_(std::move(dir)), fetch_(std::move(fetch))
{
    ::mkdir(dir_.c_str(), 0777);
    ::mkdir((dir_ + "/art").c_str(), 0777);
    load_state();
}

Transport::~Transport()
{
    stopping_ = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_next_ = queue_.size();
    }
    std::vector<std::thread> threads;
    {
        std::lock_guard<std::mutex> lock(threads_mutex_);
        threads.swap(threads_);
    }
    for (std::thread &t : threads)
        if (t.joinable())
            t.join();
}

void Transport::set_log(std::function<void(const std::string &)> log)
{
    log_ = std::move(log);
}

void Transport::log(const std::string &line) const
{
    if (log_)
        log_("direct: " + line);
}

http::Response Transport::text(int status, std::string body) const
{
    http::Response r;
    r.status = status;
    r.body = std::move(body);
    r.content_type = "application/json";
    return r;
}

// --- Local state: the server address and the favourites -------------------------------------------------

void Transport::load_state()
{
    std::string bytes;
    if (read_file(dir_ + "/geode.json", &bytes))
    {
        json::Value v;
        if (json::parse(bytes, &v) && v.is_object())
        {
            nas_url_ = v.text("nas");
            for (const json::Value &f : v["favorites"].items())
                if (f.is_string())
                    favourites_.push_back(f.as_string());
        }
    }
    // A file you can drop over FTP before the first launch: one line, the address of the server's index.
    if (nas_url_.empty() && read_file(dir_ + "/nas-url.txt", &bytes))
    {
        while (!bytes.empty() && std::isspace(static_cast<unsigned char>(bytes.back())))
            bytes.pop_back();
        nas_url_ = bytes.substr(0, bytes.find('\n'));
    }
}

void Transport::save_state()
{
    std::string out = "{" + member("nas", nas_url_) + ",\"favorites\":[";
    for (std::size_t i = 0; i < favourites_.size(); ++i)
        out += (i ? "," : "") + json::quote(favourites_[i]);
    out += "]}";
    write_file(dir_ + "/geode.json", out);
}

// --- The server's index -----------------------------------------------------------------------------------

bool Transport::refresh_index(const std::string *saved)
{
    std::string url;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        url = nas_url_;
    }
    if (url.empty())
        return false;
    http::Response r;
    if (saved != nullptr)
    {
        r.status = 200; // the copy kept on the console from the last read
        r.body = *saved;
    }
    else
        r = fetch_(url, 40, kIndexLimit, std::string());
    std::lock_guard<std::mutex> lock(mutex_);
    if (saved == nullptr)
        indexed_at_ = now_seconds();
    if (!r.error.empty() || r.status < 200 || r.status >= 300)
    {
        nas_error_ = r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error;
        return false;
    }
    json::Value doc;
    if (!json::parse(r.body, &doc) || !doc["releases"].is_array())
    {
        nas_error_ = "The server's index is not in the expected format.";
        return false;
    }
    nas_error_.clear();
    const std::string digest = std::to_string(r.body.size()) + ":" + std::to_string(std::hash<std::string>{}(r.body));
    if (loaded_ && digest == index_digest_)
        return true;
    index_digest_ = digest;
    if (saved == nullptr)
        write_file(dir_ + "/index-cache.json", r.body);

    std::vector<Entry> entries;
    std::set<std::string> ids;
    std::map<std::string, std::string> platform_of, title_of_game;
    for (const json::Value &row : doc["releases"].items())
    {
        Entry e;
        e.id = row.text("id");
        e.title_id = upper(row.text("titleId"));
        e.game_id = upper(row.text("gameId"));
        if (e.game_id.empty() && e.title_id.size() == 9)
            e.game_id = e.title_id;
        e.platform = row.text("platform").empty() ? "ps5" : row.text("platform");
        e.title = row.text("title");
        e.url = resolve(url, row.text("url"));
        e.filename = row.text("filename");
        e.size = row.number("sizeBytes");
        if (e.id.empty() || e.game_id.empty() || !ids.insert(e.id).second)
            continue;
        // One game cannot span platforms.
        auto seen = platform_of.find(e.game_id);
        if (seen != platform_of.end() && seen->second != e.platform)
            continue;
        platform_of[e.game_id] = e.platform;
        e.addon = row.text("tagline") == "DLC" && e.title_id.size() == 9;
        if (!e.addon && !title_of_game.count(e.game_id))
            title_of_game[e.game_id] = e.title;

        const std::string cover = row.text("cover"), hero = row.text("hero");
        e.cover = cover.empty() ? std::string() : resolve(url, cover);
        e.hero = hero.empty() ? std::string() : resolve(url, hero);
        for (const json::Value &s : row["screenshots"].items())
            if (s.is_string() && e.shots.size() < 24)
                e.shots.push_back(resolve(url, s.as_string()));
        for (const json::Value &s : row["videoThumbs"].items())
            if (e.thumbs.size() < 24)
                e.thumbs.push_back(s.is_string() ? resolve(url, s.as_string()) : std::string());

        // The view: what the service would list for it.
        std::string v = "{";
        auto add = [&](const std::string &key, const std::string &value) { v += member(key, value) + ","; };
        const std::string id_for_view = e.addon ? e.game_id + "-" + e.id : e.id;
        add("id", e.id); // the service finds the file by this id; only the game id of an add-on is composed
        add("title", e.title);
        add("titleId", e.title_id);
        add("gameId", e.addon ? id_for_view : e.game_id);
        add("filename", row.text("filename"));
        add("platform", e.platform);
        add("sha256", row.text("sha256"));
        add("sourceId", "nas");
        add("provider", "nas");
        add("format", row.text("format").empty() ? "FPKG" : row.text("format"));
        for (const char *key : {"genre", "tagline", "description", "publisher", "releaseDate", "version", "addedAt",
                                "region", "genres", "modes", "developers", "publishers", "rating", "notes",
                                "sourceCheckedAt"})
            add(key, row.text(key));
        if (e.addon)
        {
            add("addonId", id_for_view);
            add("baseGameId", e.game_id);
            add("baseGameTitle", "@@base@@"); // filled in below, when every game is known
            add("addonType", "content-pack");
            if (!row.text("contentId").empty())
                add("contentId", row.text("contentId"));
            v += "\"requirements\":{\"titleIds\":[" + json::quote(e.title_id) +
                 "],\"edition\":\"\",\"minimumVersion\":\"\",\"notes\":\"\"},";
        }
        auto list = [&](const char *key, const char *from) {
            const json::Value &a = row[from];
            if (!a.is_array())
                return;
            v += json::quote(key) + ":[";
            bool first = true;
            for (const json::Value &s : a.items())
            {
                if (!first)
                    v += ",";
                first = false;
                v += json::quote(s.is_string() ? (std::string(from) == "screenshots" || std::string(from) == "videoStreams"
                                                      ? resolve(url, s.as_string())
                                                      : s.as_string())
                                               : std::string());
            }
            v += "],";
        };
        list("screenshots", "screenshots");
        list("videos", "videos");
        list("videoIds", "videoIds");
        list("videoStreams", "videoStreams");
        v += "\"artworkLayout\":" + json::quote(e.hero.empty() ? "ambient" : "wide") + ",";
        v += "\"consoleVerified\":false,\"browserAvailable\":false,\"directAvailable\":true,";
        v += "\"sizeBytes\":" + std::to_string(static_cast<long long>(row.number("sizeBytes"))) + "}";
        e.view = std::move(v);
        entries.push_back(std::move(e));
    }
    // An add-on names its game; the one the index lists, else its own title.
    for (Entry &e : entries)
    {
        const std::size_t mark = e.view.find("\"@@base@@\"");
        if (mark == std::string::npos)
            continue;
        const auto base = title_of_game.find(e.game_id);
        e.view.replace(mark, 10, json::quote(base != title_of_game.end() ? base->second : e.title));
    }

    entries_ = std::move(entries);
    by_game_.clear();
    for (std::size_t i = 0; i < entries_.size(); ++i)
    {
        const std::string &g = entries_[i].game_id;
        auto it = by_game_.find(g);
        if (it == by_game_.end() || (entries_[it->second].addon && !entries_[i].addon))
            by_game_[g] = i;
    }
    ++revision_;
    loaded_ = true;
    log("index read: " + std::to_string(entries_.size()) + " rows");
    return true;
}

// The first answer about the system waits for the index and starts the picture pass, so the splash
// screen has something to wait for instead of an empty catalogue.
void Transport::ensure_loaded()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (first_try_ || nas_url_.empty())
            return;
        first_try_ = true;
    }
    if (refreshing_.exchange(true))
        return;
    // The copy of the last read is enough to start: the catalogue shows at once and the server is read again
    // in the background (a slow or sleeping server no longer holds the start screen).
    std::string saved;
    if (read_file(dir_ + "/index-cache.json", &saved) && refresh_index(&saved))
    {
        start_prefetch();
        refreshing_ = false;
        std::lock_guard<std::mutex> lock(threads_mutex_);
        if (!stopping_)
            threads_.emplace_back(
                [this]
                {
                    if (!refreshing_.exchange(true))
                    {
                        if (refresh_index() && !stopping_)
                            start_prefetch();
                        refreshing_ = false;
                    }
                });
        return;
    }
    if (refresh_index())
        start_prefetch();
    refreshing_ = false;
}

void Transport::refresh_index_if_stale()
{
    long long age;
    bool have;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        have = !nas_url_.empty();
        age = now_seconds() - indexed_at_;
        if (!loaded_ && indexed_at_ == 0)
            age = kIndexTtl + 1;
    }
    if (!have || age <= kIndexTtl || refreshing_.exchange(true))
        return;
    std::lock_guard<std::mutex> lock(threads_mutex_);
    if (stopping_)
        return;
    threads_.emplace_back(
        [this]
        {
            if (refresh_index() && !stopping_)
                start_prefetch();
            refreshing_ = false;
        });
}

// --- Pictures -------------------------------------------------------------------------------------------

std::string Transport::art_path(const std::string &title, const char *kind, const char *type) const
{
    return dir_ + "/art/" + title + "_" + kind + "." + extension(type);
}

bool Transport::read_cached(const std::string &title, const char *kind, std::string *bytes, std::string *type) const
{
    for (const char *t : {"image/png", "image/jpeg", "image/webp"})
    {
        if (read_file(art_path(title, kind, t), bytes) && picture_type(*bytes)[0])
        {
            *type = picture_type(*bytes);
            return true;
        }
    }
    return false;
}

bool Transport::download_picture(const std::string &title, const char *kind, const std::string &url,
                                 std::string *bytes, std::string *type)
{
    if (url.empty() || !safe_name(title))
        return false;
    const http::Response r = fetch_(url, 40, kPictureLimit, std::string());
    if (!r.error.empty() || r.status != 200)
        return false;
    const char *t = picture_type(r.body);
    if (!t[0])
        return false; // an error page, not a picture
    write_file(art_path(title, kind, t), r.body);
    *bytes = r.body;
    *type = t;
    return true;
}

// Covers and backgrounds of every title, 16 at a time, before the app shows anything.
void Transport::start_prefetch()
{
    std::vector<std::pair<std::string, const char *>> jobs;
    std::vector<std::string> urls;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> seen;
        for (const Entry &e : entries_)
        {
            if (e.addon || !safe_name(e.game_id) || !seen.insert(e.game_id).second)
                continue;
            // Only what is not on the console yet: the progress counts the pictures still to come.
            std::string bytes, type;
            if (!e.cover.empty() && !read_cached(e.game_id, "cover", &bytes, &type))
            {
                jobs.emplace_back(e.game_id, "cover");
                urls.push_back(e.cover);
            }
            if (!e.hero.empty() && !read_cached(e.game_id, "hero", &bytes, &type))
            {
                jobs.emplace_back(e.game_id, "hero");
                urls.push_back(e.hero);
            }
        }
        queue_ = std::move(jobs);
        queue_urls_ = std::move(urls);
        queue_next_ = 0;
        art_total_ = static_cast<int>(queue_.size());
        art_done_ = 0;
        art_ready_ = queue_.empty();
        art_reported_ = true;
    }
    int expected = 0;
    std::lock_guard<std::mutex> lock(threads_mutex_);
    if (!stopping_ && art_workers_.compare_exchange_strong(expected, kPrefetchThreads))
        for (int i = 0; i < kPrefetchThreads; ++i)
            threads_.emplace_back([this] { prefetch_worker(); });
}

void Transport::prefetch_worker()
{
    for (;;)
    {
        std::string title, url;
        const char *kind = "";
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (queue_next_ >= queue_.size())
                break;
            title = queue_[queue_next_].first;
            kind = queue_[queue_next_].second;
            url = queue_urls_[queue_next_];
            ++queue_next_;
        }
        std::string bytes, type;
        if (!read_cached(title, kind, &bytes, &type))
            download_picture(title, kind, url, &bytes, &type);
        if (++art_done_ >= art_total_)
            art_ready_ = true;
    }
    if (--art_workers_ == 0)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // A pass that finished (or found nothing left) never keeps the splash waiting.
        art_ready_ = true;
        if (queue_next_ >= queue_.size())
            queue_next_ = queue_.size();
    }
}

const Transport::Entry *Transport::find_locked(const std::string &game_id) const
{
    auto it = by_game_.find(game_id);
    if (it == by_game_.end())
        it = by_game_.find(title_of(game_id));
    return it == by_game_.end() ? nullptr : &entries_[it->second];
}

http::Response Transport::art(const std::string &game_id, const std::string &kind)
{
    const std::string title = title_of(game_id);
    std::string url, which;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const Entry *e = find_locked(game_id);
        if (!e)
            return text(404, "{\"error\":\"Unknown game.\"}");
        if (kind == "cover")
            url = e->cover, which = "cover";
        else if (kind == "hero")
            url = e->hero, which = "hero";
        else if (starts_with(kind, "shot"))
        {
            const int n = std::atoi(kind.c_str() + 4);
            if (n >= 1 && n <= 24 && static_cast<std::size_t>(n) <= e->shots.size())
                url = e->shots[static_cast<std::size_t>(n - 1)];
            else if (n > 24 && n <= 48 && static_cast<std::size_t>(n - 25) < e->thumbs.size())
                url = e->thumbs[static_cast<std::size_t>(n - 25)];
        }
    }
    std::string bytes, type;
    if (!which.empty() && read_cached(title, which.c_str(), &bytes, &type))
    {
    }
    else if (url.empty())
        return text(404, "{\"error\":\"No picture.\"}");
    else if (!which.empty())
    {
        // Not on the disk yet and not reachable right now (the pass is busy): the app asks again shortly.
        if (!download_picture(title, which.c_str(), url, &bytes, &type))
            return text(202, "{}");
    }
    else
    {
        // Screenshots and trailer thumbnails stay on the internet: fetched live, never saved.
        const http::Response r = fetch_(url, 30, kPictureLimit, std::string());
        const char *t = picture_type(r.body);
        if (!r.error.empty() || r.status != 200 || !t[0])
            return text(404, "{\"error\":\"The picture could not be fetched.\"}");
        bytes = r.body;
        type = t;
    }
    http::Response out;
    out.status = 200;
    out.body = std::move(bytes);
    out.content_type = type;
    return out;
}

// --- What the app asks the service ----------------------------------------------------------------------

http::Response Transport::system_report()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ps4_loaded_)
    {
        // The choice to hide PS4 games, kept next to the other saved settings.
        std::string saved;
        ps4_hidden_ = read_file(dir_ + "/ps4-hidden.txt", &saved) && saved.compare(0, 1, "1") == 0;
        std::string sounds;
        if (read_file(dir_ + "/sounds.txt", &sounds) && sounds.size() >= 3)
        {
            sounds_off_ = sounds[0] == '1';
            sound_volume_ = std::max(0, std::min(100, std::atoi(sounds.c_str() + 2)));
        }
        ps4_loaded_ = true;
    }
    std::string out = "{" + member("name", "Géode") + "," + member("version", "") + "," + member("platform", "ps5");
    out += ",\"apis\":{\"gameUpdates\":0,\"artwork\":2}";
    out += ",\"paired\":false,\"localSessionAvailable\":true,\"stateHealthy\":true";
    out += ",\"catalogueRevision\":" + std::to_string(revision_);
    out += "," + member("instanceId", "direct");
    out += ",\"stopping\":false";
    out += std::string(",\"ps4Hidden\":") + (ps4_hidden_ ? "true" : "false");
    out += std::string(",\"soundsOff\":") + (sounds_off_ ? "true" : "false") + ",\"soundVolume\":" + std::to_string(sound_volume_);
    if (art_reported_)
        out += std::string(",\"artPrefetch\":{\"ready\":") + (art_ready_ ? "true" : "false") +
               ",\"total\":" + std::to_string(art_total_) + ",\"done\":" + std::to_string(art_done_.load()) + "}";
    out += "}";
    return text(200, out);
}

http::Response Transport::sources_report()
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const Entry &e : entries_)
        count += e.addon ? 0 : 1;
    std::string host = nas_url_;
    const std::size_t scheme = host.find("://");
    if (scheme != std::string::npos)
        host = host.substr(scheme + 3);
    host = host.substr(0, host.find('/'));
    std::string out = "{\"enabled\":[\"nas\"],\"acknowledged\":true,\"noticeVersion\":1";
    out += std::string(",\"nasConfigured\":") + (nas_url_.empty() ? "false" : "true");
    out += "," + member("nasHost", host) + ",\"nasCount\":" + std::to_string(count);
    out += "," + member("nasError", nas_error_);
    out += ",\"options\":[{\"id\":\"nas\",\"label\":\"My NAS\",\"releaseCount\":" + std::to_string(count) +
           ",\"downloadReady\":true}]}";
    return text(200, out);
}

http::Response Transport::save_sources(const http::Request &request)
{
    json::Value body;
    if (json::parse(request.body, &body) && body.has("nasUrl"))
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            nas_url_ = body.text("nasUrl");
            while (!nas_url_.empty() && std::isspace(static_cast<unsigned char>(nas_url_.back())))
                nas_url_.pop_back();
            indexed_at_ = 0;
            loaded_ = false;
            index_digest_.clear();
            entries_.clear();
            by_game_.clear();
            ++revision_;
            save_state();
        }
        if (refresh_index())
            start_prefetch();
    }
    return sources_report();
}

http::Response Transport::catalogue(bool addons)
{
    refresh_index_if_stale();
    std::lock_guard<std::mutex> lock(mutex_);
    std::string out = "[";
    bool first = true;
    for (const Entry &e : entries_)
    {
        if (e.addon != addons)
            continue;
        out += (first ? "" : ",") + e.view;
        first = false;
    }
    return text(200, out + "]");
}

http::Response Transport::favourites(const http::Request &request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (request.method == "POST")
    {
        json::Value body;
        if (json::parse(request.body, &body))
        {
            const std::string id = body.text("gameId");
            favourites_.erase(std::remove(favourites_.begin(), favourites_.end(), id), favourites_.end());
            if (!id.empty() && body.flag("favorite"))
                favourites_.push_back(id);
            save_state();
        }
    }
    std::string out = "[";
    for (std::size_t i = 0; i < favourites_.size(); ++i)
        out += (i ? "," : "") + json::quote(favourites_[i]);
    return text(200, out + "]");
}

// Everything the service used to answer, now the console's business: it keeps its own downloads list and
// drives. A download goes to the one-shot installer.
// One place, the console: its installer chooses where a game goes and always has room. (Reading the real free
// space with statvfs is the suspect of a crash on the console in build 176, so none is given.)
std::string Transport::storage_json() const
{
    return "[{\"id\":\"console\",\"label\":\"Console\",\"path\":\"/\",\"freeBytes\":1e12,"
           "\"totalBytes\":1e12,\"pendingBytes\":0,\"projectedFreeBytes\":1e12,\"external\":false}]";
}

// The size of the pictures kept on the console; with clear, they are deleted first (they download again when needed).
long long Transport::art_cache_bytes(bool clear)
{
    const std::string folder = dir_ + "/art";
    long long total = 0;
    if (DIR *dir = opendir(folder.c_str()))
    {
        while (const dirent *entry = readdir(dir))
        {
            const std::string name = entry->d_name;
            if (name == "." || name == "..")
                continue;
            const std::string path = folder + "/" + name;
            struct stat info;
            if (stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode))
            {
                if (clear)
                    std::remove(path.c_str());
                else
                    total += static_cast<long long>(info.st_size);
            }
        }
        closedir(dir);
    }
    return total;
}

http::Response Transport::forward(const http::Request &request)
{
    const std::string &p = request.path;
    if (request.method == "POST" && p == "/api/v1/downloads")
        return install(request);
    if (request.method == "POST" && p == "/api/v1/settings/sounds")
    {
        json::Value body;
        json::parse(request.body, &body);
        bool off;
        int volume;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!ps4_loaded_)
            {
                std::string sounds;
                if (read_file(dir_ + "/sounds.txt", &sounds) && sounds.size() >= 3)
                {
                    sounds_off_ = sounds[0] == '1';
                    sound_volume_ = std::max(0, std::min(100, std::atoi(sounds.c_str() + 2)));
                }
            }
            sounds_off_ = body.flag("soundsOff", sounds_off_);
            sound_volume_ = std::max(0, std::min(100, static_cast<int>(body.number("soundVolume", sound_volume_))));
            off = sounds_off_;
            volume = sound_volume_;
        }
        write_file(dir_ + "/sounds.txt", std::string(off ? "1 " : "0 ") + std::to_string(volume) + "\n");
        return text(200, std::string("{\"soundsOff\":") + (off ? "true" : "false") + ",\"soundVolume\":" + std::to_string(volume) + "}");
    }
    if (request.method == "POST" && p == "/api/v1/settings/ps4")
    {
        json::Value body;
        json::parse(request.body, &body);
        const bool hidden = body.flag("ps4Hidden", false);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ps4_hidden_ = hidden;
            ps4_loaded_ = true;
        }
        write_file(dir_ + "/ps4-hidden.txt", hidden ? "1\n" : "0\n");
        return text(200, std::string("{\"ps4Hidden\":") + (hidden ? "true" : "false") + "}");
    }
    if (request.method == "POST" && p == "/api/v1/settings/art-cache")
        return text(200, "{\"bytes\":" + std::to_string(art_cache_bytes(true)) + "}");
    if (request.method == "GET")
    {
        // The console installs the game itself, where it chooses: one place, always with room.
        if (p == "/api/v1/storage")
            return text(200, storage_json());
        if (p == "/api/v1/settings/art-cache")
            return text(200, "{\"bytes\":" + std::to_string(art_cache_bytes(false)) + "}");
        if (p == "/api/v1/downloads" || p == "/api/v1/updates" || p == "/api/v1/game-updates")
            return text(200, "[]");
    }
    return text(404, "{\"error\":\"This is not available here.\"}");
}

// A download: the file's address is given to the console's installer, which downloads and installs it.
http::Response Transport::install(const http::Request &request)
{
    json::Value body;
    if (!json::parse(request.body, &body))
        return text(400, "{\"error\":\"Unreadable request.\"}");
    const std::string release = body.text("releaseId");
    std::string url, name, icon;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Entry &e : entries_)
            if (e.id == release)
            {
                url = e.url;
                name = e.title.empty() ? e.filename : e.title;
                icon = e.cover;
                break;
            }
    }
    if (url.empty())
        return text(404, "{\"error\":\"This file is not in the server's index any more.\"}");
    return submit_install(release, url, name, icon, false);
}

// Hands a package's address to the one-shot installer payload and waits for its answer.
http::Response Transport::submit_install(const std::string &release, std::string url, std::string name, std::string icon,
                                         bool allow_https, bool wait)
{
    // The console downloads over plain http; a server address with the default https port is also served on 80.
    if (starts_with(url, "https://") && !allow_https)
    {
        const std::size_t host_end = url.find('/', 8);
        const std::string host = url.substr(8, host_end == std::string::npos ? std::string::npos : host_end - 8);
        if (host.find(':') != std::string::npos)
            return text(409, "{\"error\":\"The console needs a plain http address for this file.\"}");
        url = "http://" + url.substr(8);
    }
    if (!starts_with(url, "http://") && !(allow_https && starts_with(url, "https://")))
        return text(409, "{\"error\":\"The file address is neither http nor https.\"}");

    // The first bytes of the package say what it is: a PS4 package carries its content id at 0x40.
    std::string content_id;
    const http::Response head = fetch_(url, 15, 4096, "0-1087");
    if (head.error.empty() && head.status == 206 && head.body.size() >= 0x64 && head.body.compare(0, 4, "\x7f" "CNT") == 0)
        content_id = head.body.substr(0x40, 36);
    else
        log("probe " + url + ": status " + std::to_string(head.status) + " " + head.error);
    if (content_id.empty() && release == "geode-app")
        content_id = "UP9000-PPSA99178_00-GEODETV000000001"; // the app replaces itself: name the title it replaces
    for (char &c : content_id)
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    for (char &c : name)
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    if (starts_with(icon, "https://") && icon.find(':', 8) == std::string::npos)
        icon = "http://" + icon.substr(8);
    if (!starts_with(icon, "http://") || icon.find_first_of("\t\r\n") != std::string::npos)
        icon.clear();

    const std::string id = release.substr(0, 40);
    const std::string request_path = dir_ + "/install-request.txt", result_path = dir_ + "/install-result.txt";
    std::remove(result_path.c_str());
    if (!write_file(request_path, id + "\t" + url + "\t" + content_id + "\t" + name + "\t" + icon + "\n"))
        return text(409, "{\"error\":\"The install request could not be written.\"}");
    if (starter_ == nullptr)
        return text(409, "{\"error\":\"The installer cannot be started here.\"}");
    const long long began = now_seconds();
    const starter::Result started = starter_->start();
    log("installer sent for " + name + ": " + started.detail);
    if (started.outcome != starter::Outcome::sent)
        return text(409, "{\"error\":" + json::quote(started.detail.empty() ? "The installer could not be started." : started.detail) + "}");

    // The app's own update: the console cannot replace a running app, so the app closes and the installer
    // waits for it (see the payload); nobody is left to read the answer.
    if (!wait)
        return text(201, "{\"id\":" + json::quote(id) + "}");
    // The installer answers within a few seconds, then ends.
    std::string answer;
    for (int i = 0; i < 50 && answer.empty(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        std::string text_in;
        if (read_file(result_path, &text_in) && text_in.find('\n') != std::string::npos)
            answer = text_in;
    }
    log("installer answered after " + std::to_string(now_seconds() - began) + " s: " + answer.substr(0, 200));
    if (answer.empty()) // the request is sent; the console just has not been heard from yet
        return text(201, "{\"id\":" + json::quote(id) + "}");
    std::string state, message;
    {
        const std::size_t first = answer.find('\t');
        const std::size_t second = first == std::string::npos ? first : answer.find('\t', first + 1);
        const std::size_t third = second == std::string::npos ? second : answer.find('\t', second + 1);
        if (third != std::string::npos)
        {
            state = answer.substr(first + 1, second - first - 1);
            message = answer.substr(third + 1);
            message = message.substr(0, message.find('\n'));
        }
    }
    if (state == "accepted")
        return text(201, "{\"id\":" + json::quote(id) + "}");
    return text(409, "{\"error\":" + json::quote(message.empty() ? "The console refused the package." : message) + "}");
}

// --- The app's own update: the newest GitHub release, looked up by the app, installed by the payload ---

namespace
{
constexpr const char *kAppFeed = "https://api.github.com/repos/TOSanthony/orbit-atlas/releases?per_page=1";
constexpr const char *kAppReleases = "https://github.com/TOSanthony/orbit-atlas/releases/download/";
} // namespace

namespace
{
// A tiny http file server on this console, so its installer can fetch the update over plain http (it cannot
// use GitHub's https). One file, GET/HEAD with Range, until the stop flag is set or the deadline passes.
int start_file_server(const std::string &path, std::size_t size, std::shared_ptr<std::atomic<bool>> stop)
{
    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0)
        return -1;
    int on = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = 0;
    socklen_t length = sizeof address;
    if (bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof address) != 0 || listen(listener, 4) != 0 ||
        getsockname(listener, reinterpret_cast<sockaddr *>(&address), &length) != 0)
    {
        close(listener);
        return -1;
    }
    const int port = ntohs(address.sin_port);
    std::thread(
        [listener, path, size, stop]
        {
            const long long deadline = static_cast<long long>(std::time(nullptr)) + 3600;
            while (!stop->load() && static_cast<long long>(std::time(nullptr)) < deadline)
            {
                fd_set set;
                FD_ZERO(&set);
                FD_SET(listener, &set);
                timeval wait{1, 0};
                if (select(listener + 1, &set, nullptr, nullptr, &wait) <= 0)
                    continue;
                const int client = accept(listener, nullptr, nullptr);
                if (client < 0)
                    continue;
                std::thread(
                    [client, path, size]
                    {
                        std::vector<char> buffer(2048);
                        const ssize_t got = recv(client, buffer.data(), buffer.size() - 1, 0);
                        if (got > 0)
                        {
                            buffer[static_cast<std::size_t>(got)] = 0;
                            const std::string head(buffer.data());
                            const bool only_head = head.compare(0, 4, "HEAD") == 0;
                            unsigned long long from = 0, to = size ? size - 1 : 0;
                            bool ranged = false;
                            const std::size_t at = head.find("Range: bytes=");
                            if (at == std::string::npos)
                            {
                                const std::size_t lower = head.find("range: bytes=");
                                if (lower != std::string::npos)
                                    ranged = std::sscanf(head.c_str() + lower + 13, "%llu-%llu", &from, &to) >= 1;
                            }
                            else
                                ranged = std::sscanf(head.c_str() + at + 13, "%llu-%llu", &from, &to) >= 1;
                            if (to >= size)
                                to = size - 1;
                            std::string reply;
                            if (from >= size)
                                reply = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                            else
                            {
                                reply = std::string(ranged ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n") +
                                        "Accept-Ranges: bytes\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                                        std::to_string(to - from + 1) + "\r\n";
                                if (ranged)
                                    reply += "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" +
                                             std::to_string(size) + "\r\n";
                                reply += "Connection: close\r\n\r\n";
                            }
                            send(client, reply.data(), reply.size(), MSG_NOSIGNAL);
                            if (!only_head && from < size)
                                if (std::FILE *file = std::fopen(path.c_str(), "rb"))
                                {
                                    std::fseek(file, static_cast<long>(from), SEEK_SET);
                                    unsigned long long left = to - from + 1;
                                    std::vector<char> chunk_data(16384); // on the heap: a thread's stack is small
                                    char *chunk = chunk_data.data();
                                    while (left > 0)
                                    {
                                        const std::size_t want = left < chunk_data.size() ? static_cast<std::size_t>(left) : chunk_data.size();
                                        const std::size_t n = std::fread(chunk, 1, want, file);
                                        if (n == 0 || send(client, chunk, n, MSG_NOSIGNAL) != static_cast<ssize_t>(n))
                                            break;
                                        left -= n;
                                    }
                                    std::fclose(file);
                                }
                        }
                        close(client);
                    })
                    .detach();
            }
            close(listener);
        })
        .detach();
    return port;
}
} // namespace

bool Transport::check_app_release()
{
    std::string error;
    std::string version, url, checksum;
    double size = 0.0;
    const http::Response r = fetch_(kAppFeed, 30, 262144, std::string());
    json::Value doc;
    if (!r.error.empty() || r.status != 200 || !json::parse(r.body, &doc))
        error = r.error.empty() ? "GitHub did not answer (HTTP " + std::to_string(r.status) + ")." : r.error;
    else
    {
        // The release is the newest one; its tag ends with the build number, which is the middle part of the
        // app's content version (01.168.000), so it reads as 1.168.0.
        const json::Value &release = doc.is_array() && !doc.items().empty() ? doc.items().front() : doc;
        const std::string tag = release.text("tag_name");
        const std::size_t dash = tag.rfind('-');
        if (dash != std::string::npos && dash + 1 < tag.size() && tag.size() - dash < 7 &&
            tag.find_first_not_of("0123456789", dash + 1) == std::string::npos)
            version = "1." + std::to_string(std::atoi(tag.c_str() + dash + 1)) + ".0";
        for (const json::Value &file : release["assets"].items())
        {
            const std::string name = file.text("name");
            if (name.size() > 10 && name.compare(0, 6, "Geode-") == 0 && name.compare(name.size() - 4, 4, ".pkg") == 0)
            {
                url = file.text("browser_download_url");
                checksum = file.text("digest");
                if (checksum.compare(0, 7, "sha256:") == 0)
                    checksum = checksum.substr(7);
                size = file.number("size");
                break;
            }
        }
        if (version.empty() || url.compare(0, std::strlen(kAppReleases), kAppReleases) != 0 || url.find_first_of("?# \\") != std::string::npos)
            error = "The release on GitHub has no Géode package.";
    }
    std::lock_guard<std::mutex> lock(mutex_);
    app_checked_ = static_cast<double>(std::time(nullptr)); // the screen compares with the real clock
    app_error_ = error;
    app_phase_ = error.empty() ? "checked" : "error";
    if (error.empty())
    {
        app_latest_ = version;
        app_url_ = url;
        app_checksum_ = checksum;
        app_size_ = size;
    }
    return error.empty();
}

std::string Transport::app_status_json() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::string out = "{\"available\":true,\"installed\":\"none\",\"busy\":false";
    out += ",\"phase\":" + json::quote(app_phase_);
    out += ",\"error\":" + json::quote(app_error_);
    out += ",\"latestVersion\":" + json::quote(app_latest_);
    out += ",\"checksum\":" + json::quote(app_checksum_);
    out += ",\"size\":" + std::to_string(static_cast<long long>(app_size_));
    out += ",\"checkedAt\":" + std::to_string(static_cast<long long>(app_checked_));
    out += ",\"updateAvailable\":" + std::string(app_latest_.empty() ? "false" : "true");
    return out + "}";
}

http::Response Transport::tv_app(const http::Request &request)
{
    if (request.method == "POST")
    {
        json::Value body;
        json::parse(request.body, &body);
        const std::string action = body.text("action");
        if (action == "check")
            check_app_release();
        else if (action == "install")
        {
            if (app_url_.empty() && !check_app_release())
                return text(409, "{\"error\":" + json::quote(app_error_) + "}");
            std::string url;
            double expected = 0.0;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                url = app_url_;
                expected = app_size_;
            }
            // The console's installer only takes plain http and GitHub is https: the NAS keeps the package and serves
            // it like a game. Without a NAS, the app downloads it and serves it from this console.
            std::string nas;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                nas = nas_url_;
            }
            const std::size_t marker = url.find("/download/"), tag_end = marker == std::string::npos ? marker : url.find('/', marker + 10);
            const std::size_t route = nas.find("r=nas");
            if (route != std::string::npos && tag_end != std::string::npos)
            {
                const std::string tag = url.substr(marker + 10, tag_end - marker - 10);
                const std::string served = nas.substr(0, route) + "r=app&tag=" + tag;
                log("app update: from the NAS " + served);
                // The NAS fetches the package from GitHub first; the console only gets the address once it is complete.
                const http::Response ready = fetch_(served + "&prepare=1", 900, 4096, std::string());
                log("app update: NAS answered " + std::to_string(ready.status) + " " + ready.error + " " + ready.body.substr(0, 120));
                if (!ready.error.empty() || ready.status != 200 || ready.body.find("\"ready\":true") == std::string::npos)
                    return text(409, "{\"error\":" +
                                         json::quote(ready.error.empty() ? "The NAS could not download the update from GitHub." : ready.error) + "}");
                const http::Response done = submit_install("geode-app", served, "G\xC3\xA9ode", std::string(), false, false);
                if (done.status != 201)
                    return done;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    app_phase_ = "installing";
                }
                // The console cannot replace an application while it runs: Géode closes once the installer has the
                // package, and the new version starts from the home screen when the installation is done.
                std::thread(
                    [this]()
                    {
                        std::this_thread::sleep_for(std::chrono::seconds(4));
                        log("app update: closing so the console can replace it");
                        if (quit_)
                            quit_();
                        else
                            std::_Exit(0);
                    })
                    .detach();
                return text(200, app_status_json());
            }
            log("app update: downloading " + url);
            const std::string local = dir_ + "/geode-update.pkg";
            const std::string part = local + ".part";
            const http::Response file = fetch_(url, 900, 0, "file:" + part);
            std::size_t got = 0;
            char magic[4] = {0, 0, 0, 0};
            if (std::FILE *f = std::fopen(part.c_str(), "rb"))
            {
                std::fseek(f, 0, SEEK_END);
                got = static_cast<std::size_t>(std::ftell(f));
                std::fseek(f, 0, SEEK_SET);
                if (std::fread(magic, 1, 4, f) != 4)
                    got = 0;
                std::fclose(f);
            }
            log("app update: got " + std::to_string(got) + " bytes, status " + std::to_string(file.status) + " " + file.error);
            if (!file.error.empty() || file.status != 200 || got < 0x100 || std::memcmp(magic, "\x7f" "CNT", 4) != 0 ||
                (expected > 0.0 && static_cast<double>(got) != expected))
            {
                std::remove(part.c_str());
                return text(409, "{\"error\":" + json::quote(file.error.empty() ? "The update could not be downloaded from GitHub." : file.error) + "}");
            }
            std::remove(local.c_str());
            if (std::rename(part.c_str(), local.c_str()) != 0)
                return text(409, "{\"error\":\"The update could not be saved on the console.\"}");
            if (app_server_stop_)
                app_server_stop_->store(true);
            app_server_stop_ = std::make_shared<std::atomic<bool>>(false);
            log("app update: saved, starting the file server");
            const int port = start_file_server(local, got, app_server_stop_);
            log("app update: file server on port " + std::to_string(port));
            if (port <= 0)
                return text(409, "{\"error\":\"The update could not be offered to the console's installer.\"}");
            // The installer payload installs it; the package carries its own icon and name.
            const http::Response done = submit_install("geode-app", "http://127.0.0.1:" + std::to_string(port) + "/Geode.pkg",
                                                       "G\xC3\xA9ode", std::string(), false);
            if (done.status != 201)
                return done;
            std::lock_guard<std::mutex> lock(mutex_);
            app_phase_ = "installing";
        }
    }
    return text(200, app_status_json());
}

namespace
{
// The console's own address on the local network (what its network card would use to reach a neighbour):
// a datagram socket "connected" to a neighbour's address sends nothing, it only picks the interface.
std::string console_address()
{
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return {};
    std::string out;
    sockaddr_in to;
    std::memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(9);
    ::inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0)
    {
        sockaddr_in me;
        socklen_t size = sizeof me;
        char text_ip[INET_ADDRSTRLEN] = {0};
        if (::getsockname(fd, reinterpret_cast<sockaddr *>(&me), &size) == 0 &&
            ::inet_ntop(AF_INET, &me.sin_addr, text_ip, sizeof text_ip) != nullptr && std::strcmp(text_ip, "0.0.0.0") != 0)
            out = text_ip;
    }
    ::close(fd);
    return out;
}
} // namespace

http::Response Transport::send(const http::Request &request)
{
    const std::string &p = request.path;
    const bool get = request.method == "GET", post = request.method == "POST";
    if (get && p == "/api/v1/system")
    {
        ensure_loaded();
        refresh_index_if_stale();
        return system_report();
    }
    if (get && p == "/api/v1/sources")
        return sources_report();
    if (post && p == "/api/v1/sources")
        return save_sources(request);
    if (p == "/api/v1/catalog/updates" && (get || post))
    {
        // The catalogue is the NAS's index: refreshing is reading it again, right now.
        std::string error;
        if (post)
        {
            bool have;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                have = !nas_url_.empty();
            }
            if (!have)
                error = "No server is set up.";
            else if (refreshing_.exchange(true))
                error = "A refresh is already running.";
            else
            {
                const bool ok = refresh_index();
                refreshing_ = false;
                if (ok)
                    start_prefetch();
                else
                    error = "The server could not be reached.";
            }
        }
        std::lock_guard<std::mutex> lock(mutex_);
        int games = 0;
        for (const Entry &e : entries_)
            games += e.addon ? 0 : 1;
        const long long checked = indexed_at_ > 0 ? static_cast<long long>(std::time(nullptr)) - (now_seconds() - indexed_at_) : 0;
        return text(200, "{\"available\":true,\"busy\":false,\"cached\":false,\"revision\":" + std::to_string(revision_) +
                             ",\"gameCount\":" + std::to_string(games) + ",\"checkedAt\":" + std::to_string(checked) +
                             ",\"checkAfter\":0,\"error\":" + json::quote(error) + "}");
    }
    if (get && p == "/api/v1/catalog")
        return catalogue(false);
    if (get && p == "/api/v1/addons")
        return catalogue(true);
    if (get && starts_with(p, "/api/v1/art/"))
    {
        const std::string rest = p.substr(12);
        const std::size_t slash = rest.find('/');
        if (slash == std::string::npos)
            return text(404, "{\"error\":\"Unknown picture.\"}");
        return art(rest.substr(0, slash), rest.substr(slash + 1));
    }
    if (p == "/api/v1/favorites" && (get || post))
        return favourites(request);
    if (get && p == "/api/v1/filters")
        return text(200, "[]");
    if (get && p == "/api/v1/open-request")
        return text(200, "{\"gameId\":\"\"}");
    if (get && p == "/api/v1/session")
        // The app is its own session: the pictures are asked for only once it holds a token.
        return text(200, "{\"token\":\"" + std::string(64, '0') + "\",\"pairCode\":\"\",\"address\":" + json::quote(console_address()) + "}");
    if (p == "/api/v1/tv-app" && (get || post))
        return tv_app(request);
    if (p == "/api/v1/library")
        return text(200, "{\"status\":\"ready\",\"games\":[]}");
    return forward(request);
}

} // namespace orbit::direct
