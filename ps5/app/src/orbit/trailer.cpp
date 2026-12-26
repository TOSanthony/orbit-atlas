// Orbit Store TV app - A game's trailer, played from YouTube in the popup.
// Adapted from ytps5's service (do_video), GPL-3.0-or-later.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/trailer.hpp"

#include "yt/codec.hpp"
#include "yt/decipher.hpp"
#include "yt/http.hpp"
#include "yt/innertube.hpp"
#include "yt/log.hpp"

#include "third_party/yyjson/yyjson.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <pthread.h>

namespace orbit
{

namespace
{
constexpr std::size_t kWorkerStack = 1u << 20; // the TLS and JSON work wants more than the default
constexpr int kAttemptsPerClient = 3;
} // namespace

struct Trailer::Impl
{
    mutable std::mutex mutex;
    State state = State::idle;
    std::string stage;
    std::string error;
    std::unique_ptr<yt::Player> opened; // handed over by the worker
    std::unique_ptr<yt::Player> player; // the frame thread's
    std::atomic<std::uint64_t> generation{0};
    yt::AudioSink *audio = nullptr;
    pthread_t worker{};
    bool worker_started = false;

    struct Job
    {
        std::shared_ptr<Impl> impl;
        std::string id;
        std::uint64_t generation;
        std::string stream;
    };

