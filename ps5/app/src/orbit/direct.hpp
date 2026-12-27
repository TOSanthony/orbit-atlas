// Géode TV app - The app's own answers to the service API, so it needs no payload to browse.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A http::Transport the Store and the art cache use in place of the socket to the Orbit service. It answers
// the catalogue, the pictures, the sources, the favourites and the system report itself, from the server's
// game index (api.php?r=nas) fetched with the app's own HTTP client, and keeps the covers and backgrounds on
// the console's disk. A download is handed to the one-shot installer payload (installer/geode_install.c):
// the app writes the request, sends the payload, and reads its answer.

#pragma once

#include "orbit/http.hpp"
#include "orbit/starter.hpp"

#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace orbit::direct
{

// GETs a URL (the console's libcurl; a stub in tests). Called from worker threads. `range` ("0-1087") asks
// for those bytes only; empty for the whole file.
using Fetch = std::function<http::Response(const std::string &url, long timeout_s, std::size_t max_bytes,
                                           const std::string &range)>;

class Transport final : public http::Transport
{
  public:
    // `service` is unused now (kept for the tests' sake); `starter` sends the installer payload (may be null).
    // `dir` is where this app keeps its files ("/download0/orbit-store"); pictures go in `dir`/art.
    // `updater_starter` sends the persistent self-update service (installer/geode_updated.c) when this
    // app's own self-update needs one running; may be null, in which case the app's own update just
    // points at Package Installer without trying to start anything.
    // `library_starter` sends the persistent installed-games service (installer/geode_library.c), the
    // only thing that can actually read app.db or /user/app on real hardware (this process' own sandbox
    // blocks both - see library_report()'s comment); may be null, in which case library_report() always
    // answers an empty, non-busy list, since nothing could ever fill it in.
    Transport(http::Transport &service, starter::Starter *starter, std::string dir, Fetch fetch,
             starter::Starter *updater_starter = nullptr, starter::Starter *library_starter = nullptr);
    ~Transport() override;

    // Sends the persistent self-update service through the ELF loader. Harmless to call when one is
    // already running (its own lock file makes the new copy exit at once) or repeatedly; meant to be
    // called once at app startup, in the background, so it is already up by the time it is needed.
    // Blocks while the payload is sent; call it from a worker thread.
    void ensure_updater_running();

    // Sends the persistent installed-games service through the ELF loader, on its own background
    // thread (unlike ensure_updater_running(), this one is actually needed - see main.cpp - so it
    // manages its own thread rather than asking the caller to). Harmless to call repeatedly: the
    // service's own lock file makes a second copy exit at once.
    void ensure_library_service_running();

    void set_log(std::function<void(const std::string &)> log);
    void set_quit(std::function<void()> quit) { quit_ = std::move(quit); } // closes the app the way the system expects
    http::Response send(const http::Request &request) override;

    // Pictures: the lowest-level pieces, public for tests.
    static std::string resolve(const std::string &base, const std::string &reference);
    static const char *picture_type(const std::string &bytes); // "image/png", ... or "" when not a picture

  private:
    struct Entry
    {
        std::string id, game_id, title_id, title, platform, url, filename;
        double size = 0.0;
        bool addon = false;
        std::string view; // the JSON object the catalogue lists for it
        std::string cover, hero;
        std::string age_rating_logo; // PEGI/ESRB/… badge (server/lib/Igdb.php), cached like the cover
        std::vector<std::string> shots, thumbs;
    };

    http::Response answer(const http::Request &request, bool *handled);
    http::Response system_report();
    http::Response sources_report();
    http::Response save_sources(const http::Request &request);
    http::Response catalogue(bool addons);
    http::Response favourites(const http::Request &request);
    http::Response art(const std::string &game_id, const std::string &kind);
    http::Response forward(const http::Request &request);
    http::Response install(const http::Request &request);
    http::Response submit_install(const std::string &id, std::string url, std::string name, std::string icon, bool allow_https,
                                bool wait = true);
    void report_download(const std::string &release_id);
    http::Response tv_app(const http::Request &request);
    void download_app_update(std::string url, double expected);
    std::string storage_json() const;
    http::Response library_report();
    long long art_cache_bytes(bool clear);
    bool check_app_release();
    std::string app_status_json() const;
    http::Response text(int status, std::string body) const;

    void load_state();
    void save_state();
    void ensure_loaded();
    void refresh_index_if_stale();
    bool refresh_index(const std::string *saved = nullptr);
    void start_prefetch();
    void prefetch_worker();
    const Entry *find_locked(const std::string &game_id) const;
    std::string art_path(const std::string &title, const char *kind, const char *type) const;
    bool read_cached(const std::string &title, const char *kind, std::string *bytes, std::string *type) const;
    bool download_picture(const std::string &title, const char *kind, const std::string &url, std::string *bytes,
                          std::string *type);
    void log(const std::string &line) const;

    http::Transport &service_;
    starter::Starter *starter_;
    starter::Starter *updater_starter_;
    starter::Starter *library_starter_;
    long long library_asked_at_ = 0; // monotonic seconds; 0 means "never asked yet"
    std::string dir_;
    Fetch fetch_;
    std::function<void(const std::string &)> log_;
    std::function<void()> quit_;

    mutable std::mutex mutex_;
    std::string nas_url_;
    std::vector<std::string> favourites_;
    std::vector<Entry> entries_;
    std::map<std::string, std::size_t> by_game_; // gameId -> first non-add-on entry (or any)
    std::string nas_error_;
    long long revision_ = 0;
    std::string index_digest_;
    long long indexed_at_ = 0;
    std::atomic<bool> refreshing_{false};
    bool loaded_ = false;
    // The newest Geode release on GitHub, read by the app itself (no payload needed to look).
    std::string app_latest_, app_url_, app_checksum_, app_phase_ = "idle", app_error_;
    bool sounds_off_ = false; // menu sounds muted, saved in sounds.txt with the volume
    int sound_volume_ = 50;
    bool ps4_hidden_ = false, ps4_loaded_ = false; // hide the PS4 games, saved in ps4-hidden.txt
    double app_size_ = 0.0, app_checked_ = 0.0;
    std::shared_ptr<std::atomic<bool>> app_server_stop_; // the file server offering the update to the installer
    bool first_try_ = false;
    // The app's own update, downloaded here (not through the NAS) and installed from that local file.
    std::atomic<bool> app_download_busy_{false};
    std::atomic<double> app_received_{0.0};

    // The picture download pass.
    std::vector<std::pair<std::string, const char *>> queue_; // title, "cover" or "hero" (guarded by mutex_)
    std::vector<std::string> queue_urls_;
    std::size_t queue_next_ = 0;
    int art_total_ = 0;
    std::atomic<int> art_done_{0};
    std::atomic<int> art_workers_{0};
    std::atomic<bool> art_ready_{true};
    bool art_reported_ = false;

    std::mutex threads_mutex_;
    std::vector<std::thread> threads_; // joined by the destructor: nothing outlives the transport
    std::atomic<bool> stopping_{false};
};

} // namespace orbit::direct
