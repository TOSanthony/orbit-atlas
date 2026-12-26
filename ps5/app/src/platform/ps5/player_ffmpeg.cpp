// youtube-tv - Console player: PacBrew ffmpeg 7.x demux, decode and resample.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console build links static libavformat/libavcodec/libavutil/libswscale/
// libswresample built with OpenSSL, so the signed googlevideo.com URLs open
// directly over https. Video and audio each get their own AVFormatContext (the
// DASH streams are separate URLs); there is no synchronising container.
//
// Everything runs on the caller's frame thread: update() demuxes and decodes a
// bounded number of packets, converts whichever frames came out into a bounded
// queue, and poll_frame() presents the picture the audio clock has reached
// (holding while the queue is ahead, dropping pictures the clock has passed).
// Audio goes straight to the AudioSink, which owns the audio thread. No threads
// are created here; every stage logs one "ffmpeg: ..." line so yt.log shows
// which step failed or is too slow, and open()/update() failures are also
// readable through error().

#include "yt/log.hpp"
#include "yt/player.hpp"

// Console-only: the Videodec2 hardware path and its reachability probe live
// under src/platform/ps5/, which the host builds do not compile.
#include "platform/ps5/videodec.hpp"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/log.h>
#include <libavutil/mathematics.h>
#include <libavutil/pixfmt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>

extern "C"
{
    // The same direct-memory pair videodec.cpp uses for the hardware decoder's
    // cpu_gpu/compute regions (type 12, 0x33 = CPU r/w + GPU all, 16 KiB
    // alignment - verified on hardware, see the long note at the top of that
    // file). The software decoder's RGBA pool used plain `new` into the app's
    // 128 MiB libc heap, which it shares with the UI and the art cache; that
    // heap has no room for a video queue (see note_no_memory). Direct memory is
    // a separate, much larger pool, so the pool lives there instead.
    std::size_t sceKernelGetDirectMemorySize();
    int sceKernelAllocateDirectMemory(std::int64_t search_start, std::int64_t search_end,
                                      std::size_t length, std::size_t alignment, int memory_type,
                                      std::int64_t *physical_address);
    int sceKernelMapDirectMemory(void **address, std::size_t length, int protection, int flags,
                                 std::int64_t physical_address, std::size_t alignment);
    int sceKernelReleaseDirectMemory(std::int64_t address, std::size_t length);
    int munmap(void *address, std::size_t length);
}

namespace yt
{

namespace
{

constexpr std::size_t kVideoDirectAlignment = 0x4000;
constexpr int kVideoDirectMemoryType = 12;
constexpr int kVideoDirectProtectionCpuGpu = 0x33;

std::size_t video_align_up(std::size_t value, std::size_t alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

// Allocates and maps `bytes` (rounded up to kVideoDirectAlignment) of direct
// memory, CPU r/w. false on either kernel call failing; *mapping/*physical are
// only meaningful on success.
bool alloc_video_direct(std::size_t bytes, void **mapping, std::int64_t *physical)
{
    const std::size_t aligned = video_align_up(bytes, kVideoDirectAlignment);
    const std::int64_t limit = static_cast<std::int64_t>(sceKernelGetDirectMemorySize());
    if (sceKernelAllocateDirectMemory(0, limit, aligned, kVideoDirectAlignment,
                                      kVideoDirectMemoryType, physical) < 0)
    {
        return false;
    }
    if (sceKernelMapDirectMemory(mapping, aligned, kVideoDirectProtectionCpuGpu, 0, *physical,
                                 kVideoDirectAlignment) < 0)
    {
        sceKernelReleaseDirectMemory(*physical, aligned);
        return false;
    }
    return true;
}

// Mirrors videodec.cpp's own teardown order: unmap first, then release the
// physical region.
void release_video_direct(void *mapping, std::int64_t physical, std::size_t bytes)
{
    const std::size_t aligned = video_align_up(bytes, kVideoDirectAlignment);
    if (mapping != nullptr)
    {
        munmap(mapping, aligned);
    }
    if (aligned != 0)
    {
        sceKernelReleaseDirectMemory(physical, aligned);
    }
}

// Output format of the audio path: 48 kHz stereo float, the sink's contract.
constexpr int kOutputRate = 48000;
constexpr int kDecoderThreads = 4;
constexpr int kVideoPacketsPerUpdate = 4;
constexpr int kAudioPacketsPerUpdate = 8;
// Stop feeding the sink once it holds half a second; keeps latency low.
constexpr int kAudioCushionFrames = kOutputRate / 2;
// A decoder that will not write must not grow the carry buffer without end.
constexpr std::size_t kMaxCarryFrames = kOutputRate;
// Blocking network reads (http "timeout" / "rw_timeout", microseconds). The NAS's
// own trailer stream (server/lib/Trailer.php) can take up to 60s to produce its
// first byte — yt-dlp has to start, extract the video's real formats from
// YouTube and begin downloading before anything reaches this read — so this had
// to grow well past that, or the open was always cut short before the NAS could
// ever answer (reported as "login_required": the direct-from-the-console
// fallback that follows a failed NAS stream, not the real cause).
constexpr const char *kNetworkTimeout = "70000000";
// open() must never pin the worker on a dead host, and update() must never pin
// the frame thread on a stalled read: the network interrupt fires once the
// matching deadline passes. Microseconds. Covers the whole open() sequence,
// i.e. up to two of the NAS waits above (video demuxer, then audio) back to
// back, plus margin.
constexpr std::int64_t kOpenTimeoutUs = 145'000'000;
constexpr std::int64_t kUpdateBudgetUs = 8'000;
// The update budget only stops a read that is producing nothing. A transfer
// that is making progress (a large keyframe packet from a slow host) must be
// allowed to finish, so the interrupt ignores the update deadline until it is
// exceeded by this margin: a healthy read finishes in a few milliseconds, and
// even a stalled one is cut here instead of freezing the frame thread for
// ffmpeg's full rw_timeout (kNetworkTimeout). A read cut this way is retried,
// but a stream whose reads are only ever cut is not slow, it is dead, and ends
// after kMaxStallReads of them.
constexpr std::int64_t kInterruptGraceUs = 1'000'000;
// Consecutive read/decode failures a stream survives before it is declared
// dead. A single EAGAIN, timeout or interrupted read never ends playback.
constexpr int kMaxConsecutiveErrors = 3;
// Interrupt/budget-cut reads a stream survives without producing a single
// packet before it is declared dead. Each one costs kInterruptGraceUs (the
// read blocks until the grace has passed) and the pumps count them, not
// kMaxConsecutiveErrors, because such a read is classified as retryable: a
// dead host would otherwise hold the frame thread at ~1 fps forever.
constexpr int kMaxStallReads = 4;
// Software AV1 on this CPU is far slower than real time, so a handful of
// packets proves nothing: during open() the decoder gets this many access units
// and this long before "no frames" is a verdict. The console has no AV1
// hardware path, so software is the only one there is.
constexpr int kAv1ProbeFrames = 24;
constexpr std::int64_t kAv1ProbeWindowUs = 2'000'000;
// Decoded pictures waiting for their presentation time. The queue bounds how
// far ahead of the clock the decoder may run (12 frames is ~0.4 s at 30 fps);
// when it is full the decoder holds, when it is empty the picture holds.
constexpr std::size_t kVideoQueueDepth = 12;
// The pool of decoded RGBA pictures is bounded by bytes, not by count: the
// queue plus the picture on screen and the one being converted is ~110 MiB at
// 1080p but ~460 MB at 2160p, which the settings allow. kVideoPoolBudgetBytes
// covers every live picture, so the effective queue depth is what it leaves
// after the two headroom slots, and it never drops below the floor.
constexpr std::size_t kVideoPoolBudgetBytes = 192u * 1024u * 1024u;
constexpr std::size_t kVideoPoolHeadroom = 2;
constexpr std::size_t kVideoMinQueueDepth = 4;
// The pool table itself is fixed: the queue never exceeds kVideoQueueDepth
// pictures and only the picture on screen and the one being converted live
// outside it, so kVideoQueueDepth + kVideoPoolHeadroom slots always suffice.
constexpr std::size_t kVideoPoolSlots = kVideoQueueDepth + kVideoPoolHeadroom;
// A video frame this far behind the audio clock is stale: converting and
// queueing it cannot catch up, so it is dropped.
constexpr double kLateFrameToleranceS = 0.10;
// Drift between the presented picture and the audio clock worth a log line.
constexpr double kDriftLogS = 0.20;
// How many stale frames in a row may be dropped before the picture is advanced
// again. A decoder that is simply slower than real time (software VP9/AV1 on
// this CPU) would otherwise settle on one still picture; the cap keeps the
// video moving and the "decode slow" line explains the stutter.
constexpr int kMaxLateDropRun = 10;
// Sentinel "nothing has been handed out / no pts" value.
constexpr double kNoPts = -1.0e18;

std::int64_t now_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string av_error(int code)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    if (av_strerror(code, buffer, sizeof(buffer)) < 0)
    {
        return "error " + std::to_string(code);
    }
    return std::string(buffer);
}

const char *video_codec_label(AVCodecID id)
{
    switch (id)
    {
    case AV_CODEC_ID_AV1:
        return "AV1";
    case AV_CODEC_ID_VP9:
        return "VP9";
    case AV_CODEC_ID_H264:
        return "AVC";
    default:
        return "?";
    }
}

// The player only ever sees AV codec ids; the hardware path and
// videodec_supports() speak yt::Codec.
Codec codec_from_av_id(AVCodecID id)
{
    switch (id)
    {
    case AV_CODEC_ID_H264:
        return Codec::avc;
    case AV_CODEC_ID_VP9:
        return Codec::vp9;
    case AV_CODEC_ID_AV1:
        return Codec::av1;
    default:
        return Codec::unknown;
    }
}

// One demuxer/decoder pair. Video and audio each own one of these.
struct Demuxer
{
    AVFormatContext *format = nullptr;
    AVCodecContext *codec = nullptr;
    AVStream *stream = nullptr;
    int stream_index = -1;
    AVPacket *packet = nullptr;
    AVFrame *frame = nullptr;
    bool eof = false;     // av_read_frame reported the end
    bool drained = false; // the decoder has emitted everything it will
    // Consecutive read/decode failures; only repeated hard failures end the
    // stream, and the first one is logged with its exact av_strerror text.
    int consecutive_errors = 0;
    // Consecutive interrupt/budget-cut reads that produced no packet; any read
    // that returns data clears it. kMaxStallReads in a row are a dead stream,
    // not a slow one (see note_stalled_read).
    int stalled_reads = 0;
    std::chrono::steady_clock::time_point last_error_log{};
};

// The interrupt callback cuts a blocking read when the open deadline, the
// update budget or close() says so; ffmpeg reports that as AVERROR_EXIT. That
// is not a stream error: the packet is read again on the next update().
bool is_interrupt_error(int code)
{
    return code == AVERROR_EXIT;
}

// One read/decode failure. Logs the exact av_strerror text with its code (the
// first failure at once, then at most one line per second) and answers whether
// the stream may still be retried: kMaxConsecutiveErrors in a row end it.
bool note_stream_error(Demuxer &demuxer, const char *stream, const char *what, int code)
{
    ++demuxer.consecutive_errors;
    const auto now = std::chrono::steady_clock::now();
    if (demuxer.consecutive_errors == 1 || now - demuxer.last_error_log >= std::chrono::seconds(1))
    {
        demuxer.last_error_log = now;
        log::line("ffmpeg: %s %s failed: %s (%d), failure %d/%d", stream, what,
                  av_error(code).c_str(), code, demuxer.consecutive_errors, kMaxConsecutiveErrors);
    }
    return demuxer.consecutive_errors < kMaxConsecutiveErrors;
}

// One read the update budget or the interrupt cut before it produced a packet.
// Such a read is normally retried silently, but when it keeps happening the
// host is dead rather than slow: answers whether the stream may be retried,
// false once kMaxStallReads in a row were cut (roughly one second apart).
bool note_stalled_read(Demuxer &demuxer)
{
    return ++demuxer.stalled_reads < kMaxStallReads;
}

class FfmpegPlayer final : public Player
{
  public:
    FfmpegPlayer() = default;
    FfmpegPlayer(const FfmpegPlayer &) = delete;
    FfmpegPlayer &operator=(const FfmpegPlayer &) = delete;
    ~FfmpegPlayer() override
    {
        release();
    }