    void set_stage(std::uint64_t gen, const char *text)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (gen == generation.load())
            stage = text;
    }
    void fail(std::uint64_t gen, std::string text)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (gen != generation.load())
            return;
        state = State::failed;
        error = std::move(text);
        stage.clear();
    }

    // The worker: player info, the best stream that opens, then the player.
    void resolve(const std::string &video_id, std::uint64_t gen, const std::string &stream)
    {
        yt::log::line("trailer: request id=%s", video_id.c_str());
        // Direct-from-YouTube with THIS app's own InnerTube client was tried
        // forced-on as a test (2026-12-25): every client in kPlayerClients
        // (VISIONOS, the embedded player, both TV variants, WEB) came back
        // blocked - "Sign in to confirm you're not a bot", http 403, or an
        // unparsable "page needs to be reloaded" answer - for every video
        // tried, restricted or not. That's YouTube's general bot-check wall,
        // and this app's bare client can't pass it (no cookies, no PO token).
        //
        // The NAS's yt-dlp *does* pass it (bgutil-pot mints the PO token it
        // needs), which is why the relay below always eventually gets the
        // file - so instead of reinventing that bypass here, ask yt-dlp to
        // just resolve the direct googlevideo.com URLs (no download) and open
        // those. Same working bot-check bypass, but the console then talks to
        // Google's CDN directly instead of the growing-file relay, which is
        // what the 416/partial-file bugs come from.
        if (!stream.empty())
        {
            const std::string marker = "r=trailer&";
            const std::size_t pos = stream.find(marker);
            if (pos != std::string::npos)
            {
                set_stage(gen, "Résolution");
                if (gen != generation.load())
                    return;
                std::string urls_endpoint = stream;
                urls_endpoint.replace(pos, marker.size(), "r=trailer_urls&");
                yt::http::Response resp = yt::http::get(urls_endpoint, {}, 12);
                std::string video_url, audio_url;
                bool resolved = false;
                if (resp.http_ok())
                {
                    yyjson_doc *doc = yyjson_read(resp.body.c_str(), resp.body.size(), 0);
                    if (doc != nullptr)
                    {
                        yyjson_val *root = yyjson_doc_get_root(doc);
                        yyjson_val *ok_val = yyjson_obj_get(root, "ok");
                        if (yyjson_is_true(ok_val))
                        {
                            yyjson_val *v = yyjson_obj_get(root, "video");
                            yyjson_val *a = yyjson_obj_get(root, "audio");
                            if (yyjson_is_str(v) && yyjson_is_str(a))
                            {
                                video_url = yyjson_get_str(v);
                                audio_url = yyjson_get_str(a);
                                resolved = true;
                            }
                        }
                        else
                        {
                            yyjson_val *err = yyjson_obj_get(root, "error");
                            yt::log::line("trailer: resolve urls failed: %s",
                                          yyjson_is_str(err) ? yyjson_get_str(err) : "?");
                        }
                        yyjson_doc_free(doc);
                    }
                }
                else
                {
                    yt::log::line("trailer: resolve urls http %ld %s", resp.status, resp.error.c_str());
                }
                if (resolved)
                {
                    set_stage(gen, "Decoder");
                    if (gen != generation.load())
                        return;
                    std::unique_ptr<yt::Player> fresh = yt::make_player();
                    // Try the console's Videodec2 first (AVC/VP9 only); any
                    // failure at open() or mid-stream falls back to software on
                    // its own (see player_ffmpeg.cpp), so this never risks a
                    // black screen that software wouldn't have had anyway.
                    fresh->set_decode_mode(yt::DecodeMode::auto_detect);
                    const bool ok = fresh->open(video_url, audio_url, audio);
                    yt::log::line("trailer: direct CDN -> %s", ok ? "ok" : fresh->error().c_str());
                    if (ok)
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        if (gen != generation.load())
                            return;
                        opened = std::move(fresh);
                        return;
                    }
                }
            }
        }
        if (!stream.empty())
        {
            // The NAS downloads it with yt-dlp and sends it as it arrives: one stream holds picture and sound.
            set_stage(gen, "Decoder");
            if (gen != generation.load())
                return; // closed/reopened while we were getting here: don't touch the shared audio sink
            std::unique_ptr<yt::Player> fresh = yt::make_player();
            fresh->set_decode_mode(yt::DecodeMode::auto_detect);
            // TEMP DIAGNOSTIC (remove once the NAS network issue is found): isolate
            // which of the two simultaneous streams the console actually fails on.
            // 0 = normal (both), 1 = video only, 2 = audio only.
            constexpr int kTrailerProbeMode = 0;
            std::string video_only_url = stream + "&p=v";
            std::string audio_only_url = stream + "&p=a";
            if (kTrailerProbeMode == 1)
                audio_only_url.clear();
            else if (kTrailerProbeMode == 2)
                video_only_url.clear();
            const bool ok = fresh->open(video_only_url, audio_only_url, audio);
            yt::log::line("trailer: server stream -> %s", ok ? "ok" : fresh->error().c_str());
            if (ok)
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (gen != generation.load())
                    return;
                opened = std::move(fresh);
                return;
            }
        }
        yt::InnerTube tube;
        tube.set_timeout(12);
        set_stage(gen, "Player info");
        std::vector<yt::VideoInfo> variants;
        std::string player_error;
        if (!tube.player_variants(video_id, &variants, &player_error) || variants.empty())
        {
            yt::log::line("trailer: player info failed status=%ld error=%s", tube.last_status(), player_error.c_str());
            fail(gen, player_error.empty() ? std::string("no answer") : player_error);
            return;
        }
        yt::CodecChoice choice;
        choice.av1 = false;       // no hardware AV1 and too heavy in software
        choice.max_height = 1080; // trailer in a popup; hardware decode, capped at 1080p60 for now
        choice.decode = yt::DecodeMode::auto_detect;
        yt::Descrambler descrambler;
        std::string descrambler_js;
        std::string first_error;
        set_stage(gen, "Streams");
        for (const yt::VideoInfo &info : variants)
        {
            if (gen != generation.load())
                return;
            std::vector<int> failed_itags;
            std::vector<yt::Format> candidates;
            for (int attempt = 0; attempt < kAttemptsPerClient; ++attempt)
            {
                candidates.clear();
                for (const yt::Format &format : info.formats)
                    if (std::find(failed_itags.begin(), failed_itags.end(), format.itag) == failed_itags.end())
                        candidates.push_back(format);
                const yt::Format *video_format = yt::select_video_format(candidates, choice);
                if (video_format == nullptr)
                    break;
                const yt::Format *audio_format = yt::select_audio_format(info.formats);
                std::string video_url = video_format->url;
                std::string audio_url = audio_format != nullptr ? audio_format->url : std::string();
                if (video_format->ciphered || (audio_format != nullptr && audio_format->ciphered))
                {
                    std::string reason;
                    if (info.player_js_url.empty())
                    {
                        first_error = first_error.empty() ? "no player JS" : first_error;
                        break;
                    }
                    if (info.player_js_url != descrambler_js || !descrambler.ready())
                    {
                        if (!descrambler.prepare(info.player_js_url, &reason))
                        {
                            yt::log::line("trailer: player JS: %s", reason.c_str());
                            first_error = first_error.empty() ? reason : first_error;
                            break;
                        }
                        descrambler_js = info.player_js_url;
                    }
                    if (video_format->ciphered)
                    {
                        video_url = descrambler.descramble(video_format->url, video_format->cipher_s, video_format->cipher_sp, &reason);
                        if (video_url.empty())
                        {
                            yt::log::line("trailer: descramble: %s", reason.c_str());
                            first_error = first_error.empty() ? reason : first_error;
                            break;
                        }
                    }
                    if (audio_format != nullptr && audio_format->ciphered)
                    {
                        audio_url = descrambler.descramble(audio_format->url, audio_format->cipher_s, audio_format->cipher_sp, &reason);
                        if (audio_url.empty())
                            audio_url.clear(); // the picture can play without sound
                    }
                }
                set_stage(gen, "Decoder");
                if (gen != generation.load())
                    return; // closed/reopened while we were getting here: don't touch the shared audio sink
                std::unique_ptr<yt::Player> fresh = yt::make_player();
                fresh->set_decode_mode(choice.decode);
                const bool ok = fresh->open(video_url, audio_url, audio);
                yt::log::line("trailer: try %s itag=%d %dx%d -> %s", info.client.c_str(), video_format->itag, video_format->width,
                              video_format->height, ok ? "ok" : fresh->error().c_str());
                if (!ok)
                {
                    if (first_error.empty())
                        first_error = fresh->error();
                    failed_itags.push_back(video_format->itag);
                    set_stage(gen, "Streams");
                    continue;
                }
                std::lock_guard<std::mutex> lock(mutex);
                if (gen != generation.load())
                    return;
                opened = std::move(fresh);
                return;
            }
        }
        yt::log::line("trailer: every client failed, first error=%s", first_error.c_str());
        fail(gen, first_error.empty() ? std::string("no stream") : first_error);
    }

    static void *entry(void *argument)
    {
        std::unique_ptr<Job> job(static_cast<Job *>(argument));
        job->impl->resolve(job->id, job->generation, job->stream);
        return nullptr;
    }
};

