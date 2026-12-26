#ifndef ENGINE_AUDIO_AUDIOGRAPHMIXER_HPP
#define ENGINE_AUDIO_AUDIOGRAPHMIXER_HPP

#include "AudioGraph.hpp"

#include <cstdint>
#include <memory>
#include <vector>

// Software mixer for the 2D audio node graph. Every path from a source to an
// output is evaluated independently in authored order; OpenAL only plays the
// resulting stereo stream.
class AudioGraphMixer {
    public:
        AudioGraphMixer();
        ~AudioGraphMixer();
        AudioGraphMixer(AudioGraphMixer&&) noexcept;
        AudioGraphMixer& operator=(AudioGraphMixer&&) noexcept;
        AudioGraphMixer(const AudioGraphMixer&) = delete;
        AudioGraphMixer& operator=(const AudioGraphMixer&) = delete;

        void configure(const std::vector<AudioGraphPath>& paths);
        // Processes interleaved stereo 16-bit PCM in place. When no path is
        // configured the output is silence (the source has no route).
        void process(std::int16_t* interleavedStereo, std::size_t frames);
        bool empty() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
};

#endif