    bool open(const std::string &video_url, const std::string &audio_url, AudioSink *sink) override;
    void close() override;
    void set_decode_mode(DecodeMode mode) override
    {
        // Read by the next open(); changing it mid-playback does nothing until
        // open() is called again.
        decode_mode_ = mode;
    }

    bool running() const override
    {
        return running_;
    }
    double duration_s() const override;
    std::string quality_label() const override
    {
        return quality_;
    }

    void update() override;
    VideoFrameView poll_frame() override;

    double clock_s() const override
    {
        return clock_;
    }
    void seek(double seconds) override;
    void set_paused(bool paused) override;
    bool paused() const override
    {
        return paused_;
    }
    double buffered_s() const override;
    bool ended() const override
    {
        return ended_;
    }
    const std::string &error() const override
    {
        return error_;
    }

  private:
    static int interrupt_cb(void *opaque);

    bool open_demuxer(Demuxer &demuxer, const std::string &url, bool video);
    bool init_audio_resampler();
    std::string make_quality_label() const;

    void pump_video(int budget);
    void pump_audio(int budget);
    void emit_video(AVFrame *frame);
    void emit_audio(AVFrame *frame);
    double frame_pts(const AVFrame *frame) const;
    // Same fallback rule as frame_pts(), from a raw packet timestamp instead of
    // an AVFrame's: used by the hardware path, which has no AVFrame.
    double pts_from_timestamp(std::int64_t timestamp) const;

    // Videodec2 path: mirrors pump_video()'s packet-read/EOF/error handling but
    // feeds access units to the hardware decoder instead of avcodec. Kept in
    // its own function (never touching the proven software loop above) so a
    // hardware decode failure just means hardware_.reset() and the next
    // pump_video() call falls straight back to the untouched software path.
    void pump_video_hardware(int budget);
    // Converts one hardware-decoded NV12 picture into the same RGBA pool and
    // queue emit_video() feeds, so present_due_picture()/poll_frame() never
    // know which decoder produced the picture.
    void emit_video_hw(const hui::ps5::DecodedPicture &picture, double pts);
    // MP4/DASH stores AVC as length-prefixed NAL units (AVCC); Annex B start
    // codes are what the hardware decoder was proven against
    // (docs/HARDWARE_DECODE.md). Lazily builds hw_bsf_ the first time it is
    // needed and says whether access units are now ready to submit either way
    // (false only on a real allocation/init failure).
    bool ensure_hw_bitstream_ready();

    // Presentation gate driven by the audio clock (the wall clock when there is
    // no audio): drops queued pictures the clock has passed, presents the one
    // that is due and holds otherwise. Returns true when a new picture went on
    // screen during this call.
    bool present_due_picture();
    // RGBA buffers are reused through a pool, never reallocated per frame.
    int acquire_video_buffer(std::size_t size);
    void release_video_buffer(int index);
    // Logs "a/v drift" at most once a second when the presented picture and the
    // audio clock are more than kDriftLogS apart.
    void note_drift();

    void push_audio(const float *stereo, std::size_t frames);
    bool flush_carry();
    void update_clock();

    // Decodes up to `packets` of the video stream (or `window_us` of wall time)
    // during open() to prove the decoder really produces pictures; stops at the
    // first frame it emits.
    void probe_video_frames(int packets, std::int64_t window_us);
    // Frame interval of the video stream in microseconds, 33 ms when unknown.
    std::int64_t frame_interval_us() const;
    // Logs "decode slow" at most once a second while the decoder cannot keep
    // up with the stream's frame interval.
    void note_decode_slow(std::int64_t spent_us);
    // Logs how many late frames were dropped, at most once a second.
    void note_video_drop();
    // A silent audio path must name its reason in yt.log: the first line at
    // once, then at most one per second, and only when the reason changes.
    void note_audio_silence(const char *reason);
    // The buffer pool's transitions are logged the first time and then at most
    // once a second each: yt.log's last lines must name the pool step a crash
    // happened in without logging every frame.
    void note_buffer_acquire(int index, std::size_t size);
    void note_buffer_release(int index, std::size_t size);
    // One line a second when a picture was dropped for lack of memory.
    void note_no_memory(int width, int height, std::size_t size);
    // An allocation failure, not a resolution, sets the real picture budget:
    // the queue target drops to the slots already in use (at least one).
    void lower_queue_depth();
    // Frees every pool slot and forgets the free list.
    void clear_video_pool();

    void release_demuxer(Demuxer &demuxer);
    void release();

    // True once the current update() budget has passed (the network interrupt
    // stops a blocking read and the pumps bail instead of mistaking it for EOF).
    bool out_of_time() const;

    std::atomic<bool> abort_{false};
    // Steady-clock microseconds the network interrupt consults; 0 = no limit.
    // open_deadline_us_ covers the whole open() sequence, update_deadline_us_
    // the single update() call so the frame thread always gets the frame back.
    std::atomic<std::int64_t> open_deadline_us_{0};
    std::atomic<std::int64_t> update_deadline_us_{0};
    std::chrono::steady_clock::time_point last_budget_log_{};
    Demuxer video_;
    Demuxer audio_;
    AudioSink *sink_ = nullptr;

    bool running_ = false;
    bool paused_ = false;
    bool ended_ = false;
    bool audio_active_ = false;
    std::string error_;
    std::string quality_;

    SwsContext *sws_ = nullptr;
    SwrContext *swr_ = nullptr;

    // Hardware decode path (see pump_video_hardware()/emit_video_hw()). sws_hw_
    // is kept separate from sws_: the two convert from different source pixel
    // layouts (NV12 straight from the decoder's frame pool vs whatever avcodec
    // produced) and are never in use at the same time, but sharing one cached
    // context would thrash it across a mid-stream hardware->software fallback.
    SwsContext *sws_hw_ = nullptr;
    AVBSFContext *hw_bsf_ = nullptr;
    bool hw_bsf_checked_ = false; // ensure_hw_bitstream_ready() runs this once
    bool hw_bsf_needed_ = false;  // AVCC extradata: route packets through hw_bsf_
    AVPacket *hw_filtered_packet_ = nullptr;

    // Decoded pictures waiting for their presentation time. The RGBA buffers
    // live in a pool (a 1080p frame is ~8 MiB, so they are reused, never
    // reallocated per frame) and the queue pairs a buffer with its pts; the
    // presentation gate scans it against the clock. exposed_buffer_ is the pool
    // slot currently on screen, valid until the next picture is presented.
    //
    // The whole frame path is allocation-safe in this -fno-exceptions build:
    // the slot table and the queue are fixed-size and the picture bytes come
    // from nothrow new, so a heap that cannot produce a width*height*4 slot
    // drops the picture (see emit_video) instead of calling std::terminate.
    struct QueuedPicture
    {
        int buffer = -1;
        double pts = 0.0;
    };
    // Fixed-capacity FIFO of decoded pictures; never allocates.
    struct PictureQueue
    {
        std::array<QueuedPicture, kVideoQueueDepth> slots{};
        std::size_t head = 0;
        std::size_t count = 0;

        bool empty() const
        {
            return count == 0;
        }
        std::size_t size() const
        {
            return count;
        }
        void clear()
        {
            head = 0;
            count = 0;
        }
        QueuedPicture &front()
        {
            return slots[head];
        }
        void pop()
        {
            head = (head + 1) % kVideoQueueDepth;
            --count;
        }
        bool push(const QueuedPicture &picture)
        {
            if (count >= kVideoQueueDepth)
            {
                return false;
            }
            slots[(head + count) % kVideoQueueDepth] = picture;
            ++count;
            return true;
        }
    };
    // One reusable RGBA picture; the bytes live in direct memory, not the
    // app's shared libc heap (see alloc_video_direct above).
    struct VideoBuffer
    {
        void *mapping = nullptr;
        std::int64_t physical = 0;
        std::size_t size = 0;
    };
    std::array<VideoBuffer, kVideoPoolSlots> video_buffers_{};
    std::size_t video_buffer_count_ = 0; // slots ever handed out
    std::array<int, kVideoPoolSlots> video_free_buffers_{};
    std::size_t video_free_count_ = 0;
    PictureQueue video_queue_;
    // Effective queue bound, recomputed from the pool budget when the
    // resolution is known (see emit_video); kVideoQueueDepth until then.
    std::size_t video_queue_depth_ = kVideoQueueDepth;
    int exposed_buffer_ = -1;
    double exposed_pts_ = kNoPts;
    bool picture_presented_ = false;
    double last_video_pts_ = 0.0;
    int video_width_ = 0;
    int video_height_ = 0;
    bool frame_seen_ = false;

    // Resampler output and the sink-overflow carry, both grown with nothrow
    // new for the same reason as the picture slots: out of memory drops that
    // audio, it does not abort the app.
    std::unique_ptr<std::uint8_t[]> audio_scratch_;
    std::size_t audio_scratch_size_ = 0;
    std::unique_ptr<float[]> carry_;
    std::size_t carry_capacity_ = 0; // floats
    std::size_t carry_frames_ = 0;
    std::uint64_t audio_frames_written_ = 0;
    std::uint64_t audio_frames_decoded_ = 0;
    double audio_base_s_ = 0.0;
    bool audio_first_write_logged_ = false;
    std::string audio_silence_reason_;
    std::chrono::steady_clock::time_point last_audio_log_{};

