#include "VideoProp.hpp"

// FFmpeg 9 headers no longer wrap their declarations in extern "C"; C++
// consumers must provide the C linkage block themselves.
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>

namespace {

constexpr double kFixedStepGuard = 1.0e-9;

std::string errorText(int code){
    char buffer[AV_ERROR_MAX_STRING_SIZE]{};
    if(av_strerror(code, buffer, sizeof(buffer)) == 0){
        return buffer;
    }
    return "FFmpeg error " + std::to_string(code);
}

} // namespace

struct VideoProp::Impl {
    struct Frame {
        std::vector<std::uint8_t> rgba;
        int width = 0;
        int height = 0;
        double timestamp = 0.0;
    };

    // Runtime state.
    bool started = false;
    bool playing = false;
    double clock = 0.0;
    double duration = 0.0;
    double speed = 1.0;
    double pendingSeek = -1.0;
    bool loop = true;

    // Authored fields needed while decoding.
    std::string source;
    std::string loadedSource;
    std::string assetDirectory;
    std::string loadedAssetDirectory;
    bool loadAttempted = false;
    bool decoderAvailable = false;

    // Newest displayed frame and the next decoded sample held one frame
    // ahead of the clock.
    Frame current;
    Frame pending;
    bool hasCurrent = false;
    bool hasPending = false;
    bool frameReady = false;
    bool eof = false;
    bool reportedLag = false;

    AVFormatContext* format = nullptr;
    AVCodecContext* codec = nullptr;
    SwsContext* scaler = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* decoded = nullptr;
    int streamIndex = -1;
    bool flushSent = false;
    int width = 0;
    int height = 0;
    int frameWidth = 0;
    int frameHeight = 0;

    ~Impl(){
        shutdown();
    }

    void shutdown(){
        if(scaler != nullptr){
            sws_freeContext(scaler);
            scaler = nullptr;
        }
        if(decoded != nullptr){
            av_frame_free(&decoded);
        }
        if(packet != nullptr){
            av_packet_free(&packet);
        }
        if(codec != nullptr){
            avcodec_free_context(&codec);
        }
        if(format != nullptr){
            avformat_close_input(&format);
        }
        streamIndex = -1;
        flushSent = false;
        decoderAvailable = false;
        loadAttempted = false;
        loadedSource.clear();
        loadedAssetDirectory.clear();
        duration = 0.0;
        width = 0;
        height = 0;
        frameWidth = 0;
        frameHeight = 0;
        eof = false;
        hasPending = false;
        packet = nullptr;
        decoded = nullptr;
    }

    bool load(const std::string& path){
        shutdown();
        source = path;
        loadedSource = path;
        loadedAssetDirectory = assetDirectory;
        loadAttempted = true;
        reportedLag = false;

        if(path.empty()){
            std::fprintf(stderr, "[engine] video source is empty\n");
            return false;
        }

        std::filesystem::path absolute = std::filesystem::u8path(path);
        if(absolute.is_relative() && !assetDirectory.empty()){
            absolute = std::filesystem::u8path(assetDirectory) / absolute;
        }
        absolute = std::filesystem::absolute(absolute);
        std::error_code fileError;
        if(!std::filesystem::is_regular_file(absolute, fileError)){
            std::fprintf(
                stderr,
                "[engine] video file not found: %s\n",
                absolute.u8string().c_str()
            );
            return false;
        }

        const std::string filePath = absolute.u8string();
        int result = avformat_open_input(&format, filePath.c_str(), nullptr, nullptr);
        if(result < 0 || format == nullptr){
            std::fprintf(
                stderr,
                "[engine] failed to open video %s: %s\n",
                path.c_str(),
                errorText(result).c_str()
            );
            shutdown();
            return false;
        }
        result = avformat_find_stream_info(format, nullptr);
        if(result < 0){
            std::fprintf(
                stderr,
                "[engine] failed to read video stream info for %s: %s\n",
                path.c_str(),
                errorText(result).c_str()
            );
            shutdown();
            return false;
        }

        streamIndex = av_find_best_stream(
            format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0
        );
        if(streamIndex < 0){
            std::fprintf(
                stderr,
                "[engine] no video stream found in %s\n",
                path.c_str()
            );
            shutdown();
            return false;
        }

        AVStream* stream = format->streams[streamIndex];
        const AVCodec* decoder = avcodec_find_decoder(stream->codecpar->codec_id);
        if(decoder == nullptr){
            std::fprintf(
                stderr,
                "[engine] no FFmpeg decoder for video stream in %s\n",
                path.c_str()
            );
            shutdown();
            return false;
        }
        codec = avcodec_alloc_context3(decoder);
        if(codec == nullptr){
            shutdown();
            return false;
        }
        result = avcodec_parameters_to_context(codec, stream->codecpar);
        if(result >= 0){
            result = avcodec_open2(codec, decoder, nullptr);
        }
        if(result < 0){
            std::fprintf(
                stderr,
                "[engine] failed to open FFmpeg decoder for %s: %s\n",
                path.c_str(),
                errorText(result).c_str()
            );
            shutdown();
            return false;
        }

        packet = av_packet_alloc();
        decoded = av_frame_alloc();
        if(packet == nullptr || decoded == nullptr){
            shutdown();
            return false;
        }

        duration = 0.0;
        if(format->duration != AV_NOPTS_VALUE && format->duration > 0){
            duration = static_cast<double>(format->duration) /
                static_cast<double>(AV_TIME_BASE);
        }else if(stream->duration != AV_NOPTS_VALUE && stream->duration > 0){
            duration = static_cast<double>(stream->duration) *
                av_q2d(stream->time_base);
        }
        width = codec->width;
        height = codec->height;
        frameWidth = width;
        frameHeight = height;

        decoderAvailable = true;
        hasCurrent = false;
        hasPending = false;
        frameReady = false;
        eof = false;
        flushSent = false;
        clock = 0.0;
        pendingSeek = -1.0;
        return true;
    }

