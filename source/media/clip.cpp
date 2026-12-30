// MuseNX2 — SPDX-License-Identifier: MIT
#include "media/clip.h"

#include <SDL2/SDL_timer.h>
#include <cmath>
#include <cstdio>

#include "core/log.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

namespace mnx::media {
namespace {
constexpr int kMostWidth = 3840, kMostHeight = 2160;
constexpr int kReadBytes = 64 << 10;

// The file is read here and not by FFmpeg, for which "sdmc:/..." and "romfs:/..." are addresses of a protocol that does not
// exist: with them, on the console, no video opened.
int readFile(void* file, uint8_t* to, int size) {
    const size_t n = std::fread(to, 1, size_t(size), static_cast<FILE*>(file));
    return n ? int(n) : std::ferror(static_cast<FILE*>(file)) ? AVERROR(EIO) : AVERROR_EOF;
}
int64_t seekFile(void* file, int64_t to, int whence) {
    FILE* f = static_cast<FILE*>(file);
    if (whence & AVSEEK_SIZE) {
        const long here = std::ftell(f);
        if (here < 0 || std::fseek(f, 0, SEEK_END) != 0) return AVERROR(EIO);
        const long size = std::ftell(f);
        return std::fseek(f, here, SEEK_SET) == 0 ? int64_t(size) : AVERROR(EIO);
    }
    whence &= ~AVSEEK_FORCE;
    return std::fseek(f, long(to), whence) == 0 ? int64_t(std::ftell(f)) : AVERROR(EIO);
}
}

Clip::Clip() = default;

Clip::~Clip() {
    video_.reset();
    swr_free(&swr_);
    av_frame_free(&audioFrame_);
    avcodec_free_context(&audio_);
    av_packet_free(&packet_);
    avformat_close_input(&format_);
    if (io_) av_freep(&io_->buffer);
    avio_context_free(&io_);
    if (file_) std::fclose(file_);
}

Clip::Item Clip::fail(const char* what) {
    error_ = what;
    return Item::Error;
}

bool Clip::open(const std::string& path, const DecoderFactory& hardware, std::string& error) {
    auto no = [&](const std::string& why) {
        error = error_ = why;
        return false;
    };
    if (format_) return no("already open");
    if (file_) return no("already tried");
    if (!(file_ = std::fopen(path.c_str(), "rb"))) return no("the video's file does not open");
    uint8_t* buffer = static_cast<uint8_t*>(av_malloc(kReadBytes));
    io_ = buffer ? avio_alloc_context(buffer, kReadBytes, 0, file_, readFile, nullptr, seekFile) : nullptr;
    if (!io_) av_free(buffer);
    if (!io_ || !(format_ = avformat_alloc_context())) return no("out of memory");
    format_->pb = io_;
    if (const int e = avformat_open_input(&format_, nullptr, nullptr, nullptr); e < 0) {  // which frees the context
        char why[AV_ERROR_MAX_STRING_SIZE] = "";
        av_strerror(e, why, sizeof(why));
        return no(std::string("the video does not open: ") + why);
    }
    if (avformat_find_stream_info(format_, nullptr) < 0) return no("the video cannot be read");
    videoStream_ = av_find_best_stream(format_, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (videoStream_ < 0) return no("no video in the file");
    const AVStream* s = format_->streams[videoStream_];
    const AVCodecParameters& par = *s->codecpar;
    if (par.codec_id != AV_CODEC_ID_H264) return no("the video is not H.264");
    if (par.width <= 0 || par.height <= 0 || par.width > kMostWidth || par.height > kMostHeight)
        return no("the video's size is not supported");
    if (!(packet_ = av_packet_alloc())) return no("out of memory");

    AVRational rate = s->avg_frame_rate.num ? s->avg_frame_rate : s->r_frame_rate;
    info_.width = par.width;
    info_.height = par.height;
    info_.fps = rate.num && rate.den ? av_q2d(rate) : 30;
    if (!(info_.fps >= 1 && info_.fps <= 240)) info_.fps = 30;
    videoStart_ = s->start_time == AV_NOPTS_VALUE ? 0 : double(s->start_time) * av_q2d(s->time_base);
    if (s->duration > 0)
        info_.duration = double(s->duration) * av_q2d(s->time_base);
    else if (format_->duration > 0)
        info_.duration = double(format_->duration) / AV_TIME_BASE;

    std::string why;
    if (hardware && (video_ = hardware())) {
        isHardware_ = video_->open(par, s->time_base, info_.fps, why);
        if (!isHardware_) {
            fallback_ = why;
            hardwareFailed();
            logf("hardware decoder not used: %s", why.c_str());
            video_.reset();
        }
    }
    if (!video_) {
        video_ = makeSoftwareDecoder();
        if (!video_->open(par, s->time_base, info_.fps, why)) return no(why);
    }
    info_.decoder = video_->name();
    info_.audio = openAudio();
    return true;
}

// A room with sound that cannot be played is still a room: it goes on without it.
bool Clip::openAudio() {
    audioStream_ = av_find_best_stream(format_, AVMEDIA_TYPE_AUDIO, -1, videoStream_, nullptr, 0);
    if (audioStream_ < 0) return false;
    const AVStream* s = format_->streams[audioStream_];
    const AVCodec* codec = avcodec_find_decoder(s->codecpar->codec_id);
    audio_ = codec ? avcodec_alloc_context3(codec) : nullptr;
    audioFrame_ = av_frame_alloc();
    if (audio_) audio_->pkt_timebase = s->time_base;
    if (!audio_ || !audioFrame_ || avcodec_parameters_to_context(audio_, s->codecpar) < 0 ||
        avcodec_open2(audio_, codec, nullptr) < 0) {
        logf("the sound of the video is not supported");
        avcodec_free_context(&audio_);
        audioStream_ = -1;
        return false;
    }
    return true;
}

bool Clip::decodeAudio(AudioChunk& out) {
    out.samples.clear();
    if (avcodec_send_packet(audio_, packet_) < 0) return false;
    bool first = true;
    while (avcodec_receive_frame(audio_, audioFrame_) >= 0) {
        AVFrame* f = audioFrame_;
        if (!swr_) {
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            if (swr_alloc_set_opts2(&swr_, &stereo, AV_SAMPLE_FMT_S16, kAudioRate, &f->ch_layout,
                                    AVSampleFormat(f->format), f->sample_rate, 0, nullptr) < 0 ||
                swr_init(swr_) < 0) {
                swr_free(&swr_);
                av_frame_unref(f);
                return false;
            }
        }
        if (first && f->best_effort_timestamp != AV_NOPTS_VALUE)
            out.pts = double(f->best_effort_timestamp) * av_q2d(audio_->pkt_timebase) -
                      double(swr_get_delay(swr_, kAudioRate)) / kAudioRate;
        first = false;
        int most = swr_get_out_samples(swr_, f->nb_samples);
        size_t old = out.samples.size();
        out.samples.resize(old + size_t(most) * kAudioChannels);
        uint8_t* to = reinterpret_cast<uint8_t*>(out.samples.data() + old);
        int n = swr_convert(swr_, &to, most, const_cast<const uint8_t**>(f->extended_data), f->nb_samples);
        out.samples.resize(old + size_t(n > 0 ? n : 0) * kAudioChannels);
        av_frame_unref(f);
    }
    return !out.samples.empty();
}

bool Clip::seekStart() {
    const AVStream* s = format_->streams[videoStream_];
    int64_t start = s->start_time == AV_NOPTS_VALUE ? 0 : s->start_time;
    if (av_seek_frame(format_, videoStream_, start, AVSEEK_FLAG_BACKWARD) < 0) return false;
    if (audio_) avcodec_flush_buffers(audio_);
    swr_free(&swr_);
    av_packet_unref(packet_);
    packetHeld_ = fileEnded_ = drainSent_ = false;
    return true;
}

// Goes on at the picture after the last one that was given.
bool Clip::useSoftware(const std::string& why) {
    logf("hardware decoder left at %.3f s: %s", lastPts_, why.c_str());
    fallback_ = why;
    hardwareFailed();
    isHardware_ = false;
    video_ = makeSoftwareDecoder();
    const AVStream* s = format_->streams[videoStream_];
    std::string e;
    if (!video_->open(*s->codecpar, s->time_base, info_.fps, e) || !seekStart()) return false;
    info_.decoder = video_->name();
    skipTo_ = lastPts_;
    return true;
}

bool Clip::rewind() {
    if (!seekStart()) {
        error_ = "the video does not go back";
        return false;
    }
    lastPts_ = skipTo_ = -1;
    if (!video_->flush()) return isHardware_ && useSoftware("flush failed");
    return true;
}

Clip::Item Clip::next(VideoFrame& frame, AudioChunk& audio) {
    if (!video_) return fail("not open");
    for (;;) {
        DecodeStatus s = video_->receive(frame);
        if (s == DecodeStatus::Ok) {
            const double step = 1 / info_.fps;
            frame.pts = frame.pts < 0 ? (lastPts_ < 0 ? 0 : lastPts_ + step) : std::fmax(0, frame.pts - videoStart_);
            frame.duration = step;
            if (skipTo_ >= 0 && frame.pts <= skipTo_ + step / 4) continue;
            skipTo_ = -1;
            lastPts_ = frame.pts;
            return Item::Video;
        }
        if (s == DecodeStatus::End) return Item::End;
        if (s == DecodeStatus::Error) {
            if (isHardware_ && useSoftware("decoding failed")) continue;
            return fail("the video cannot be decoded");
        }
        if (!packetHeld_ && !fileEnded_) {
            int e = av_read_frame(format_, packet_);
            if (e == AVERROR_EOF)
                fileEnded_ = true;
            else if (e < 0)
                return fail("the file cannot be read");
            else if (packet_->stream_index == audioStream_ && audioWanted_) {
                bool got = decodeAudio(audio);
                av_packet_unref(packet_);
                if (got && skipTo_ < 0) return Item::Audio;
                continue;
            } else if (packet_->stream_index != videoStream_) {
                av_packet_unref(packet_);
                continue;
            } else
                packetHeld_ = true;
        }
        if (packetHeld_ || !drainSent_) {
            s = video_->send(packetHeld_ ? packet_ : nullptr);
            if (s == DecodeStatus::Ok) {
                if (packetHeld_)
                    av_packet_unref(packet_);
                else
                    drainSent_ = true;
                packetHeld_ = false;
            } else if (s == DecodeStatus::Again) {
                SDL_Delay(1);  // the hardware is busy; FFmpeg never gets here
            } else if (isHardware_) {
                if (!useSoftware("the decoder refused the video")) return fail("the video cannot be decoded");
            } else {
                av_packet_unref(packet_);  // a damaged packet: the next one may be good
                packetHeld_ = false;
                if (++badPackets_ > 100) return fail("the video is damaged");
            }
        }
    }
}
}  // namespace mnx::media