    double video_interval_s_ = 1.0 / 30.0;
    std::uint64_t video_frames_dropped_ = 0;
    int late_drop_run_ = 0;
    // The decode-slow and drop lines are throttled separately: they describe
    // different things and must be able to appear in the same second.
    std::chrono::steady_clock::time_point last_decode_log_{};
    std::chrono::steady_clock::time_point last_drop_log_{};
    std::chrono::steady_clock::time_point last_drift_log_{};
    std::chrono::steady_clock::time_point last_acquire_log_{};
    std::chrono::steady_clock::time_point last_release_log_{};
    std::chrono::steady_clock::time_point last_nomem_log_{};

    // Software by default; set_decode_mode() overrides it before open(). The
    // session is created only when a mode other than software asked for it, so
    // software playback never constructs or touches the hardware decoder.
    DecodeMode decode_mode_ = DecodeMode::auto_detect;
    std::unique_ptr<hui::ps5::HardwareDecoder> hardware_;

    double clock_ = 0.0;
    bool wall_anchor_ = false;
    std::chrono::steady_clock::time_point wall_last_{};
};

int FfmpegPlayer::interrupt_cb(void *opaque)
{
    const FfmpegPlayer *player = static_cast<const FfmpegPlayer *>(opaque);
    if (player->abort_.load())
    {
        return 1;
    }
    const std::int64_t now = now_us();
    const std::int64_t open_deadline = player->open_deadline_us_.load();
    if (open_deadline != 0 && now >= open_deadline)
    {
        return 1;
    }
    const std::int64_t update_deadline = player->update_deadline_us_.load();
    // The update budget keeps the frame thread responsive but must not cut a
    // read that is still transferring: it only fires once the deadline has been
    // exceeded by kInterruptGraceUs. out_of_time() alone paces the pumps.
    if (update_deadline != 0 && now >= update_deadline + kInterruptGraceUs)
    {
        return 1;
    }
    return 0;
}

bool FfmpegPlayer::out_of_time() const
{
    const std::int64_t deadline = update_deadline_us_.load();
    return deadline != 0 && now_us() >= deadline;
}

namespace
{
// ffmpeg's own diagnostics (HTTP reconnects, demuxer/decoder warnings) went
// nowhere: av_log's default sink is stderr, which a console payload has no
// one reading. "Invalid data found when processing input" on the first
// real packet, right after a clean find_stream_info, is exactly the kind of
// failure ffmpeg usually explains more in its own log line (a reconnect
// that resumed at the wrong offset, a desynced fragment, a truncated read)
// than our own one does.
void log_ffmpeg_message(void *, int level, const char *fmt, va_list args)
{
    if (level > AV_LOG_WARNING)
        return;
    char buffer[512];
    const int written = std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    if (written <= 0)
        return;
    std::size_t len = static_cast<std::size_t>(written) < sizeof(buffer) ? static_cast<std::size_t>(written)
                                                                          : sizeof(buffer) - 1;
    while (len > 0 && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r'))
        --len;
    buffer[len] = '\0';
    log::line("ffmpeg: [lib] %s", buffer);
}

void ensure_ffmpeg_logging()
{
    static bool installed = false;
    if (!installed)
    {
        installed = true;
        av_log_set_level(AV_LOG_WARNING);
        av_log_set_callback(&log_ffmpeg_message);
    }
}
} // namespace

bool FfmpegPlayer::open(const std::string &video_url, const std::string &audio_url, AudioSink *sink)
{
    ensure_ffmpeg_logging();
    release();
    error_.clear();
    sink_ = sink;

    if (video_url.empty() && audio_url.empty())
    {
        error_ = "open: no video or audio url";
        sink_ = nullptr;
        return false;
    }

    // Hard wall-clock limit for the whole open sequence: a dead host cannot
    // pin the worker thread, the interrupt stops the network call instead.
    open_deadline_us_.store(now_us() + kOpenTimeoutUs);
    const auto fail = [this](std::string message) -> bool
    {
        if (now_us() >= open_deadline_us_.load())
        {
            log::line("ffmpeg: open deadline reached");
            message = "open timed out";
        }
        release();
        error_ = std::move(message);
        return false;
    };

    // video_url empty: diagnostic audio-only mode (see trailer.cpp's probe
    // toggle). pump_video() already no-ops on an unopened video_ (format ==
    // nullptr), so skipping this whole block is safe; video_.drained never
    // becomes true and ended() stays driven by audio instead (see update()).
    if (!video_url.empty())
    {
        if (!open_demuxer(video_, video_url, true))
            return fail(error_);
        quality_ = make_quality_label();

        // Decode mode. Hardware is attempted only when the app asked for it and the
        // console's Videodec2 has a proven path for this codec (AVC and VP9; AV1
        // has none), so software mode never touches the hardware API at all. Every
        // failure here is logged and software takes over: open() never fails
        // because the hardware path was unavailable.
        if (decode_mode_ != DecodeMode::software)
        {
            const Codec codec = codec_from_av_id(video_.stream->codecpar->codec_id);
            if (codec != Codec::unknown && hui::ps5::videodec_supports(codec))
            {
                std::string hardware_error;
                hardware_ = std::make_unique<hui::ps5::HardwareDecoder>();
                if (!hardware_->open(codec, video_.stream->codecpar->width,
                                     video_.stream->codecpar->height, &hardware_error) ||
                    !hardware_->ready())
                {
                    if (hardware_error.empty())
                    {
                        hardware_error = "decoder session not ready";
                    }
                    log::line("ffmpeg: hardware decode unavailable: %s, using software",
                              hardware_error.c_str());
                    hardware_.reset();
                }
                else
                {
                    // The session is up: pump_video() routes to
                    // pump_video_hardware() while hardware_ stays set, reading
                    // the decoded NV12 picture back via CPU (the frame pool is
                    // now mapped CPU r/w, see videodec.cpp) and converting it
                    // with sws_hw_ into the same RGBA pool/queue the software
                    // path uses. Any hardware decode failure resets hardware_
                    // and playback falls back to the software decoder that was
                    // already opened above, not attempted again from scratch.
                    log::line("ffmpeg: hardware decode ready (%dx%d)",
                              video_.stream->codecpar->width, video_.stream->codecpar->height);
                }
            }
        }

        if (video_.stream->codecpar->codec_id == AV_CODEC_ID_AV1)
        {
            // A decoder that opens but never emits a picture is a black screen the
            // viewer cannot recover from; probing turns that into a precise open
            // failure so the app falls back to the next format. Software AV1 on
            // this CPU is much slower than real time, so it gets a real window (2 s
            // / 24 access units) before a verdict instead of a handful of packets.
            probe_video_frames(kAv1ProbeFrames, kAv1ProbeWindowUs);
            if (!frame_seen_)
            {
                return fail(error_.empty()
                                ? "av1: the software decoder produced no frames in 2 s (this "
                                  "console has no AV1 hardware path)"
                                : error_);
            }
        }
    }
    else
    {
        log::line("ffmpeg: video inactive: no video url (diagnostic probe)");
    }

    if (audio_url.empty())
    {
        // Nothing about this is an error, but the reason for silence belongs in
        // the log rather than being inferred from the picture.
        log::line("ffmpeg: audio inactive: no audio url");
    }
    else if (sink == nullptr)
    {
        // The app must hand over the sink it started; without it nothing can be
        // heard and the video looks like a decoder bug. Loud on purpose.
        log::line("ffmpeg: audio disabled: audio url present but sink=null (defect)");
    }
    else
    {
        if (!open_demuxer(audio_, audio_url, false))
            return fail(error_);
        if (!init_audio_resampler())
            return fail(error_);
        audio_active_ = true;
        log::line("ffmpeg: audio active sink=%p", static_cast<const void *>(sink));
    }

    open_deadline_us_.store(0);
    running_ = true;
    return true;
}

void FfmpegPlayer::close()
{
    release();
    error_.clear();
}

bool FfmpegPlayer::open_demuxer(Demuxer &demuxer, const std::string &url, bool video)
{
    AVFormatContext *format = avformat_alloc_context();
    if (format == nullptr)
    {
        error_ = "avformat_alloc_context failed";
        return false;
    }
    format->interrupt_callback.callback = &FfmpegPlayer::interrupt_cb;
    format->interrupt_callback.opaque = this;

    AVDictionary *options = nullptr;
    av_dict_set(&options, "timeout", kNetworkTimeout, 0);
    av_dict_set(&options, "rw_timeout", kNetworkTimeout, 0);
    av_dict_set(&options, "reconnect", "1", 0);
    // The NAS relay (server/lib/Trailer.php) sends the file in bursts as yt-dlp's own
    // download writes to it, not at a steady pace matched to playback: the default (tiny)
    // read buffer passes every one of those gaps straight through as a stutter. A much
    // bigger one absorbs them.
    av_dict_set_int(&options, "buffer_size", 1 << 20, 0);
    // 64 chars used to cut the query string right before the video id (every
    // "...&v=" trailer URL is exactly that long), making every logged open look
    // id-less; long enough now to always show it.
    log::line("ffmpeg: open %s url=%s", video ? "video" : "audio", url.substr(0, 200).c_str());
    int result = avformat_open_input(&format, url.c_str(), nullptr, &options);
    av_dict_free(&options);
    if (result < 0)
    {
        error_ = "avformat_open_input: " + av_error(result);
        avformat_close_input(&format);
        return false;
    }
    demuxer.format = format;

    result = avformat_find_stream_info(demuxer.format, nullptr);
    log::line("ffmpeg: find_stream_info %s -> %d", video ? "video" : "audio", result);
    if (result < 0)
    {
        error_ = "avformat_find_stream_info: " + av_error(result);
        return false;
    }

    const AVCodec *decoder = nullptr;
    const AVMediaType type = video ? AVMEDIA_TYPE_VIDEO : AVMEDIA_TYPE_AUDIO;
    const int index = av_find_best_stream(demuxer.format, type, -1, -1, &decoder, 0);
    if (index < 0)
    {
        error_ = std::string(video ? "no video stream: " : "no audio stream: ") + av_error(index);
        return false;
    }
    demuxer.stream = demuxer.format->streams[index];
    demuxer.stream_index = index;

    {
        const AVCodecParameters *parameters = demuxer.stream->codecpar;
        const int first = video ? parameters->width : parameters->sample_rate;
        const int second = video ? parameters->height : parameters->ch_layout.nb_channels;
        log::line("ffmpeg: %s stream %s %dx%d", video ? "video" : "audio",
                  avcodec_get_name(parameters->codec_id), first, second);
    }

    const AVCodec *codec =
        decoder != nullptr ? decoder : avcodec_find_decoder(demuxer.stream->codecpar->codec_id);
    if (codec == nullptr)
    {
        // AV1 is named so the app can skip it: its absence is a property of this
        // ffmpeg build, not of the stream.
        error_ = video && demuxer.stream->codecpar->codec_id == AV_CODEC_ID_AV1
                     ? "av1: no decoder in this build"
                     : "no decoder for stream";
        return false;
    }

    demuxer.codec = avcodec_alloc_context3(codec);
    if (demuxer.codec == nullptr)
    {
        error_ = "avcodec_alloc_context3 failed";
        return false;
    }
    result = avcodec_parameters_to_context(demuxer.codec, demuxer.stream->codecpar);
    if (result < 0)
    {
        error_ = "avcodec_parameters_to_context: " + av_error(result);
        return false;
    }
    demuxer.codec->pkt_timebase = demuxer.stream->time_base;
    demuxer.codec->thread_count = kDecoderThreads;
    result = avcodec_open2(demuxer.codec, codec, nullptr);
    if (result < 0)
    {
        error_ = "avcodec_open2: " + av_error(result);
        return false;
    }

    const char *const id_name = avcodec_get_name(demuxer.stream->codecpar->codec_id);
    if (video)
    {
        // Frame rate sets what "the decoder keeps up" means. The stored value
        // is the interval, not the rate. A wrong or absent value (0/0 in some
        // fragmented answers) falls back to 30 fps.
        AVRational rate = demuxer.stream->avg_frame_rate;
        if (rate.num <= 0 || rate.den <= 0)
        {
            rate = demuxer.stream->r_frame_rate;
        }
        double fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0.0;
        if (!(fps > 0.0) || fps > 1000.0)
        {
            fps = 30.0;
        }
        video_interval_s_ = 1.0 / fps;
        log::line("ffmpeg: video codec %s (sw) decoder=%s threads=%d fps=%.2f", id_name,
                  codec->name, demuxer.codec->thread_count, fps);
    }
    else
    {
        char layout[64] = {};
        if (av_channel_layout_describe(&demuxer.codec->ch_layout, layout, sizeof(layout)) < 0)
        {
            std::strcpy(layout, "unknown");
        }
        const char *const sample_format = av_get_sample_fmt_name(demuxer.codec->sample_fmt);
        log::line("ffmpeg: audio codec %s (sw) decoder=%s rate=%d layout=%s fmt=%s", id_name,
                  codec->name, demuxer.codec->sample_rate, layout,
                  sample_format != nullptr ? sample_format : "none");
    }

    demuxer.packet = av_packet_alloc();
    demuxer.frame = av_frame_alloc();
    if (demuxer.packet == nullptr || demuxer.frame == nullptr)
    {
        error_ = "av_packet_alloc/av_frame_alloc failed";
        return false;
    }
    return true;
}

bool FfmpegPlayer::init_audio_resampler()
{
    if (audio_.codec == nullptr)
    {
        error_ = "no audio codec";
        return false;
    }
    AVChannelLayout out_layout = AV_CHANNEL_LAYOUT_STEREO;
    AVChannelLayout in_layout = audio_.codec->ch_layout;
    if (in_layout.nb_channels <= 0)
    {
        av_channel_layout_default(&in_layout, 2);
    }
    const int in_rate = audio_.codec->sample_rate > 0 ? audio_.codec->sample_rate : kOutputRate;
    char layout[64] = {};
    if (av_channel_layout_describe(&in_layout, layout, sizeof(layout)) < 0)
    {
        std::strcpy(layout, "unknown");
    }
    const char *const sample_format = av_get_sample_fmt_name(audio_.codec->sample_fmt);
    int result = swr_alloc_set_opts2(&swr_, &out_layout, AV_SAMPLE_FMT_FLT, kOutputRate, &in_layout,
                                     audio_.codec->sample_fmt, in_rate, 0, nullptr);
    if (result < 0 || swr_ == nullptr)
    {
        error_ = "swr_alloc_set_opts2: " + av_error(result < 0 ? result : AVERROR(ENOMEM));
        log::line("ffmpeg: audio resampler failed: %s (in=%d Hz %s %s)", error_.c_str(), in_rate,
                  layout, sample_format != nullptr ? sample_format : "none");
        return false;
    }
    result = swr_init(swr_);
    if (result < 0)
    {
        error_ = "swr_init: " + av_error(result);
        log::line("ffmpeg: audio resampler failed: %s (in=%d Hz %s %s)", error_.c_str(), in_rate,
                  layout, sample_format != nullptr ? sample_format : "none");
        return false;
    }
    log::line("ffmpeg: audio resampler %d Hz %s %s -> %d Hz stereo flt", in_rate, layout,
              sample_format != nullptr ? sample_format : "none", kOutputRate);
    return true;
}

std::string FfmpegPlayer::make_quality_label() const
{
    if (video_.stream == nullptr)
    {
        return std::string();
    }
    int height = video_.stream->codecpar->height;
    if (height <= 0 && video_.codec != nullptr)
    {
        height = video_.codec->height;
    }
    return std::to_string(height) + "p " + video_codec_label(video_.stream->codecpar->codec_id);
}

void FfmpegPlayer::update()
{
    if (!running_)
    {
        return;
    }
    // A per-call budget: a stalled read is cut off by the interrupt instead of
    // freezing the frame thread that drives the watchdog and the whole UI.
    const std::int64_t start_us = now_us();
    update_deadline_us_.store(start_us + kUpdateBudgetUs);
    if (!paused_)
    {
        pump_video(kVideoPacketsPerUpdate);
        if (audio_active_)
        {
            pump_audio(kAudioPacketsPerUpdate);
        }
        if (audio_active_ && audio_.drained)
        {
            // The audio path is spent (EOF, a failed decoder or a dead read):
            // an audio clock that will never advance again must not hold the
            // picture. The wall clock takes over from the position the audio
            // clock had reached, exactly as for video-only playback, so the
            // queued pictures keep presenting instead of being held forever.
            // Clearing audio_active_ also makes this fire once.
            audio_active_ = false;
            if (!wall_anchor_)
            {
                wall_anchor_ = true;
                wall_last_ = std::chrono::steady_clock::now();
            }
            log::line("ffmpeg: audio ended, clock on the wall clock");
        }
        update_clock();
    }
    const std::int64_t elapsed_us = now_us() - start_us;
    const bool budget_reached = out_of_time();
    update_deadline_us_.store(0);
    if (budget_reached)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now - last_budget_log_ >= std::chrono::seconds(1))
        {
            last_budget_log_ = now;
            log::line("ffmpeg: read budget reached (%d ms)", static_cast<int>(elapsed_us / 1000));
        }
    }
    if (video_.drained)
    {
        ended_ = true;
    }
}

// open() runs this before playback. The packets it consumes are decoded for
// real: their pictures go through emit_video, so the probe costs nothing beyond
// the frames it needs to prove that the decoder works at all. It gives up after
// `packets` access units or `window_us` of wall time, whichever comes first.
void FfmpegPlayer::probe_video_frames(int packets, std::int64_t window_us)
{
    int sent = 0;
    const std::int64_t window_deadline = now_us() + window_us;
    while (sent < packets && !video_.drained && !frame_seen_)
    {
        if (abort_.load() || now_us() >= open_deadline_us_.load() || now_us() >= window_deadline)
        {
            return;
        }
        const int received = avcodec_receive_frame(video_.codec, video_.frame);
        if (received == 0)
        {
            emit_video(video_.frame);
            av_frame_unref(video_.frame);
            continue;
        }
        if (received != AVERROR(EAGAIN))
        {
            return; // end of stream, or a decoder that refuses the stream
        }
        const int read = av_read_frame(video_.format, video_.packet);
        if (read < 0)
        {
            // A failed probe read (403, timeout, a cut) is a stream problem,
            // not a decoder one: keep its exact reason so open() reports that
            // and the caller's format fallback reacts to it, instead of the
            // misleading "produced no frames". End of stream before a picture
            // keeps that wording, because there the decoder really produced
            // nothing, and a cut by the open deadline is reported as the open
            // timeout it is.
            if (read != AVERROR_EOF && !is_interrupt_error(read))
            {
                log::line("ffmpeg: video probe read failed: %s (%d)", av_error(read).c_str(), read);
                if (error_.empty())
                {
                    error_ = "av1: probe read failed: " + av_error(read);
                }
            }
            return;
        }
        if (video_.packet->stream_index != video_.stream_index)
        {
            av_packet_unref(video_.packet);
            continue;
        }
        ++sent;
        int result = avcodec_send_packet(video_.codec, video_.packet);
        while (result == AVERROR(EAGAIN) && !frame_seen_)
        {
            const int drain = avcodec_receive_frame(video_.codec, video_.frame);
            if (drain != 0)
            {
                break;
            }
            emit_video(video_.frame);
            av_frame_unref(video_.frame);
            result = avcodec_send_packet(video_.codec, video_.packet);
        }
        av_packet_unref(video_.packet);
    }
}

std::int64_t FfmpegPlayer::frame_interval_us() const
{
    const double interval = video_interval_s_ > 0.0 ? video_interval_s_ : 1.0 / 30.0;
    return static_cast<std::int64_t>(interval * 1.0e6);
}

void FfmpegPlayer::note_decode_slow(std::int64_t spent_us)
{
    if (spent_us <= frame_interval_us())
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_decode_log_ < std::chrono::seconds(1))
    {
        return;
    }
    last_decode_log_ = now;
    log::line("ffmpeg: decode slow (%d ms/frame, %s)", static_cast<int>(spent_us / 1000),
              video_.stream != nullptr ? video_codec_label(video_.stream->codecpar->codec_id)
                                       : "?");
}

