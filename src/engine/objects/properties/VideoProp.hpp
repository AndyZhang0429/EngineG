#ifndef OBJECT_PROPERTIES_VIDEOPROP_HPP
#define OBJECT_PROPERTIES_VIDEOPROP_HPP

#include "../Utils.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// 2D video playback. The property owns only the picture; the video's audio
// track is deliberately not decoded or routed into the audio graph.
//
// The decoder is backed by FFmpeg (libavformat/libavcodec/libswscale) through
// the LibraryLoader-provided package, so the same implementation works on
// Windows, Linux and macOS. The package is required at configure time.
class VideoProp {
    public:
        enum class Fit {
            Stretch,
            Contain,
            Cover
        };

        // Authored fields.
        std::string source;          // Relative to Assets/Videos.
        bool loop = true;
        bool autoplay = true;
        double speed = 1.0;          // Must be greater than zero.
        double opacity = 1.0;        // [0, 1].
        Fit fit = Fit::Contain;

        // Runtime controls. Playback position is never written back to the
        // authored fields.
        void play();
        void pause();
        void stop();
        void seek(double seconds);
        bool playing() const;
        double duration() const;
        double currentTime() const;
        int frameWidth() const;
        int frameHeight() const;

        // Engine-facing: advance the video clock and decode the newest frame
        // that is due. consumeFrame returns true once per newly displayed
        // frame, with tightly packed RGBA8 pixels.
        void update(
            double deltaSeconds,
            const std::string& assetDirectory = std::string()
        );
        bool consumeFrame(std::vector<std::uint8_t>& rgba, int& width, int& height);

        // Drops any loaded decoder and frame, so the next update reloads the
        // source and applies the authored startup fields again.
        void reset();

    private:
        struct Impl;
        std::shared_ptr<Impl> impl_;

        Impl& ensureImpl();
        const Impl* peekImpl() const{
            return impl_.get();
        }
};

#endif