    void convertFrame(Frame& out){
        const int frameWidthNow = decoded->width;
        const int frameHeightNow = decoded->height;
        scaler = sws_getCachedContext(
            scaler,
            frameWidthNow,
            frameHeightNow,
            static_cast<AVPixelFormat>(decoded->format),
            frameWidthNow,
            frameHeightNow,
            AV_PIX_FMT_RGBA,
            SWS_BILINEAR,
            nullptr,
            nullptr,
            nullptr
        );
        if(scaler == nullptr){
            out.rgba.clear();
            return;
        }
        width = frameWidthNow;
        height = frameHeightNow;
        frameWidth = frameWidthNow;
        frameHeight = frameHeightNow;

        out.width = frameWidthNow;
        out.height = frameHeightNow;
        out.rgba.resize(
            static_cast<std::size_t>(frameWidthNow) *
            static_cast<std::size_t>(frameHeightNow) * 4
        );
        std::uint8_t* destination[4] = {out.rgba.data(), nullptr, nullptr, nullptr};
        const int destinationStride[4] = {frameWidthNow * 4, 0, 0, 0};
        sws_scale(
            scaler,
            decoded->data,
            decoded->linesize,
            0,
            frameHeightNow,
            destination,
            destinationStride
        );
        int64_t timestamp = decoded->best_effort_timestamp;
        if(timestamp == AV_NOPTS_VALUE){
            timestamp = decoded->pts;
        }
        if(timestamp == AV_NOPTS_VALUE){
            timestamp = 0;
        }
        out.timestamp = static_cast<double>(timestamp) *
            av_q2d(format->streams[streamIndex]->time_base);
    }

    bool readNext(Frame& out){
        if(codec == nullptr || format == nullptr || decoded == nullptr ||
           packet == nullptr){
            return false;
        }
        // Decode until one displayable frame is produced. Skipped frames and
        // non-video packets are consumed here so callers only see video frames.
        for(int guard = 0; guard < 100000; ++guard){
            const int receiveResult = avcodec_receive_frame(codec, decoded);
            if(receiveResult == 0){
                Frame frame;
                convertFrame(frame);
                av_frame_unref(decoded);
                if(frame.rgba.empty()){
                    return false;
                }
                out = std::move(frame);
                return true;
            }
            if(receiveResult == AVERROR_EOF){
                eof = true;
                return false;
            }
            if(receiveResult != AVERROR(EAGAIN)){
                eof = true;
                return false;
            }
            if(flushSent){
                eof = true;
                return false;
            }

            const int readResult = av_read_frame(format, packet);
            if(readResult < 0){
                avcodec_send_packet(codec, nullptr);
                flushSent = true;
                continue;
            }
            if(packet->stream_index != streamIndex){
                av_packet_unref(packet);
                continue;
            }
            const int sendResult = avcodec_send_packet(codec, packet);
            av_packet_unref(packet);
            if(sendResult < 0 && sendResult != AVERROR(EAGAIN)){
                // Skip corrupt packets and continue with the next one.
                continue;
            }
        }
        eof = true;
        return false;
    }

    void discardDecoded(){
        hasPending = false;
        eof = false;
        flushSent = false;
    }