void FfmpegPlayer::note_video_drop()
{
    const auto now = std::chrono::steady_clock::now();
    if (now - last_drop_log_ < std::chrono::seconds(1))
    {
        return;
    }
    last_drop_log_ = now;
    log::line("ffmpeg: video dropped %llu late frames (picture behind the audio clock)",
              static_cast<unsigned long long>(video_frames_dropped_));
}

void FfmpegPlayer::note_audio_silence(const char *reason)
{
    const auto now = std::chrono::steady_clock::now();
    if (audio_silence_reason_ == reason && now - last_audio_log_ < std::chrono::seconds(1))
    {
        return;
    }
    audio_silence_reason_ = reason;
    last_audio_log_ = now;
    log::line("ffmpeg: audio silent: %s", reason);
}

void FfmpegPlayer::note_buffer_acquire(int index, std::size_t size)
{
    const auto now = std::chrono::steady_clock::now();
    if (now - last_acquire_log_ < std::chrono::seconds(1))
    {
        return;
    }
    last_acquire_log_ = now;
    log::line("ffmpeg: video buffer acquired index=%d size=%zu pool=%zu free=%zu", index, size,
              video_buffer_count_, video_free_count_);
}

void FfmpegPlayer::note_buffer_release(int index, std::size_t size)
{
    const auto now = std::chrono::steady_clock::now();
    if (now - last_release_log_ < std::chrono::seconds(1))
    {
        return;
    }
    last_release_log_ = now;
    log::line("ffmpeg: video buffer released index=%d size=%zu pool=%zu free=%zu", index, size,
              video_buffer_count_, video_free_count_);
}

