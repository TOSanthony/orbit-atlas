// Orbit Store TV app - Console entry point.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opens the display, controller and sound, connects to the Orbit backend on
// this console's loopback address, then runs the storefront every frame:
// read input, update, play the sounds it asked for, draw, present. Adapted
// from ps5-homebrew-ui's src/main.cpp.

#include "audio/cues.hpp"
#include "audio/mixer.hpp"
#include "audio/stream_ring.hpp"
#include "orbit/trailer.hpp"
#include "yt/log.hpp"
#include "yt/player.hpp"
#include "core/input.hpp"
#include "core/save_file.hpp"
#include "core/version.hpp"
#include "gfx/renderer.hpp"
#include "orbit/art.hpp"
#include "orbit/direct.hpp"
#include "orbit/gl_textures.hpp"
#include "orbit/vitrine_art.hpp"
#include "orbit/http.hpp"
#include "orbit/i18n.hpp"
#include "orbit/themes/geode/look.hpp"
#include "orbit/mark.hpp"
#include "orbit/themes/geode/screens.hpp"
#include "orbit/themes/clair/screens.hpp"
#include "orbit/starter.hpp"
#include "orbit/store.hpp"
#include "orbit/theme_choice.hpp"
#include "orbit/themes/geode/ui.hpp"
#include "platform/ps5/audio_out.hpp"
#include "platform/ps5/display_egl.hpp"
#include "platform/ps5/pad.hpp"
#include "platform/ps5/system.hpp"
#include "ui/fonts.hpp"
#include "yt/http.hpp"

#include <GL/glcorearb.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <span>
#include <string>

extern "C" int sceSystemServiceLaunchWebBrowser(const char *uri, void *parameters);
extern "C" int sceSystemServiceParamGetInt(int param_id, int *value);

namespace
{

constexpr const char *kAssets = "/app0/assets";
constexpr const char *kBackend = "127.0.0.1";
constexpr std::uint16_t kPort = 34177; // config/network.json, as the backend
constexpr const char *kBrowserUrl = "http://127.0.0.1:34177/";

// The trailer's decoded sound goes into this ring; the mixer reads it on the audio thread.
class RingSink final : public yt::AudioSink
{
  public:
    explicit RingSink(hui::audio::StreamRing &ring) : ring_(ring)
    {
    }
    std::size_t write(const float *stereo, std::size_t frames) override
    {
        return ring_.write(stereo, frames);
    }
    std::size_t buffered() const override
    {
        return ring_.available();
    }
    void drain() override
    {
        ring_.drain();
    }