    void applySeek(double seconds){
        if(format != nullptr && codec != nullptr && streamIndex >= 0){
            AVStream* stream = format->streams[streamIndex];
            const int64_t target = av_rescale_q(
                static_cast<int64_t>(std::llround(seconds * AV_TIME_BASE)),
                AV_TIME_BASE_Q,
                stream->time_base
            );
            av_seek_frame(format, streamIndex, target, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(codec);
        }
        clock = std::max(0.0, seconds);
        pendingSeek = -1.0;
        discardDecoded();
    }

    // Moves the newest decoded sample whose timestamp is at or before the
    // clock into `current`.
    void pump(){
        if(!decoderAvailable){
            return;
        }
        if(!hasPending && !eof){
            hasPending = readNext(pending);
        }
        int consumed = 0;
        while(hasPending && pending.timestamp <= clock + kFixedStepGuard &&
              consumed < 8){
            current = std::move(pending);
            hasCurrent = true;
            frameReady = true;
            hasPending = false;
            ++consumed;
            hasPending = readNext(pending);
        }
        if(consumed == 8 && hasPending && pending.timestamp < clock - 0.5 &&
           !reportedLag){
            reportedLag = true;
            std::fprintf(
                stderr,
                "[engine] video decoding is behind playback for %s\n",
                loadedSource.c_str()
            );
        }
    }

    void rewindForLoop(){
        applySeek(0.0);
        eof = false;
    }

    void update(
        double deltaSeconds,
        double authoredAutoplay,
        double authoredSpeed,
        bool authoredLoop
    ){
        loop = authoredLoop;
        speed = authoredSpeed;

        if(!started){
            started = true;
            playing = authoredAutoplay;
        }

        const std::string wantedSource = source;
        if(!loadAttempted || loadedSource != wantedSource ||
           loadedAssetDirectory != assetDirectory){
            if(!load(wantedSource)){
                playing = false;
                return;
            }
        }
        if(!decoderAvailable){
            return;
        }

        if(pendingSeek >= 0.0){
            applySeek(pendingSeek);
        }

        if(playing && deltaSeconds > 0.0){
            clock += deltaSeconds * speed;
            if(duration > 0.0 && clock >= duration - kFixedStepGuard){
                if(loop){
                    rewindForLoop();
                }else{
                    clock = duration;
                    playing = false;
                }
            }
        }

        pump();

        if(playing && eof && !hasPending){
            if(loop){
                rewindForLoop();
                pump();
            }else if(duration <= 0.0){
                playing = false;
            }
        }
    }

    void play(){
        started = true;
        playing = true;
    }

    void pause(){
        started = true;
        playing = false;
    }

    void stop(){
        started = true;
        playing = false;
        clock = 0.0;
        pendingSeek = 0.0;
    }

    void seek(double seconds){
        started = true;
        double target = std::max(0.0, seconds);
        if(duration > 0.0){
            target = std::min(target, duration);
        }
        pendingSeek = target;
    }
};

VideoProp::Impl& VideoProp::ensureImpl(){
    if(!impl_){
        impl_ = std::make_shared<Impl>();
    }
    return *impl_;
}

void VideoProp::play(){
    ensureImpl().play();
}

void VideoProp::pause(){
    ensureImpl().pause();
}

void VideoProp::stop(){
    ensureImpl().stop();
}

void VideoProp::seek(double seconds){
    ensureImpl().seek(seconds);
}

bool VideoProp::playing() const{
    if(!impl_){
        return autoplay;
    }
    if(!impl_->started){
        return autoplay;
    }
    return impl_->playing;
}

double VideoProp::duration() const{
    return impl_ ? impl_->duration : 0.0;
}

double VideoProp::currentTime() const{
    return impl_ ? impl_->clock : 0.0;
}

int VideoProp::frameWidth() const{
    return impl_ ? impl_->frameWidth : 0;
}

int VideoProp::frameHeight() const{
    return impl_ ? impl_->frameHeight : 0;
}

void VideoProp::update(
    double deltaSeconds,
    const std::string& assetDirectory
){
    Impl& impl = ensureImpl();
    impl.source = source;
    impl.assetDirectory = assetDirectory;
    impl.update(deltaSeconds, autoplay, speed, loop);
}

bool VideoProp::consumeFrame(
    std::vector<std::uint8_t>& rgba,
    int& width,
    int& height
){
    if(!impl_ || !impl_->frameReady || !impl_->hasCurrent){
        return false;
    }
    impl_->frameReady = false;
    rgba = impl_->current.rgba;
    width = impl_->current.width;
    height = impl_->current.height;
    return true;
}

void VideoProp::reset(){
    impl_.reset();
}