void FfmpegPlayer::note_no_memory(int width, int height, std::size_t size)
{
    const auto now = std::chrono::steady_clock::now();
    if (now - last_nomem_log_ < std::chrono::seconds(1))
    {
        return;
    }
    last_nomem_log_ = now;
    log::line("ffmpeg: picture dropped, no memory for a %dx%d slot (%zu MB)", width, height,
              size / (1024u * 1024u));
}

void FfmpegPlayer::lower_queue_depth()
{
    // The queue holds at most kVideoQueueDepth entries, so the depth must stay
    // within it: in_use can reach the queue plus the exposed picture (13), and
    // a depth above the capacity would make the drop-oldest guard unreachable.
    const std::size_t in_use = video_buffer_count_ - video_free_count_;
    video_queue_depth_ = std::clamp<std::size_t>(in_use, 1u, kVideoQueueDepth);
}

void FfmpegPlayer::clear_video_pool()
{
    for (VideoBuffer &slot : video_buffers_)
    {
        release_video_direct(slot.mapping, slot.physical, slot.size);
        slot.mapping = nullptr;
        slot.physical = 0;
        slot.size = 0;
    }
    video_buffer_count_ = 0;
    video_free_count_ = 0;
}

void FfmpegPlayer::pump_video(int budget)
{
    if (video_.format == nullptr || video_.drained)
    {
        return;
    }
    if (hardware_ != nullptr)
    {
        pump_video_hardware(budget);
        return;
    }
    int work = 0;
    while (work < budget && !video_.drained)
    {
        if (out_of_time())
        {
            return;
        }
        // The queue is full: the decoder is ahead of the clock, so it holds.
        // The frames are already decoded and converted; running further would
        // only grow memory and the distance to the picture on screen.
        if (video_queue_.size() >= video_queue_depth_)
        {
            return;
        }
        const std::int64_t step_start_us = now_us();
        const int received = avcodec_receive_frame(video_.codec, video_.frame);
        if (received == 0)
        {
            video_.consecutive_errors = 0;
            // A picture the audio clock has already passed cannot be caught up
            // with: converting and queueing it would only add latency, so it is
            // dropped and the decoder goes straight back for the next packet.
            // The drop counter is shared with the presentation gate and is only
            // cleared when a picture actually goes on screen, so after
            // kMaxLateDropRun dropped frames the queued picture is shown even
            // though it is late: a black screen and a frozen picture are both
            // ruled out.
            const double pts = frame_pts(video_.frame);
            if (frame_seen_ && late_drop_run_ < kMaxLateDropRun && audio_active_ && clock_ > 0.0 &&
                pts + kLateFrameToleranceS < clock_)
            {
                ++video_frames_dropped_;
                ++late_drop_run_;
                note_video_drop();
                av_frame_unref(video_.frame);
                ++work;
                continue;
            }
            emit_video(video_.frame);
            av_frame_unref(video_.frame);
            note_decode_slow(now_us() - step_start_us);
            ++work;
            continue;
        }
        if (received == AVERROR_EOF)
        {
            video_.drained = true;
            log::line("ffmpeg: video stream ended (eof)");
            break;
        }
        if (received != AVERROR(EAGAIN))
        {
            // A cut short by close(), the interrupt or the budget is not a
            // decoder failure: the frame is received again next update().
            if (abort_.load() || is_interrupt_error(received) || out_of_time())
            {
                return;
            }
            if (!note_stream_error(video_, "video", "decode", received))
            {
                video_.drained = true;
                // Trailer::update() turns ended() with no picture ever shown into a failed
                // state, and shows error() for it: leaving this empty is why the popup only
                // ever said "Trailer unavailable" with nothing after it.
                if (error_.empty())
                {
                    error_ = "video decode failed: " + av_error(received);
                }
                log::line("ffmpeg: video stream ended (decode failed)");
                break;
            }
            ++work;
            continue;
        }
        if (video_.eof)
        {
            // Flushed already and still no frame: the stream is spent.
            video_.drained = true;
            break;
        }
        const int read = av_read_frame(video_.format, video_.packet);
        if (read >= 0)
        {
            video_.stalled_reads = 0; // a packet arrived: the host is alive
            if (video_.packet->stream_index == video_.stream_index)
            {
                const int sent = avcodec_send_packet(video_.codec, video_.packet);
                if (sent < 0 && sent != AVERROR(EAGAIN))
                {
                    if (abort_.load() || is_interrupt_error(sent) || out_of_time())
                    {
                        av_packet_unref(video_.packet);
                        return;
                    }
                    // See pump_audio(): resetting consecutive_errors just because the
                    // container read succeeded would mask a decoder that rejects every
                    // packet, since the demuxer itself can keep reading fine regardless.
                    if (!note_stream_error(video_, "video", "send_packet", sent))
                    {
                        video_.eof = true;
                        avcodec_send_packet(video_.codec, nullptr);
                    }
                }
                else
                {
                    video_.consecutive_errors = 0;
                }
            }
            else
            {
                video_.consecutive_errors = 0;
            }
            av_packet_unref(video_.packet);
            ++work;
            continue;
        }
        // The read failed. Only a real end of stream or a repeated hard failure
        // ends playback: a read cut by the interrupt (the update budget, the
        // open deadline or close()) is retried on the next update(). A cut read
        // that repeats without ever producing a packet is a dead stream, not a
        // slow one: it pins the frame thread for kInterruptGraceUs on every
        // update, so after kMaxStallReads in a row playback ends with the exact
        // reason instead of hanging at ~1 fps.
        if (read == AVERROR(EAGAIN))
        {
            av_packet_unref(video_.packet);
            break;
        }
        if (abort_.load())
        {
            av_packet_unref(video_.packet);
            return;
        }
        if (is_interrupt_error(read) || out_of_time())
        {
            av_packet_unref(video_.packet);
            if (note_stalled_read(video_))
            {
                return;
            }
            error_ = "read stalled: no data for " + std::to_string(video_.stalled_reads) + " s";
            log::line("ffmpeg: video %s", error_.c_str());
            video_.drained = true; // update() turns this into ended_
            return;
        }
        if (read == AVERROR_EOF)
        {
            video_.eof = true;
            avcodec_send_packet(video_.codec, nullptr);
            ++work;
            continue;
        }
        if (!note_stream_error(video_, "video", "read", read))
        {
            video_.eof = true;
            avcodec_send_packet(video_.codec, nullptr);
            if (error_.empty())
            {
                error_ = "video read failed: " + av_error(read);
            }
            log::line("ffmpeg: video stream ended (read failed)");
            ++work;
            continue;
        }
        av_packet_unref(video_.packet);
        break;
    }
}

bool FfmpegPlayer::ensure_hw_bitstream_ready()
{
    if (hw_bsf_checked_)
    {
        // hw_bsf_ is either set (a filter is needed and ready) or still null
        // (this stream needs none): either way, access units can be submitted.
        return true;
    }
    hw_bsf_checked_ = true;
    const AVCodecParameters *par = video_.stream->codecpar;
    if (par->codec_id != AV_CODEC_ID_H264)
    {
        return true; // VP9 access units carry no AVCC-style length prefix to strip
    }
    // MP4/DASH stores AVC as length-prefixed NAL units (AVCC - extradata[0] is
    // its configurationVersion byte, always 1); the relay's MPEG-TS stream is
    // already Annex B (00 00 00 01/00 00 01 start codes) and needs no filter.
    // Only the AVCC case must detour through one before the hardware decoder,
    // which docs/HARDWARE_DECODE.md proved against Annex B access units.
    if (par->extradata_size == 0 || par->extradata[0] != 1)
    {
        return true;
    }
    const AVBitStreamFilter *filter = av_bsf_get_by_name("h264_mp4toannexb");
    if (filter == nullptr)
    {
        log::line("ffmpeg: hardware decode: h264_mp4toannexb unavailable, using software");
        return false;
    }
    if (av_bsf_alloc(filter, &hw_bsf_) < 0)
    {
        log::line("ffmpeg: hardware decode: av_bsf_alloc failed, using software");
        hw_bsf_ = nullptr;
        return false;
    }
    if (avcodec_parameters_copy(hw_bsf_->par_in, par) < 0 || av_bsf_init(hw_bsf_) < 0)
    {
        log::line("ffmpeg: hardware decode: bitstream filter init failed, using software");
        av_bsf_free(&hw_bsf_);
        return false;
    }
    hw_bsf_needed_ = true;
    return true;
}

void FfmpegPlayer::pump_video_hardware(int budget)
{
    int work = 0;
    while (work < budget && !video_.drained)
    {
        if (out_of_time())
        {
            return;
        }
        // Same backpressure as the software loop: the queue holds already
        // converted pictures, so a full one means waiting for the clock, not
        // decoding further.
        if (video_queue_.size() >= video_queue_depth_)
        {
            return;
        }
        if (!ensure_hw_bitstream_ready())
        {
            // Permanent, one-time fallback: this stream cannot be reframed for
            // the hardware decoder at all. The software decoder was already
            // opened in open(), so the very next pump_video() call picks the
            // stream up from here through the untouched software path.
            hardware_.reset();
            return;
        }
        if (hw_filtered_packet_ == nullptr)
        {
            hw_filtered_packet_ = av_packet_alloc();
            if (hw_filtered_packet_ == nullptr)
            {
                log::line("ffmpeg: hardware decode: av_packet_alloc failed, using software");
                hardware_.reset();
                return;
            }
        }
        if (video_.eof)
        {
            video_.drained = true;
            log::line("ffmpeg: video stream ended (eof)");
            return;
        }
        const int read = av_read_frame(video_.format, video_.packet);
        if (read < 0)
        {
            if (read == AVERROR(EAGAIN))
            {
                av_packet_unref(video_.packet);
                return;
            }
            if (abort_.load())
            {
                av_packet_unref(video_.packet);
                return;
            }
            if (is_interrupt_error(read) || out_of_time())
            {
                av_packet_unref(video_.packet);
                if (note_stalled_read(video_))
                {
                    return;
                }
                error_ = "read stalled: no data for " + std::to_string(video_.stalled_reads) + " s";
                log::line("ffmpeg: video %s", error_.c_str());
                video_.drained = true;
                return;
            }
            if (read == AVERROR_EOF)
            {
                video_.eof = true;
                ++work;
                continue;
            }
            if (!note_stream_error(video_, "video", "read", read))
            {
                video_.eof = true;
                if (error_.empty())
                {
                    error_ = "video read failed: " + av_error(read);
                }
                log::line("ffmpeg: video stream ended (read failed)");
            }
            av_packet_unref(video_.packet);
            ++work;
            continue;
        }
        video_.stalled_reads = 0;
        if (video_.packet->stream_index != video_.stream_index)
        {
            av_packet_unref(video_.packet);
            ++work;
            continue;
        }

        // True while hardware_ should keep being tried: false once the error
        // threshold is hit mid-loop, so the bsf drain below stops submitting
        // further units from this same packet instead of piling on.
        bool hardware_alive = true;
        const auto decode_unit = [&](const std::uint8_t *data, std::size_t size, double pts)
        {
            if (!hardware_alive)
            {
                return;
            }
            hui::ps5::DecodedPicture picture;
            std::string hw_error;
            if (hardware_->decode(data, size, &picture, &hw_error))
            {
                video_.consecutive_errors = 0;
                emit_video_hw(picture, pts);
                return;
            }
            // Depth-1 decode: the console's own research (see videodec.cpp)
            // documents a real stream whose first access unit decodes nothing
            // at all. Tolerated like any other stream hiccup
            // (kMaxConsecutiveErrors in a row), not treated as fatal on the
            // first miss.
            ++video_.consecutive_errors;
            log::line("ffmpeg: hardware decode: no picture (%s) [%d/%d]", hw_error.c_str(),
                      video_.consecutive_errors, kMaxConsecutiveErrors);
            if (video_.consecutive_errors >= kMaxConsecutiveErrors)
            {
                log::line("ffmpeg: hardware decode failed repeatedly, falling back to software");
                hardware_alive = false;
            }
        };

        if (hw_bsf_needed_)
        {
            if (av_bsf_send_packet(hw_bsf_, video_.packet) < 0)
            {
                av_packet_unref(video_.packet);
                log::line("ffmpeg: hardware decode: bsf send_packet failed, using software");
                hardware_.reset();
                return;
            }
            while (hardware_alive && av_bsf_receive_packet(hw_bsf_, hw_filtered_packet_) == 0)
            {
                decode_unit(hw_filtered_packet_->data, static_cast<std::size_t>(hw_filtered_packet_->size),
                            pts_from_timestamp(hw_filtered_packet_->pts));
                av_packet_unref(hw_filtered_packet_);
            }
            if (!hardware_alive)
            {
                // Leaves the filter mid-drain: fine, it is never touched again
                // once hardware_ is reset (release()/the next open() frees it).
                av_bsf_flush(hw_bsf_);
            }
        }
        else
        {
            decode_unit(video_.packet->data, static_cast<std::size_t>(video_.packet->size),
                        pts_from_timestamp(video_.packet->pts));
        }
        av_packet_unref(video_.packet);
        if (!hardware_alive)
        {
            hardware_.reset();
            return;
        }
        ++work;
    }
}