  private:
    hui::audio::StreamRing &ring_;
};


bool load_font(hui::gfx::Renderer &renderer, const char *name, hui::gfx::Font *font,
               hui::ui::FontRef *ref)
{
    std::string data;
    const std::string path = std::string(kAssets) + "/fonts/" + name;
    if (!hui::save::read_file(path, &data) || !font->load(data))
    {
        hui::sys::log("[ORBIT] font %s failed: %s", name, font->error().c_str());
        return false;
    }
    ref->font = font;
    ref->texture = renderer.batch().create_font_texture(*font);
    return true;
}

std::string today()
{
    // Days since 1970 to a civil date (H. Hinnant's algorithm): the console's
    // C library has no gmtime_r.
    const long long days = static_cast<long long>(std::time(nullptr)) / 86400;
    const long long z = days + 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const long long doe = z - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long day = doy - (153 * mp + 2) / 5 + 1;
    const long long month = mp < 10 ? mp + 3 : mp - 9;
    const long long year = yoe + era * 400 + (month <= 2 ? 1 : 0);
    char text[16];
    std::snprintf(text, sizeof(text), "%04lld-%02lld-%02lld", year, month, day);
    return text;
}

// Every store.set_log()/art.set_log() line, appended as plain text (read it over
// FTP at /download0/orbit-store/tvapp.log: the console's own klog is not kept anywhere
// a person can fetch it). Capped; the old file becomes tvapp.prev.log. Same
// convention as orbit_store.elf's own orbit.log/art.log (backend/diagnostics.c,
// backend/art.c): plain appended lines, size-capped, one rotation kept.
void write_tv_log(const std::string &line)
{
    static constexpr const char *kPath = "/download0/orbit-store/tvapp.log";
    static constexpr const char *kPrevPath = "/download0/orbit-store/tvapp.prev.log";
    const long long now = static_cast<long long>(std::time(nullptr));
    const long long seconds_today = now % 86400;
    char text[420];
    const int length = std::snprintf(text, sizeof(text), "%sT%02lld:%02lld:%02lldZ %s\n",
                                      today().c_str(), seconds_today / 3600,
                                      (seconds_today / 60) % 60, seconds_today % 60,
                                      line.c_str());
    if (length <= 0)
        return;
    if (std::FILE *f = std::fopen(kPath, "a"))
    {
        std::fwrite(text, 1, static_cast<std::size_t>(length) < sizeof(text) ? static_cast<std::size_t>(length) : sizeof(text) - 1, f);
        const long size = std::ftell(f);
        std::fclose(f);
        if (size > 128 * 1024)
        {
            std::remove(kPrevPath); // a rename over an existing file fails on the console
            std::rename(kPath, kPrevPath);
        }
    }
}

// Whether a URL's host is one of Sony's own (patch/update) hosts - the only ones Settings > "The
// app's DNS" is meant for (see own_dns()'s own comment): never the NAS, never GitHub. Nothing in
// this app fetches one of these yet (Géode still shows game updates as unsupported), but the DNS
// side of that feature is ready for when it is added, rather than needing to be built then too.
bool is_sony_update_host(const std::string &url)
{
    const std::size_t scheme = url.find("://");
    if (scheme == std::string::npos)
        return false;
    const std::size_t start = scheme + 3;
    const std::size_t end = url.find_first_of("/:", start);
    const std::string host = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    static constexpr const char *kSuffix = ".playstation.net";
    const std::size_t n = std::strlen(kSuffix);
    return host == "playstation.net" || (host.size() > n && host.compare(host.size() - n, n, kSuffix) == 0);
}

} // namespace