Trailer::Trailer(yt::AudioSink *audio) : impl_(std::make_shared<Impl>())
{
    impl_->audio = audio;
}

Trailer::~Trailer()
{
    close();
}

void Trailer::set_textures(CreateTexture create, DestroyTexture destroy)
{
    create_ = std::move(create);
    destroy_ = std::move(destroy);
}

void Trailer::drop_texture()
{
    if (texture_ != 0 && destroy_)
        destroy_(texture_);
    texture_ = 0;
    width_ = height_ = 0;
}

void Trailer::open(const std::string &video_id, const std::string &stream)
{
    if (video_id.empty())
        return;
    close();
    id_ = video_id;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->state = State::loading;
        impl_->stage = "Player info";
        impl_->error.clear();
    }
    const std::uint64_t gen = ++impl_->generation;
    auto *job = new Impl::Job{impl_, video_id, gen, stream};
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, kWorkerStack);
    pthread_t thread{};
    const bool started = pthread_create(&thread, &attributes, &Impl::entry, job) == 0;
    pthread_attr_destroy(&attributes);
    if (!started)
    {
        delete job;
        impl_->fail(gen, "thread");
        return;
    }
    // Not joined: a worker still resolving when the popup closes ends by itself and
    // drops its result (the generation moved on).
    pthread_detach(thread);
}

void Trailer::close()
{
    ++impl_->generation;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->state = State::idle;
        impl_->opened.reset();
        impl_->stage.clear();
        impl_->error.clear();
    }
    if (impl_->player != nullptr)
    {
        impl_->player->close();
        impl_->player.reset();
    }
    drop_texture();
    id_.clear();
}

void Trailer::update()
{
    if (impl_->player == nullptr)
    {
        std::unique_ptr<yt::Player> fresh;
        {
            std::lock_guard<std::mutex> lock(impl_->mutex);
            fresh = std::move(impl_->opened);
            if (fresh != nullptr)
                impl_->state = State::playing;
        }
        impl_->player = std::move(fresh);
        return;
    }
    impl_->player->update();
    const yt::VideoFrameView frame = impl_->player->poll_frame();
    if (frame.fresh && frame.rgba != nullptr && frame.width > 0 && frame.height > 0 && create_)
    {
        drop_texture();
        texture_ = create_(frame.width, frame.height, frame.rgba);
        width_ = frame.width;
        height_ = frame.height;
    }
    // running() only goes false once close() is called: it never reflects a stream that
    // decoded nothing and has nothing left to give (every packet rejected, or a real EOF
    // before the first picture). ended() is the signal for that, and without checking it
    // a video/audio pair that both fail this way left the popup stuck on "loading" forever.
    if ((impl_->player->ended() || !impl_->player->running()) && texture_ == 0)
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->state = State::failed;
        impl_->error = impl_->player->error();
    }
}

Trailer::State Trailer::state() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->state;
}
std::string Trailer::stage() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->stage;
}
std::string Trailer::error() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->error;
}
bool Trailer::paused() const
{
    return impl_->player != nullptr && impl_->player->paused();
}
void Trailer::toggle_pause()
{
    if (impl_->player != nullptr)
        impl_->player->set_paused(!impl_->player->paused());
}
void Trailer::seek(double seconds)
{
    if (impl_->player != nullptr)
        impl_->player->seek(std::max(0.0, impl_->player->clock_s() + seconds));
}
double Trailer::duration() const
{
    return impl_->player != nullptr ? impl_->player->duration_s() : 0.0;
}

} // namespace orbit