void FfmpegPlayer::pump_audio(int budget)
{
    if (audio_.format == nullptr || audio_.drained)
    {
        return;
    }
    int work = 0;
    while (work < budget)
    {
        if (out_of_time())
        {
            return;
        }
        if (carry_frames_ > 0 && !flush_carry())
        {
            break;
        }
        if (sink_ != nullptr && sink_->buffered() >= static_cast<std::size_t>(kAudioCushionFrames))
        {
            break;
        }
        const int received = avcodec_receive_frame(audio_.codec, audio_.frame);
        if (received == 0)
        {
            audio_.consecutive_errors = 0;
            ++audio_frames_decoded_;
            emit_audio(audio_.frame);
            av_frame_unref(audio_.frame);
            ++work;
            continue;
        }
        if (received == AVERROR_EOF)
        {
            audio_.drained = true;
            log::line("ffmpeg: audio stream ended (eof) decoded=%llu written=%llu",
                      static_cast<unsigned long long>(audio_frames_decoded_),
                      static_cast<unsigned long long>(audio_frames_written_));
            break;
        }
        if (received != AVERROR(EAGAIN))
        {
            // The interrupt, the budget and close() are not decoder failures.
            if (abort_.load() || is_interrupt_error(received) || out_of_time())
            {
                return;
            }
            if (!note_stream_error(audio_, "audio", "decode", received))
            {
                audio_.drained = true;
                log::line("ffmpeg: audio stream ended (decode failed)");
                break;
            }
            ++work;
            continue;
        }
        if (audio_.eof)
        {
            audio_.drained = true;
            break;
        }
        const int read = av_read_frame(audio_.format, audio_.packet);
        if (read >= 0)
        {
            audio_.stalled_reads = 0; // a packet arrived: the host is alive
            if (audio_.packet->stream_index == audio_.stream_index)
            {
                const int sent = avcodec_send_packet(audio_.codec, audio_.packet);
                if (sent < 0 && sent != AVERROR(EAGAIN))
                {
                    if (abort_.load() || is_interrupt_error(sent) || out_of_time())
                    {
                        av_packet_unref(audio_.packet);
                        return;
                    }
                    // Resetting consecutive_errors just because the container read succeeded
                    // (below) would mask this: the demuxer can keep handing out packets fine
                    // while every one of them is still rejected by the decoder, so the count
                    // never climbed past 1 and this never gave up on a truly corrupt track.
                    if (!note_stream_error(audio_, "audio", "send_packet", sent))
                    {
                        audio_.eof = true;
                        avcodec_send_packet(audio_.codec, nullptr);
                    }
                }
                else
                {
                    audio_.consecutive_errors = 0;
                }
            }
            else
            {
                audio_.consecutive_errors = 0;
            }
            av_packet_unref(audio_.packet);
            ++work;
            continue;
        }
        // The read failed. Only a real end of stream or a repeated hard failure
        // ends playback: a read cut by the interrupt (the update budget, the
        // open deadline or close()) is retried on the next update(). A cut read
        // that keeps producing nothing is a dead audio URL: it is dropped
        // instead of pinning the frame thread for kInterruptGraceUs on every
        // update. The picture can still play without sound.
        if (read == AVERROR(EAGAIN))
        {
            av_packet_unref(audio_.packet);
            break;
        }
        if (abort_.load())
        {
            av_packet_unref(audio_.packet);
            return;
        }
        if (is_interrupt_error(read) || out_of_time())
        {
            av_packet_unref(audio_.packet);
            if (note_stalled_read(audio_))
            {
                return;
            }
            log::line("ffmpeg: audio read stalled: no data for %d s", audio_.stalled_reads);
            // The audio clock cannot be the master clock of a path that is
            // gone. The end of the audio path is turned into the wall-clock
            // fallback that video-only playback already uses by update(), one
            // place for every way the path can end; it anchors at the position
            // the audio clock had reached.
            audio_.drained = true;
            return;
        }
        if (read == AVERROR_EOF)
        {
            audio_.eof = true;
            avcodec_send_packet(audio_.codec, nullptr);
            ++work;
            continue;
        }
        if (!note_stream_error(audio_, "audio", "read", read))
        {
            audio_.eof = true;
            avcodec_send_packet(audio_.codec, nullptr);
            log::line("ffmpeg: audio stream ended (read failed)");
            ++work;
            continue;
        }
        av_packet_unref(audio_.packet);
        break;
    }
}

double FfmpegPlayer::frame_pts(const AVFrame *frame) const
{
    std::int64_t timestamp = frame->best_effort_timestamp;
    if (timestamp == AV_NOPTS_VALUE)
    {
        timestamp = frame->pts;
    }
    if (timestamp == AV_NOPTS_VALUE || video_.stream == nullptr)
    {
        return frame_seen_ ? last_video_pts_ + 1.0 / 30.0 : 0.0;
    }
    return static_cast<double>(timestamp) * av_q2d(video_.stream->time_base);
}

double FfmpegPlayer::pts_from_timestamp(std::int64_t timestamp) const
{
    if (timestamp == AV_NOPTS_VALUE || video_.stream == nullptr)
    {
        return frame_seen_ ? last_video_pts_ + 1.0 / 30.0 : 0.0;
    }
    return static_cast<double>(timestamp) * av_q2d(video_.stream->time_base);
}