int main()
{
    using namespace hui;
    sys::log("[ORBIT] entry");

    // 4K when the OpenGL runtime can choose its size, else its fixed profile.
    ps5::Display display;
    const bool modes = ps5::Display::supports_display_modes();
    if (!(modes && display.open(3840, 2160)) && !display.open(1920, 1080))
    {
        sys::log("[ORBIT] fatal: display open failed");
        sys::park();
    }
    sys::log("[ORBIT] display %dx%d", display.width(), display.height());

    gfx::Renderer renderer;
    gfx::Font light;
    gfx::Font regular;
    gfx::Font medium;
    gfx::Font semibold;
    orbit::Type type;
    if (!renderer.init() ||
        !load_font(renderer, "inter-display-light.huifont", &light, &type.light) ||
        !load_font(renderer, "inter-regular.huifont", &regular, &type.regular) ||
        !load_font(renderer, "inter-medium.huifont", &medium, &type.medium) ||
        !load_font(renderer, "inter-semibold.huifont", &semibold, &type.semibold))
    {
        sys::log("[ORBIT] fatal: renderer init failed");
        sys::park();
    }
    // The other interfaces' faces. Without one, that interface draws in Inter.
    gfx::Font xlight;
    gfx::Font tight_light;
    gfx::Font tight_medium;
    gfx::Font sora;
    gfx::Font sora_semibold;
    gfx::Font tight_semibold;
    if (!load_font(renderer, "inter-tight-extralight.huifont", &xlight, &type.xlight))
        type.xlight = type.light;
    if (!load_font(renderer, "inter-tight-light.huifont", &tight_light, &type.tight_light))
        type.tight_light = type.light;
    if (!load_font(renderer, "inter-tight-medium.huifont", &tight_medium, &type.tight_medium))
        type.tight_medium = type.medium;
    if (!load_font(renderer, "sora-regular.huifont", &sora, &type.sora))
        type.sora = type.regular;
    if (!load_font(renderer, "sora-semibold.huifont", &sora_semibold, &type.sora_semibold))
        type.sora_semibold = type.semibold;
    if (!load_font(renderer, "inter-tight-semibold.huifont", &tight_semibold, &type.cinema))
        type.cinema = type.semibold;
    // The kit's six slots, for controller glyphs and the on-screen keyboard.
    ui::Fonts fonts;
    fonts.regular = type.regular;
    fonts.semibold = type.semibold;
    fonts.display = type.light;
    fonts.mono = type.medium;
    fonts.pixel = type.regular;
    fonts.hand = type.regular;

    orbit::GlTextures textures(renderer.batch());
    const std::uint32_t mark = textures.create(orbit::mark::render(128));
    const std::uint32_t loader_mark = textures.create(orbit::mark::render(256, 0.32f));
    orbit::VitrineArt vitrine;
    orbit::load_vitrine_art(textures, kAssets, &vitrine);

    ps5::Pad pad;
    pad.open();
    pad.set_light_bar(0x2a, 0x6d, 0xf4);
    InputTracker tracker;
    audio::Mixer mixer;
    mixer.set_bus_gain(audio::Bus::ui, 1.0f); // the recordings play at their own level
    // A trailer's sound: a stream on the music bus (slot 1), attached before the audio thread starts.
    audio::StreamRing trailer_ring(1u << 16);
    mixer.attach_stream(1, &trailer_ring);
    mixer.set_bus_gain(audio::Bus::music, 1.0f);
    mixer.set_stream_gain(0, 0.0f, 0.0f);
    mixer.set_stream_gain(1, 1.0f, 0.0f);
    ps5::AudioOut audio_out;
    audio_out.start(mixer);
    audio::SoundBank sounds;
    int applied_volume = -1; // the volume last sent to the mixer
    const auto bank = sounds.load(std::string(kAssets) + "/audio/sfx");
    sys::log("[ORBIT] sounds files=%d rejected=%d", bank.files, bank.rejected);
    for (const std::string &problem : bank.errors)
        sys::log("[ORBIT] sound rejected: %s", problem.c_str());

    orbit::http::SocketTransport transport(kBackend, kPort);
    // When Orbit isn't running, the app starts it through the jailbreak's ELF
    // loader: the copy Orbit saved, or the one in this package if newer.
    orbit::starter::LoaderStarter starter({}, orbit::starter::LoaderStarter::kLoaderPort,
                                          [](const std::string &line)
                                          { sys::log("[ORBIT] %s", line.c_str()); });
    // The persistent self-update service (installer/geode_updated.c): takes root once when it starts
    // and never gives it back, unlike the one-shot installer payload above, which reliably crashed the
    // console shortly after a self-update on real hardware even once that same precaution was tried.
    // No saved copy is ever handed over for this one (it has nothing to announce): the app always
    // sends the copy bundled here when nothing answers its socket.
    orbit::starter::LoaderStarter updater_starter(
        orbit::starter::Locations{"/data/orbit-store/geode_updated.elf", "/data/orbit-store/geode-updated-version.txt",
                                  "/app0/orbit/geode_updated.elf", "/app0/orbit/geode-updated-version.txt"},
        orbit::starter::LoaderStarter::kLoaderPort,
        [](const std::string &line) { sys::log("[ORBIT] %s", line.c_str()); });
    // The interface and language chosen in App settings → Appearance, kept on this console.
    orbit::geode::look::load(orbit::geode::look::kPrefsPath);
    // The filters and sort of Browse, Apps and Add-ons, kept next to it.
    orbit::geode::BrowseScreen::set_prefs_path(orbit::geode::look::kBrowsePrefsPath);
    sys::log("[ORBIT] appearance path=%s", orbit::geode::look::kPrefsPath);
    // The language, before anything shows or reports text: the one chosen, else the
    // console's own. SCE_SYSTEM_SERVICE_PARAM_ID_LANG is 1; English when Orbit has no catalogue.
    int system_language = 1;
    if (sceSystemServiceParamGetInt(1, &system_language) != 0)
        system_language = 1;
    orbit::i18n::set_system(orbit::i18n::from_system(system_language));
    const std::string language(orbit::geode::look::prefs().language.empty() ? orbit::i18n::system()
                                                                      : orbit::geode::look::prefs().language);
    if (!orbit::i18n::load(std::string(kAssets) + "/i18n", language))
        hui::sys::log("[ORBIT] language %s unavailable; using English", language.c_str());
    hui::sys::log("[ORBIT] language=%s system=%d", orbit::i18n::language().data(), system_language);

    // The app answers the catalogue, the pictures and the sources itself, from the server's index; the
    // service (payload) is only started when a call needs it (downloads, installs).
    // direct_ptr: set right after direct is constructed, below - the fetch function only ever runs
    // afterwards, on a worker thread, once direct exists, but it is built as one of direct's own
    // constructor arguments, so it cannot capture direct itself yet.
    orbit::direct::Transport *direct_ptr = nullptr;
    orbit::direct::Transport direct(transport, &starter, "/download0/orbit-store",
                                    [&direct_ptr](const std::string &url, long timeout_s, std::size_t max_bytes, const std::string &range)
                                    {
                                        yt::http::Request request;
                                        request.url = url;
                                        if (range.compare(0, 5, "file:") == 0)
                                            request.save_to = range.substr(5); // a big download goes straight to a file
                                        else if (!range.empty())
                                            request.headers.push_back({"Range", "bytes=" + range});
                                        if (url.compare(0, 23, "https://api.github.com/") == 0)
                                        {
                                            // GitHub's API refuses a request with no User-Agent.
                                            request.headers.push_back({"User-Agent", "Geode"});
                                            request.headers.push_back({"Accept", "application/vnd.github+json"});
                                        }
                                        if (direct_ptr && direct_ptr->own_dns() && is_sony_update_host(url))
                                            request.doh = true;
                                        request.timeout_s = timeout_s;
                                        request.max_bytes = max_bytes;
                                        yt::http::Response reply = yt::http::perform(request);
                                        orbit::http::Response out;
                                        out.status = static_cast<int>(reply.status);
                                        out.body = std::move(reply.body); // no second copy of a large package
                                        out.error = reply.error;
                                        return out;
                                    },
                                    &updater_starter);
    direct_ptr = &direct;
    direct.set_quit([] { hui::sys::quit(); });
    direct.set_log([](const std::string &line) { sys::log("[ORBIT] %s", line.c_str()); write_tv_log(line); });
    // direct::Transport::tv_app() still parks the self-update service for Géode's own update (points at
    // Package Installer instead - see its own comment on why), but the same persistent payload is also
    // now how Settings > Catalogue > "Jeux installés détectés" gets its answer (this app's own sandbox
    // blocks every direct attempt - see library_report()'s comment), so it does need to actually run.
    direct.ensure_updater_running();
    orbit::Store store(direct, &starter);
    orbit::ArtCache art(direct, textures);
    art.set_log([](const std::string &line) { sys::log("[ORBIT] %s", line.c_str()); write_tv_log(line); });
    store.set_log([](const std::string &line) { sys::log("[ORBIT] %s", line.c_str()); write_tv_log(line); });
    store.start();
    art.start();

    // SCE_SYSTEM_SERVICE_PARAM_ID_TIME_ZONE (4, minutes) and _SUMMERTIME (5), for
    // Crossbar's ribbons that follow the time of day.
    int zone = 0;
    int summer = 0;
    if (sceSystemServiceParamGetInt(4, &zone) != 0)
        zone = 0;
    if (sceSystemServiceParamGetInt(5, &summer) != 0)
        summer = 0;
    orbit::geode::look::set_utc_offset(zone + (summer != 0 ? 60 : 0));
    // Clair keeps its own, separate look:: state (owner, 2026-12-30: this was
    // never set here, so its clock stayed at the default 0 - UTC - a fixed
    // hour (or more, in summer time) behind the console's actual clock).
    orbit::clair::look::set_utc_offset(zone + (summer != 0 ? 60 : 0));
    orbit::Context context(type, fonts, store, art);
    yt::log::open("/download0/orbit-store/trailer.log");
    yt::log::set_sink([](const char *text) { write_tv_log(std::string("yt: ") + text); });
    RingSink trailer_sink(trailer_ring);
    orbit::Trailer trailer(&trailer_sink);
    trailer.set_textures([&renderer](int w, int h, const std::uint8_t *rgba) { return renderer.batch().create_texture(w, h, rgba); },
                         [](std::uint32_t name) { const GLuint n = name; glDeleteTextures(1, &n); });
    context.trailer = &trailer;
    context.mark = mark;
    context.loader_mark = loader_mark;
    context.vitrine = vitrine;
    context.today = today();
    context.system_language = system_language;
    context.language_dir = std::string(kAssets) + "/i18n";
    // The package's param.json, where the sandbox lets the app read it; else the copy in its assets, or the
    // sandbox's own path of it.
    context.app_version = read_content_version("/app0/sce_sys/param.json");
    if (context.app_version.empty())
    {
        std::string text;
        if (hui::save::read_file(std::string(kAssets) + "/version.txt", &text))
            context.app_version = hui::content_version("\"contentVersion\":\"" + text.substr(0, text.find_first_of("\r\n")) + "\"");
    }
    if (context.app_version.empty())
        context.app_version = read_content_version("/mnt/sandbox/PPSA99178_000/app0/sce_sys/param.json");
    context.open_browser = []
    { return sceSystemServiceLaunchWebBrowser(kBrowserUrl, nullptr) == 0; };
    context.open_download = [](const orbit::BrowserSelection &selection)
    {
        const std::string url = orbit::browser_handoff_url(selection);
        return !url.empty() && sceSystemServiceLaunchWebBrowser(url.c_str(), nullptr) == 0;
    };
    const std::size_t theme = orbit::theme_choice::load();
    std::unique_ptr<orbit::AppIface> app = theme == orbit::theme_choice::find("clair")
                                                ? orbit::clair::make_app(context)
                                                : orbit::geode::make_app(context);
    orbit::Frame frame;
    frame.glass_texture = renderer.glass_texture();
    sys::log("[ORBIT] ready version=%s", context.app_version.c_str());

    std::int64_t last = sys::monotonic_us();
    std::uint64_t frames = 0;
    PadSample samples[64];
    ui::Feedback feedback;
    for (;;)
    {
        const std::int64_t now = sys::monotonic_us();
        float dt = frames == 0 ? 1.0f / 60.0f : static_cast<float>(now - last) / 1e6f;
        last = now;
        if (dt > 0.05f)
            dt = 0.05f; // a hitch must not teleport the animations
        const std::size_t count = pad.read(samples);
        const InputFrame input = tracker.update(std::span<const PadSample>(samples, count),
                                                static_cast<std::uint64_t>(now));
        feedback.clear();
        store.tick();
        app->update(input, dt, feedback);
        if (context.sound_volume != applied_volume) // the Settings volume bar
        {
            applied_volume = context.sound_volume;
            const float level = static_cast<float>(applied_volume) / 100.0f;
            mixer.set_bus_gain(audio::Bus::ui, level);
            mixer.set_bus_gain(audio::Bus::sfx, level);
        }
        if (context.sounds_on)
            for (const audio::CueEvent &event : feedback.cues)
                sounds.play(mixer, audio::SoundSet::glass, event);
        if (feedback.rumble_strength > 0.0f)
            pad.rumble(feedback.rumble_strength, feedback.rumble_seconds);
        pad.tick(dt);

        frame.reset();
        app->draw(frame);
        renderer.begin();
        renderer.backdrop(frame.backdrop);
        renderer.draw(frame.scene);
        if (frame.glass)
            renderer.glass();
        renderer.draw(frame.overlay);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        renderer.present(0, display.width(), display.height());
        if (!display.swap())
        {
            sys::log("[ORBIT] fatal: swap failed frame=%llu error=%s",
                     static_cast<unsigned long long>(frames),
                     ps5::egl_error_name(display.last_error()));
            sys::park();
        }
        if (++frames == 1)
            sys::log("[ORBIT] first frame, splash hidden=%d", sys::hide_splash_screen() ? 1 : 0);
    }
}
