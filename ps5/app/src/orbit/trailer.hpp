// Orbit Store TV app - A game's trailer, played from YouTube in the popup.
// Built on the YouTube client and ffmpeg player of ytps5 (GPL-3.0-or-later).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// open() resolves the streams on a worker thread (player info, signature,
// demuxers) so the frame never waits; update() runs on the frame thread, feeds the
// decoder and keeps the newest picture as a texture.

#pragma once

#include "yt/player.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace orbit
{

class Trailer
{
  public:
    enum class State : std::uint8_t
    {
        idle,
        loading,
        playing,
        failed,
    };
    using CreateTexture = std::function<std::uint32_t(int, int, const std::uint8_t *)>;
    using DestroyTexture = std::function<void(std::uint32_t)>;

    // audio: where the decoded sound goes (null: a silent trailer).
    explicit Trailer(yt::AudioSink *audio);
    ~Trailer();
    Trailer(const Trailer &) = delete;
    Trailer &operator=(const Trailer &) = delete;

    void set_textures(CreateTexture create, DestroyTexture destroy);
    // Starts the trailer with this YouTube id; a trailer already open is closed.
    // stream: the server's own address for it (yt-dlp on the NAS), tried before YouTube; may be empty.
    void open(const std::string &video_id, const std::string &stream = {});
    void close();
    // Frame thread: adopts the player, feeds it and takes the newest picture.
    void update();

    State state() const;
    const std::string &id() const
    {
        return id_;
    }
    std::string stage() const;
    std::string error() const;
    std::uint32_t texture() const
    {
        return texture_;
    }
    int width() const
    {
        return width_;
    }
    int height() const
    {
        return height_;
    }
    bool paused() const;
    void toggle_pause();
    void seek(double seconds); // relative
    double position() const;
    double duration() const;

  private:
    struct Impl;
    std::shared_ptr<Impl> impl_; // shared with a worker that outlives the popup
    std::string id_;
    std::uint32_t texture_ = 0;
    int width_ = 0, height_ = 0;
    CreateTexture create_;
    DestroyTexture destroy_;
    void drop_texture();
};

} // namespace orbit