void FfmpegPlayer::emit_video(AVFrame *frame)
{
    const int width = frame->width;
    const int height = frame->height;
    if (width <= 0 || height <= 0)
    {
        return;
    }

    const std::size_t size =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;

    if (video_width_ != width || video_height_ != height)
    {
        // A resolution change invalidates everything decoded so far (and the
        // pool: the buffers are reallocated at the new size on demand).
        log::line("ffmpeg: video resolution %dx%d -> %dx%d", video_width_, video_height_, width,
                  height);
        video_queue_.clear();
        clear_video_pool();
        exposed_buffer_ = -1;
        exposed_pts_ = kNoPts;
        picture_presented_ = false;
        video_width_ = width;
        video_height_ = height;

        // The pool is bounded by bytes, so the queue depth follows the picture
        // size: the picture on screen and the one being converted live outside
        // the queue, and the rest of the budget is this many queued pictures.
        // One line per resolution says how many and how much they take.
        const std::size_t headroom = size * kVideoPoolHeadroom;
        const std::size_t queue_budget =
            kVideoPoolBudgetBytes > headroom ? kVideoPoolBudgetBytes - headroom : 0u;
        video_queue_depth_ = std::clamp(queue_budget / size, kVideoMinQueueDepth, kVideoQueueDepth);
        log::line("ffmpeg: video queue depth %zu (%zu MB)", video_queue_depth_,
                  size * (video_queue_depth_ + kVideoPoolHeadroom) / (1024u * 1024u));
    }

    const int target = acquire_video_buffer(size);
    if (target < 0)
    {
        // The pool could not produce a width*height*4 slot (see
        // acquire_video_buffer): the picture is dropped and playback continues
        // on what is already queued. One line a second names the drop.
        note_no_memory(width, height, size);
        return;
    }

    // Failure scenario: a pool slot smaller than the frame's width*height*4
    // would let sws_scale write past it (height rows at stride width*4), so
    // the convert refuses to run unless the slot is provably big enough. The
    // pool sizes every slot from the frame itself (see acquire_video_buffer),
    // never from the stream's advertised dimensions.
    if (static_cast<std::size_t>(target) >= video_buffer_count_ ||
        video_buffers_[target].size < size)
    {
        release_video_buffer(target);
        log::line("ffmpeg: video buffer %d too small for %dx%d (defect)", target, width, height);
        error_ = "video buffer pool returned an undersized slot";
        return;
    }

    sws_ =
        sws_getCachedContext(sws_, width, height, static_cast<AVPixelFormat>(frame->format), width,
                             height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (sws_ == nullptr)
    {
        release_video_buffer(target);
        error_ = "sws_getCachedContext failed";
        return;
    }

    std::uint8_t *destination[4] = {static_cast<std::uint8_t *>(video_buffers_[target].mapping), nullptr, nullptr, nullptr};
    const int destination_stride[4] = {width * 4, 0, 0, 0};
    sws_scale(sws_, frame->data, frame->linesize, 0, height, destination, destination_stride);

    const double pts = frame_pts(frame);
    if (video_queue_.size() >= video_queue_depth_)
    {
        // Defensive: pump_video holds before the queue is full, but the open()
        // probe converts frames without that guard. Never grow past the bound.
        release_video_buffer(video_queue_.front().buffer);
        video_queue_.pop();
    }
    if (!video_queue_.push(QueuedPicture{target, pts}))
    {
        // Proven unreachable: the guard above leaves room in the fixed queue
        // and video_queue_depth_ never exceeds its capacity.
        release_video_buffer(target);
        return;
    }
    last_video_pts_ = pts;
    if (!frame_seen_)
        log::line("ffmpeg: first frame %dx%d pts=%.2f", width, height, pts);
    frame_seen_ = true;
}

void FfmpegPlayer::emit_video_hw(const hui::ps5::DecodedPicture &picture, double pts)
{
    const int width = picture.width;
    const int height = picture.height;
    if (width <= 0 || height <= 0 || picture.address == nullptr || picture.pitch <= 0)
    {
        return;
    }

    const std::size_t size =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;

    if (video_width_ != width || video_height_ != height)
    {
        // Same resolution-change handling as emit_video(): everything queued
        // so far is for the old size, and the pool is reallocated on demand.
        log::line("ffmpeg: video resolution %dx%d -> %dx%d", video_width_, video_height_, width,
                  height);
        video_queue_.clear();
        clear_video_pool();
        exposed_buffer_ = -1;
        exposed_pts_ = kNoPts;
        picture_presented_ = false;
        video_width_ = width;
        video_height_ = height;

        const std::size_t headroom = size * kVideoPoolHeadroom;
        const std::size_t queue_budget =
            kVideoPoolBudgetBytes > headroom ? kVideoPoolBudgetBytes - headroom : 0u;
        video_queue_depth_ = std::clamp(queue_budget / size, kVideoMinQueueDepth, kVideoQueueDepth);
        log::line("ffmpeg: video queue depth %zu (%zu MB)", video_queue_depth_,
                  size * (video_queue_depth_ + kVideoPoolHeadroom) / (1024u * 1024u));
    }

    const int target = acquire_video_buffer(size);
    if (target < 0)
    {
        note_no_memory(width, height, size);
        return;
    }
    if (static_cast<std::size_t>(target) >= video_buffer_count_ ||
        video_buffers_[target].size < size)
    {
        release_video_buffer(target);
        log::line("ffmpeg: video buffer %d too small for %dx%d (defect)", target, width, height);
        error_ = "video buffer pool returned an undersized slot";
        return;
    }

    // The frame pool holds NV12 (see videodec.cpp): one Y byte per pixel at
    // picture.pitch stride, followed by an interleaved U/V plane at the same
    // pitch and height/2 rows - exactly sws_scale's AV_PIX_FMT_NV12 layout.
    sws_hw_ = sws_getCachedContext(sws_hw_, width, height, AV_PIX_FMT_NV12, width, height,
                                   AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (sws_hw_ == nullptr)
    {
        release_video_buffer(target);
        error_ = "sws_getCachedContext (hardware) failed";
        return;
    }

    const auto *base = static_cast<const std::uint8_t *>(picture.address);
    const std::uint8_t *source[4] = {base, base + static_cast<std::size_t>(picture.pitch) * height,
                                     nullptr, nullptr};
    const int source_stride[4] = {picture.pitch, picture.pitch, 0, 0};
    std::uint8_t *destination[4] = {static_cast<std::uint8_t *>(video_buffers_[target].mapping), nullptr,
                                    nullptr, nullptr};
    const int destination_stride[4] = {width * 4, 0, 0, 0};
    sws_scale(sws_hw_, source, source_stride, 0, height, destination, destination_stride);

    if (video_queue_.size() >= video_queue_depth_)
    {
        release_video_buffer(video_queue_.front().buffer);
        video_queue_.pop();
    }
    if (!video_queue_.push(QueuedPicture{target, pts}))
    {
        release_video_buffer(target);
        return;
    }
    last_video_pts_ = pts;
    if (!frame_seen_)
        log::line("ffmpeg: first frame %dx%d pts=%.2f (hardware)", width, height, pts);
    frame_seen_ = true;
}

int FfmpegPlayer::acquire_video_buffer(std::size_t size)
{
    while (video_free_count_ > 0)
    {
        const int index = video_free_buffers_[--video_free_count_];
        // Failure scenario: an index left in the free list from a pool that
        // has since shrunk (the resolution-change clear) would index past
        // video_buffers_; stale entries are dropped instead of used.
        if (index < 0 || static_cast<std::size_t>(index) >= video_buffer_count_)
        {
            continue;
        }
        VideoBuffer &slot = video_buffers_[static_cast<std::size_t>(index)];
        if (slot.size != size)
        {
            // A resolution change can reuse a free slot at a different size:
            // the old mapping is the wrong size, so release it before asking
            // for a fresh one. A failed allocation drops the picture instead.
            release_video_direct(slot.mapping, slot.physical, slot.size);
            slot.mapping = nullptr;
            slot.physical = 0;
            slot.size = 0;
            void *mapping = nullptr;
            std::int64_t physical = 0;
            if (!alloc_video_direct(size, &mapping, &physical))
            {
                video_free_buffers_[video_free_count_++] = index;
                lower_queue_depth();
                return -1;
            }
            slot.mapping = mapping;
            slot.physical = physical;
            slot.size = size;
        }
        note_buffer_acquire(index, size);
        return index;
    }
    if (video_buffer_count_ >= kVideoPoolSlots)
    {
        // Proven unreachable: the queue holds at most video_queue_depth_
        // pictures and only two live outside it. The frame is dropped rather
        // than handed a slot past the table.
        lower_queue_depth();
        return -1;
    }
    VideoBuffer &slot = video_buffers_[video_buffer_count_];
    void *mapping = nullptr;
    std::int64_t physical = 0;
    if (!alloc_video_direct(size, &mapping, &physical))
    {
        lower_queue_depth();
        return -1;
    }
    slot.mapping = mapping;
    slot.physical = physical;
    slot.size = size;
    const int index = static_cast<int>(video_buffer_count_++);
    note_buffer_acquire(index, size);
    return index;
}

void FfmpegPlayer::release_video_buffer(int index)
{
    if (index >= 0 && static_cast<std::size_t>(index) < video_buffer_count_ &&
        video_free_count_ < kVideoPoolSlots)
    {
        video_free_buffers_[video_free_count_++] = index;
        note_buffer_release(index, video_buffers_[index].size);
    }
}

bool FfmpegPlayer::present_due_picture()
{
    // Pictures the clock has already passed are stale: one that was queued
    // before its time and is still waiting when the time has gone is dropped,
    // not shown late. The run is capped so a decoder slower than real time
    // keeps advancing the picture instead of settling on a still frame.
    while (!paused_ && !video_queue_.empty() && audio_active_ && clock_ > 0.0 &&
           late_drop_run_ < kMaxLateDropRun &&
           video_queue_.front().pts + kLateFrameToleranceS < clock_)
    {
        ++video_frames_dropped_;
        ++late_drop_run_;
        release_video_buffer(video_queue_.front().buffer);
        video_queue_.pop();
        note_video_drop();
    }
    if (video_queue_.empty())
    {
        return false;
    }

    const double pts = video_queue_.front().pts;
    // The first picture starts playback at once: there is no clock for it to
    // wait on yet. Afterwards the audio clock (or, video-only, the wall-clock
    // anchor taken below) decides when the next picture is due; while it is
    // ahead the picture is held, which is what keeps the video behind the
    // sound instead of racing ahead of it.
    const bool due = !picture_presented_ || pts <= clock_;
    if (!due)
    {
        return false;
    }

    if (exposed_buffer_ >= 0)
    {
        release_video_buffer(exposed_buffer_);
    }
    exposed_buffer_ = video_queue_.front().buffer;
    exposed_pts_ = pts;
    video_queue_.pop();
    picture_presented_ = true;
    late_drop_run_ = 0;

    if (!audio_active_ && !wall_anchor_)
    {
        // Video-only: the picture itself drives the clock from now on. The
        // anchor is taken when the picture is shown, not when it is decoded, so
        // a queue filled ahead of playback does not fast-forward the timeline.
        wall_anchor_ = true;
        wall_last_ = std::chrono::steady_clock::now();
        clock_ = pts;
    }
    return true;
}

void FfmpegPlayer::note_drift()
{
    if (!audio_active_ || !picture_presented_)
    {
        return;
    }
    // Positive means the picture on screen is ahead of the sound.
    const double drift = exposed_pts_ - clock_;
    if (drift > -kDriftLogS && drift < kDriftLogS)
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_drift_log_ < std::chrono::seconds(1))
    {
        return;
    }
    last_drift_log_ = now;
    log::line("ffmpeg: a/v drift %d ms", static_cast<int>(drift * 1000.0));
}

void FfmpegPlayer::emit_audio(AVFrame *frame)
{
    if (swr_ == nullptr || sink_ == nullptr || frame->nb_samples <= 0)
    {
        note_audio_silence("swr, sink or decoded frame missing");
        return;
    }
    int in_rate = frame->sample_rate;
    if (in_rate <= 0 && audio_.codec != nullptr)
    {
        in_rate = audio_.codec->sample_rate;
    }
    if (in_rate <= 0)
    {
        in_rate = kOutputRate;
    }

    const std::int64_t delay = swr_get_delay(swr_, in_rate);
    const int capacity = static_cast<int>(
        av_rescale_rnd(delay + frame->nb_samples, kOutputRate, in_rate, AV_ROUND_UP));
    if (capacity <= 0)
    {
        note_audio_silence("resampler capacity is zero");
        return;
    }
    const std::size_t needed = static_cast<std::size_t>(capacity) * 2u * sizeof(float);
    if (audio_scratch_size_ < needed)
    {
        // Grown with nothrow new like the picture slots: a heap that cannot
        // spare the resampler buffer drops this batch's audio instead of
        // calling std::terminate in this -fno-exceptions build.
        std::unique_ptr<std::uint8_t[]> fresh(new (std::nothrow) std::uint8_t[needed]);
        if (fresh == nullptr)
        {
            note_audio_silence("no memory for the resampler buffer");
            return;
        }
        audio_scratch_ = std::move(fresh);
        audio_scratch_size_ = needed;
    }

    std::uint8_t *out[1] = {audio_scratch_.get()};
    const std::uint8_t *const *in =
        frame->extended_data != nullptr ? frame->extended_data : frame->data;
    const int converted = swr_convert(swr_, out, capacity, in, frame->nb_samples);
    if (converted <= 0)
    {
        note_audio_silence("resampler produced no frames");
        return;
    }
    push_audio(reinterpret_cast<const float *>(audio_scratch_.get()),
               static_cast<std::size_t>(converted));
}

void FfmpegPlayer::push_audio(const float *stereo, std::size_t frames)
{
    if (frames == 0)
    {
        return;
    }
    if (carry_frames_ > 0)
    {
        flush_carry();
    }

    std::size_t written = 0;
    if (sink_ != nullptr)
    {
        written = sink_->write(stereo, frames);
    }
    else
    {
        note_audio_silence("no sink to write to");
    }
    audio_frames_written_ += written;
    if (!audio_first_write_logged_)
    {
        // The one line that proves the decoded audio really reaches the sink;
        // "nothing is audible" then has to come from after this point.
        audio_first_write_logged_ = true;
        log::line("ffmpeg: audio sink write %zu/%zu frames buffered=%zu", written, frames,
                  static_cast<std::size_t>(sink_ != nullptr ? sink_->buffered() : 0u));
    }
    if (written >= frames)
    {
        return;
    }
    note_audio_silence("sink accepted only part of the decoded audio");

    const std::size_t rest = frames - written;
    if (carry_frames_ + rest > kMaxCarryFrames && carry_frames_ > 0)
    {
        std::size_t drop = carry_frames_ + rest - kMaxCarryFrames;
        if (drop > carry_frames_)
        {
            drop = carry_frames_;
        }
        std::memmove(carry_.get(), carry_.get() + drop * 2,
                     (carry_frames_ - drop) * 2 * sizeof(float));
        carry_frames_ -= drop;
    }
    const std::size_t offset = carry_frames_ * 2;
    if (carry_capacity_ < offset + rest * 2)
    {
        // Grown with nothrow new like the picture slots: out of memory drops
        // this carried audio instead of aborting the app.
        std::unique_ptr<float[]> fresh(new (std::nothrow) float[offset + rest * 2]);
        if (fresh == nullptr)
        {
            note_audio_silence("no memory for the carry buffer");
            return;
        }
        if (carry_frames_ > 0)
        {
            std::memcpy(fresh.get(), carry_.get(), carry_frames_ * 2 * sizeof(float));
        }
        carry_ = std::move(fresh);
        carry_capacity_ = offset + rest * 2;
    }
    std::memcpy(carry_.get() + offset, stereo + written * 2, rest * 2 * sizeof(float));
    carry_frames_ += rest;
}

bool FfmpegPlayer::flush_carry()
{
    if (carry_frames_ == 0)
    {
        return true;
    }
    if (sink_ == nullptr)
    {
        note_audio_silence("no sink to drain the carry buffer");
        carry_frames_ = 0;
        return true;
    }
    const std::size_t written = sink_->write(carry_.get(), carry_frames_);
    audio_frames_written_ += written;
    if (written >= carry_frames_)
    {
        carry_frames_ = 0;
        return true;
    }
    if (written > 0)
    {
        std::memmove(carry_.get(), carry_.get() + written * 2,
                     (carry_frames_ - written) * 2 * sizeof(float));
        carry_frames_ -= written;
    }
    return false;
}

void FfmpegPlayer::update_clock()
{
    const auto now = std::chrono::steady_clock::now();
    if (audio_active_ && sink_ != nullptr)
    {
        const double written = static_cast<double>(audio_frames_written_);
        const double buffered = static_cast<double>(sink_->buffered());
        double played = written - buffered;
        if (played < 0.0)
        {
            played = 0.0;
        }
        clock_ = audio_base_s_ + played / static_cast<double>(kOutputRate);
    }
    else if (wall_anchor_)
    {
        double elapsed = std::chrono::duration<double>(now - wall_last_).count();
        if (elapsed > 0.5)
        {
            elapsed = 0.5; // a hitch must not fast-forward the timeline
        }
        if (elapsed > 0.0)
        {
            clock_ += elapsed;
        }
    }
    wall_last_ = now;
}

VideoFrameView FfmpegPlayer::poll_frame()
{
    // The one place a picture goes on screen: present_due_picture() drops what
    // the clock has passed, shows what is due and holds while the queue is
    // ahead. poll_frame() is called every rendered frame, so this runs on the
    // frame thread at display rate.
    const bool presented = present_due_picture();
    note_drift();

    VideoFrameView view;
    // Failure scenario: an exposed index that outlived a pool shrink would
    // index past video_buffers_, so the index is bounds-checked before use.
    // The view's width*height*4 is exactly the slot's size: the slot was
    // acquired for the same frame that set video_width_/video_height_, and a
    // resolution change clears the pool and resets exposed_buffer_ first.
    if (exposed_buffer_ >= 0 && static_cast<std::size_t>(exposed_buffer_) < video_buffer_count_ &&
        video_buffers_[exposed_buffer_].mapping != nullptr)
    {
        view.rgba = static_cast<const std::uint8_t *>(video_buffers_[exposed_buffer_].mapping);
        view.width = video_width_;
        view.height = video_height_;
        view.pts = exposed_pts_;
        view.fresh = presented;
    }
    return view;
}

void FfmpegPlayer::seek(double seconds)
{
    if (!running_)
    {
        return;
    }
    if (seconds < 0.0)
    {
        seconds = 0.0;
    }
    const std::int64_t timestamp =
        static_cast<std::int64_t>(seconds * static_cast<double>(AV_TIME_BASE));

    if (video_.format != nullptr)
    {
        avformat_seek_file(video_.format, -1, INT64_MIN, timestamp, INT64_MAX,
                           AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(video_.codec);
        video_.eof = false;
        video_.drained = false;
    }
    if (audio_.format != nullptr)
    {
        avformat_seek_file(audio_.format, -1, INT64_MIN, timestamp, INT64_MAX,
                           AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(audio_.codec);
        audio_.eof = false;
        audio_.drained = false;
    }
    if (sws_ != nullptr)
    {
        sws_freeContext(sws_);
        sws_ = nullptr;
    }
    if (swr_ != nullptr)
    {
        swr_close(swr_);
        swr_init(swr_);
    }

    carry_frames_ = 0;
    audio_frames_written_ = 0;
    audio_base_s_ = seconds;
    if (sink_ != nullptr)
    {
        sink_->drain();
    }

    std::size_t dropped = 0;
    while (!video_queue_.empty())
    {
        release_video_buffer(video_queue_.front().buffer);
        video_queue_.pop();
        ++dropped;
    }
    release_video_buffer(exposed_buffer_);
    exposed_buffer_ = -1;
    exposed_pts_ = kNoPts;
    picture_presented_ = false;
    late_drop_run_ = 0;
    // One line per seek: the clear is a risky transition and a crash right
    // after it must still be nameable in yt.log.
    log::line("ffmpeg: seek %.2fs cleared %zu queued pictures", seconds, dropped);
    last_video_pts_ = seconds;
    clock_ = seconds;
    wall_anchor_ = true;
    wall_last_ = std::chrono::steady_clock::now();
    ended_ = false;
}

void FfmpegPlayer::set_paused(bool paused)
{
    if (paused == paused_)
    {
        return;
    }
    paused_ = paused;
    if (!paused_)
    {
        wall_last_ = std::chrono::steady_clock::now();
        if (audio_active_ && sink_ != nullptr)
        {
            const double written = static_cast<double>(audio_frames_written_);
            const double buffered = static_cast<double>(sink_->buffered());
            double played = written - buffered;
            if (played < 0.0)
            {
                played = 0.0;
            }
            audio_base_s_ = clock_ - played / static_cast<double>(kOutputRate);
        }
    }
}

double FfmpegPlayer::duration_s() const
{
    if (video_.stream != nullptr && video_.stream->duration != AV_NOPTS_VALUE)
    {
        return static_cast<double>(video_.stream->duration) * av_q2d(video_.stream->time_base);
    }
    if (video_.format != nullptr && video_.format->duration != AV_NOPTS_VALUE)
    {
        return static_cast<double>(video_.format->duration) / static_cast<double>(AV_TIME_BASE);
    }
    return 0.0;
}

double FfmpegPlayer::buffered_s() const
{
    const double ahead = last_video_pts_ - clock_;
    return ahead > 0.0 ? ahead : 0.0;
}

void FfmpegPlayer::release_demuxer(Demuxer &demuxer)
{
    if (demuxer.packet != nullptr)
    {
        av_packet_free(&demuxer.packet);
    }
    if (demuxer.frame != nullptr)
    {
        av_frame_free(&demuxer.frame);
    }
    if (demuxer.codec != nullptr)
    {
        avcodec_free_context(&demuxer.codec);
    }
    if (demuxer.format != nullptr)
    {
        avformat_close_input(&demuxer.format);
    }
    demuxer.stream = nullptr;
    demuxer.stream_index = -1;
    demuxer.eof = false;
    demuxer.drained = false;
    demuxer.consecutive_errors = 0;
    demuxer.stalled_reads = 0;
    demuxer.last_error_log = std::chrono::steady_clock::time_point{};
}

void FfmpegPlayer::release()
{
    abort_.store(true);
    if (swr_ != nullptr)
    {
        swr_free(&swr_);
    }
    if (sws_ != nullptr)
    {
        sws_freeContext(sws_);
        sws_ = nullptr;
    }
    if (sws_hw_ != nullptr)
    {
        sws_freeContext(sws_hw_);
        sws_hw_ = nullptr;
    }
    if (hw_bsf_ != nullptr)
    {
        av_bsf_free(&hw_bsf_);
    }
    if (hw_filtered_packet_ != nullptr)
    {
        av_packet_free(&hw_filtered_packet_);
    }
    hw_bsf_checked_ = false;
    hw_bsf_needed_ = false;
    // Null in software mode, where the session was never created.
    hardware_.reset();
    release_demuxer(video_);
    release_demuxer(audio_);

    video_queue_.clear();
    clear_video_pool();
    audio_scratch_.reset();
    audio_scratch_size_ = 0;
    carry_.reset();
    carry_capacity_ = 0;
    carry_frames_ = 0;

    // Leftover samples this player queued but the sink hadn't played yet must not survive
    // into whatever opens next on the same shared sink (seek() already does this for the
    // same reason) — otherwise the next trailer's audio starts with a tail of this one's.
    if (sink_ != nullptr)
    {
        sink_->drain();
    }
    sink_ = nullptr;
    running_ = false;
    paused_ = false;
    ended_ = false;
    audio_active_ = false;
    quality_.clear();

    exposed_buffer_ = -1;
    exposed_pts_ = kNoPts;
    picture_presented_ = false;
    last_video_pts_ = 0.0;
    video_width_ = 0;
    video_height_ = 0;
    video_queue_depth_ = kVideoQueueDepth;
    frame_seen_ = false;

    audio_frames_written_ = 0;
    audio_frames_decoded_ = 0;
    audio_base_s_ = 0.0;
    audio_first_write_logged_ = false;
    audio_silence_reason_.clear();
    last_audio_log_ = std::chrono::steady_clock::time_point{};

    video_interval_s_ = 1.0 / 30.0;
    video_frames_dropped_ = 0;
    late_drop_run_ = 0;
    last_decode_log_ = std::chrono::steady_clock::time_point{};
    last_drop_log_ = std::chrono::steady_clock::time_point{};
    last_drift_log_ = std::chrono::steady_clock::time_point{};
    last_acquire_log_ = std::chrono::steady_clock::time_point{};
    last_release_log_ = std::chrono::steady_clock::time_point{};
    last_nomem_log_ = std::chrono::steady_clock::time_point{};

    clock_ = 0.0;
    wall_anchor_ = false;

    abort_.store(false);
    open_deadline_us_.store(0);
    update_deadline_us_.store(0);
    last_budget_log_ = std::chrono::steady_clock::time_point{};
}

} // namespace

std::unique_ptr<Player> make_player()
{
    return std::unique_ptr<Player>(new FfmpegPlayer());
}

} // namespace yt
