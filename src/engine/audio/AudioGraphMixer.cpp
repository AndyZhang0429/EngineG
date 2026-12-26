#include "AudioGraphMixer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

namespace {

constexpr double kSampleRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

std::string lowerCopy(std::string value){
    for(char& character : value){
        if(character >= 'A' && character <= 'Z'){
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}

double paramOr(const AudioEffectConfig& effect, const char* name, double fallback){
    const auto it = effect.params.find(name);
    return it == effect.params.end() ? fallback : it->second;
}

struct Biquad {
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
    std::array<double, 2> z1{0.0, 0.0};
    std::array<double, 2> z2{0.0, 0.0};
};

double gainDb(double linear){
    return 20.0 * std::log10(std::max(linear, 1.0e-6));
}

Biquad lowShelf(double frequency, double gainLinear){
    const double a = std::pow(10.0, gainDb(gainLinear) / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(frequency, 20.0, kSampleRate * 0.45) / kSampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) * 0.5 * std::sqrt(2.0);
    const double two = 2.0 * std::sqrt(a) * alpha;
    const double a0 = (a + 1.0) + (a - 1.0) * cosw + two;
    Biquad q;
    q.b0 = a * ((a + 1.0) - (a - 1.0) * cosw + two) / a0;
    q.b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosw) / a0;
    q.b2 = a * ((a + 1.0) - (a - 1.0) * cosw - two) / a0;
    q.a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosw) / a0;
    q.a2 = ((a + 1.0) + (a - 1.0) * cosw - two) / a0;
    return q;
}

Biquad highShelf(double frequency, double gainLinear){
    const double a = std::pow(10.0, gainDb(gainLinear) / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(frequency, 20.0, kSampleRate * 0.45) / kSampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) * 0.5 * std::sqrt(2.0);
    const double two = 2.0 * std::sqrt(a) * alpha;
    const double a0 = (a + 1.0) - (a - 1.0) * cosw + two;
    Biquad q;
    q.b0 = a * ((a + 1.0) + (a - 1.0) * cosw + two) / a0;
    q.b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosw) / a0;
    q.b2 = a * ((a + 1.0) + (a - 1.0) * cosw - two) / a0;
    q.a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosw) / a0;
    q.a2 = ((a + 1.0) - (a - 1.0) * cosw - two) / a0;
    return q;
}

Biquad peak(double frequency, double gainLinear, double width){
    const double a = std::pow(10.0, gainDb(gainLinear) / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(frequency, 20.0, kSampleRate * 0.45) / kSampleRate;
    const double bandwidth = std::clamp(0.3 + 1.25 * width, 0.1, 4.0);
    const double q = std::clamp(
        std::sqrt(std::pow(2.0, bandwidth)) /
            (std::pow(2.0, bandwidth) - 1.0),
        0.1,
        20.0
    );
    const double alpha = std::sin(w0) / (2.0 * q);
    const double cosw = std::cos(w0);
    const double a0 = 1.0 + alpha / a;
    Biquad result;
    result.b0 = (1.0 + alpha * a) / a0;
    result.b1 = (-2.0 * cosw) / a0;
    result.b2 = (1.0 - alpha * a) / a0;
    result.a1 = (-2.0 * cosw) / a0;
    result.a2 = (1.0 - alpha / a) / a0;
    return result;
}

Biquad lowpass(double frequency, double q){
    const double w0 = 2.0 * kPi * std::clamp(frequency, 10.0, kSampleRate * 0.45) / kSampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(q, 0.1));
    const double a0 = 1.0 + alpha;
    Biquad result;
    result.b0 = (1.0 - cosw) * 0.5 / a0;
    result.b1 = (1.0 - cosw) / a0;
    result.b2 = result.b0;
    result.a1 = (-2.0 * cosw) / a0;
    result.a2 = (1.0 - alpha) / a0;
    return result;
}

Biquad highpass(double frequency, double q){
    const double w0 = 2.0 * kPi * std::clamp(frequency, 10.0, kSampleRate * 0.45) / kSampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(q, 0.1));
    const double a0 = 1.0 + alpha;
    Biquad result;
    result.b0 = (1.0 + cosw) * 0.5 / a0;
    result.b1 = -(1.0 + cosw) / a0;
    result.b2 = result.b0;
    result.a1 = (-2.0 * cosw) / a0;
    result.a2 = (1.0 - alpha) / a0;
    return result;
}

Biquad bandpassFilter(double frequency, double q){
    const double w0 = 2.0 * kPi * std::clamp(frequency, 10.0, kSampleRate * 0.45) / kSampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(q, 0.1));
    const double a0 = 1.0 + alpha;
    Biquad result;
    result.b0 = alpha / a0;
    result.b1 = 0.0;
    result.b2 = -alpha / a0;
    result.a1 = (-2.0 * cosw) / a0;
    result.a2 = (1.0 - alpha) / a0;
    return result;
}

void applyBiquad(Biquad& band, double* data, std::size_t frames){
    for(std::size_t index = 0; index < frames; ++index){
        const double input = data[index];
        const int channel = 0;
        const double output = band.b0 * input +
            band.z1[static_cast<std::size_t>(channel)];
        band.z1[static_cast<std::size_t>(channel)] =
            band.b1 * input -
            band.a1 * output +
            band.z2[static_cast<std::size_t>(channel)];
        band.z2[static_cast<std::size_t>(channel)] =
            band.b2 * input - band.a2 * output;
        data[index] = output;
    }
}

double curveGainDb(
    const std::vector<AudioEqPoint>& points,
    double frequency
){
    if(points.empty()){
        return 0.0;
    }
    if(points.size() == 1){
        return points.front().gainDb;
    }
    const double x = std::log10(std::clamp(frequency, 20.0, 20000.0));
    const std::size_t count = points.size();
    std::vector<double> xs(count);
    std::vector<double> ys(count);
    for(std::size_t index = 0; index < count; ++index){
        xs[index] = std::log10(
            std::clamp(points[index].frequency, 20.0, 20000.0)
        );
        ys[index] = points[index].gainDb;
        if(index > 0 && xs[index] <= xs[index - 1]){
            xs[index] = xs[index - 1] + 1.0e-6;
        }
    }
    if(x <= xs.front()){
        return ys.front();
    }
    if(x >= xs.back()){
        return ys.back();
    }
    std::vector<double> slopes(count - 1, 0.0);
    for(std::size_t index = 0; index + 1 < count; ++index){
        const double h = xs[index + 1] - xs[index];
        slopes[index] = h > 1.0e-9
            ? (ys[index + 1] - ys[index]) / h
            : 0.0;
    }
    std::vector<double> tangents(count, 0.0);
    if(count == 2){
        tangents[0] = slopes[0];
        tangents[1] = slopes[0];
    }else{
        tangents[0] = slopes[0];
        tangents[count - 1] = slopes[count - 2];
        for(std::size_t index = 1; index + 1 < count; ++index){
            if(slopes[index - 1] * slopes[index] <= 0.0){
                tangents[index] = 0.0;
            }else{
                const double h0 = xs[index] - xs[index - 1];
                const double h1 = xs[index + 1] - xs[index];
                const double w1 = 2.0 * h1 + h0;
                const double w2 = h1 + 2.0 * h0;
                tangents[index] = (w1 + w2) / (
                    w1 / slopes[index - 1] + w2 / slopes[index]
                );
            }
        }
    }
    std::size_t segment = 0;
    while(segment + 1 < count && x > xs[segment + 1]){
        ++segment;
    }
    const double h = std::max(xs[segment + 1] - xs[segment], 1.0e-9);
    const double t = std::clamp((x - xs[segment]) / h, 0.0, 1.0);
    const double t2 = t * t;
    const double t3 = t2 * t;
    return (2.0 * t3 - 3.0 * t2 + 1.0) * ys[segment] +
        (t3 - 2.0 * t2 + t) * h * tangents[segment] +
        (-2.0 * t3 + 3.0 * t2) * ys[segment + 1] +
        (t3 - t2) * h * tangents[segment + 1];
}

struct EffectState {
    std::string type;
    double wet = 1.0;
    double outputGain = 1.0;
    std::vector<Biquad> bands;
    std::vector<double> fir;
    std::array<std::vector<double>, 2> firHistory;
    std::array<int, 2> firPos{0, 0};
    std::array<std::vector<double>, 2> delay;
    std::array<int, 2> delayPos{0, 0};
    std::array<double, 2> dampState{0.0, 0.0};
    std::array<double, 2> envelope{0.0, 0.0};
    double feedback = 0.0;
    double damping = 0.0;
    double delayBase = 0.0;
    double delayDepth = 0.0;
    double rate = 0.0;
    double phase = 0.0;
    double frequency = 440.0;
    double drive = 1.0;
    bool triangle = false;
    double attack = 0.01;
    double release = 0.1;
    double peakGain = 0.0;
    double resonance = 1.0;

    void configure(const AudioEffectConfig& config);
    void process(std::vector<double>& left, std::vector<double>& right);

    private:
        void processDirectForm(std::vector<double>& data, int channel);
};

void EffectState::configure(const AudioEffectConfig& config){
    type = lowerCopy(config.type);
    wet = std::clamp(paramOr(config, "wet", 1.0), 0.0, 1.0);
    outputGain = std::max(0.0, paramOr(config, "gain", 1.0));
    bands.clear();
    fir.clear();
    for(auto& history : firHistory){
        history.clear();
    }
    firPos = {0, 0};
    for(auto& line : delay){
        line.clear();
    }
    delayPos = {0, 0};
    dampState = {0.0, 0.0};
    envelope = {0.0, 0.0};
    phase = 0.0;

    if(type == "lowpass" || type == "highpass" || type == "bandpass"){
        const double f = std::clamp(
            paramOr(config, "frequency", 500.0), 10.0, 22000.0
        );
        if(type == "lowpass"){
            bands.push_back(lowpass(f, 0.707));
        }else if(type == "highpass"){
            bands.push_back(highpass(f, 0.707));
        }else{
            bands.push_back(bandpassFilter(f, 1.0));
        }
        return;
    }
    if(type == "equalizer"){
        if(config.curve.size() >= 2){
            constexpr int kTaps = 255;
            constexpr int kHalf = (kTaps - 1) / 2;
            fir.assign(kTaps, 0.0);
            for(int tap = 0; tap < kTaps; ++tap){
                const double center = static_cast<double>(tap - kHalf);
                double sum = 0.0;
                for(int bin = 0; bin <= kHalf; ++bin){
                    const double f = static_cast<double>(bin) * kSampleRate /
                        static_cast<double>(kTaps);
                    const double db = curveGainDb(config.curve, f);
                    const double magnitude = std::pow(10.0, db / 20.0);
                    sum += (bin == 0 ? 1.0 : 2.0) * magnitude *
                        std::cos(
                            2.0 * kPi * static_cast<double>(bin) *
                            center / static_cast<double>(kTaps)
                        );
                }
                fir[static_cast<std::size_t>(tap)] = sum /
                    static_cast<double>(kTaps);
            }
            for(auto& history : firHistory){
                history.assign(kTaps, 0.0);
            }
        }else{
            bands.push_back(lowShelf(
                paramOr(config, "lowCutoff", 200.0),
                paramOr(config, "lowGain", 1.0)
            ));
            bands.push_back(peak(
                paramOr(config, "mid1Center", 500.0),
                paramOr(config, "mid1Gain", 1.0),
                paramOr(config, "mid1Width", 1.0)
            ));
            bands.push_back(peak(
                paramOr(config, "mid2Center", 3000.0),
                paramOr(config, "mid2Gain", 1.0),
                paramOr(config, "mid2Width", 1.0)
            ));
            bands.push_back(highShelf(
                paramOr(config, "highCutoff", 6000.0),
                paramOr(config, "highGain", 1.0)
            ));
        }
        return;
    }
    if(type == "echo" || type == "reverb"){
        const double delaySeconds = std::clamp(
            paramOr(config, "delay", type == "reverb" ? 0.05 : 0.1),
            0.001,
            0.5
        );
        const std::size_t size = static_cast<std::size_t>(
            delaySeconds * kSampleRate
        ) + 1;
        for(auto& line : delay){
            line.assign(size, 0.0);
        }
        delayBase = delaySeconds * kSampleRate;
        if(type == "echo"){
            feedback = std::clamp(paramOr(config, "feedback", 0.5), 0.0, 0.99);
            damping = std::clamp(paramOr(config, "damping", 0.5), 0.0, 0.99);
        }else{
            const double decayTime = std::clamp(
                paramOr(config, "decayTime", 1.5), 0.1, 20.0
            );
            feedback = std::clamp(
                std::pow(10.0, -3.0 * delaySeconds / decayTime) *
                    (0.6 + 0.4 * std::clamp(paramOr(config, "room", 0.6), 0.0, 1.0)),
                0.0,
                0.98
            );
            damping = std::clamp(paramOr(config, "damping", 0.5), 0.0, 0.99);
        }
        return;
    }
    if(type == "chorus" || type == "flanger"){
        const double delaySeconds = std::clamp(
            paramOr(config, "delay", type == "chorus" ? 0.016 : 0.002),
            0.0005,
            0.05
        );
        delayBase = delaySeconds * kSampleRate;
        delayDepth = std::clamp(
            paramOr(config, "depth", 0.1), 0.0, 0.05
        ) * kSampleRate;
        rate = std::clamp(paramOr(config, "rate", 1.1), 0.0, 10.0);
        feedback = std::clamp(paramOr(config, "feedback", 0.25), -0.95, 0.95);
        const std::size_t size = static_cast<std::size_t>(
            delayBase + delayDepth + 2.0
        );
        for(auto& line : delay){
            line.assign(size, 0.0);
        }
        return;
    }
    if(type == "compressor"){
        outputGain = std::clamp(paramOr(config, "makeup", 1.0), 0.01, 4.0);
        attack = 0.01;
        release = 0.1;
        return;
    }
    if(type == "distortion"){
        const double edge = std::clamp(paramOr(config, "edge", 0.5), 0.0, 1.0);
        const double gain = std::clamp(paramOr(config, "gain", 0.5), 0.01, 1.0);
        drive = 1.0 + edge * gain * 40.0;
        return;
    }
    if(type == "ringmodulator"){
        frequency = std::clamp(paramOr(config, "frequency", 440.0), 0.0, 8000.0);
        triangle = paramOr(config, "waveform", 0.0) > 0.5;
        return;
    }
    if(type == "autowah"){
        attack = std::clamp(paramOr(config, "attackTime", 0.01), 0.0, 1.0);
        release = std::clamp(paramOr(config, "releaseTime", 0.1), 0.0, 1.0);
        resonance = std::clamp(paramOr(config, "resonance", 100.0), 2.0, 1000.0);
        peakGain = paramOr(config, "peakGain", 0.0);
        bands.push_back(bandpassFilter(800.0, std::clamp(resonance / 100.0, 0.2, 10.0)));
        return;
    }
}

void EffectState::processDirectForm(
    std::vector<double>& data,
    int channel
){
    for(Biquad& band : bands){
        const std::size_t ch = static_cast<std::size_t>(channel);
        for(double& sample : data){
            const double input = sample;
            const double output = band.b0 * input + band.z1[ch];
            band.z1[ch] = band.b1 * input - band.a1 * output + band.z2[ch];
            band.z2[ch] = band.b2 * input - band.a2 * output;
            sample = output;
        }
    }
}

void EffectState::process(
    std::vector<double>& left,
    std::vector<double>& right
){
    const std::size_t frames = left.size();
    if(frames == 0 || right.size() != frames){
        return;
    }
    std::array<std::vector<double>*, 2> channels = {&left, &right};
    if(type == "gain"){
        for(std::vector<double>* channel : channels){
            for(double& sample : *channel){
                sample *= outputGain;
            }
        }
        return;
    }
    if(type == "lowpass" || type == "highpass" || type == "bandpass"){
        for(int channel = 0; channel < 2; ++channel){
            std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
            std::vector<double> dry = data;
            processDirectForm(data, channel);
            for(std::size_t index = 0; index < frames; ++index){
                data[index] = dry[index] * (1.0 - wet) +
                    data[index] * outputGain * wet;
            }
        }
        return;
    }
    if(type == "equalizer"){
        if(!fir.empty()){
            const int taps = static_cast<int>(fir.size());
            for(int channel = 0; channel < 2; ++channel){
                std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
                std::vector<double>& history = firHistory[static_cast<std::size_t>(channel)];
                int position = firPos[static_cast<std::size_t>(channel)];
                for(std::size_t index = 0; index < frames; ++index){
                    const double dry = data[index];
                    history[static_cast<std::size_t>(position)] = dry;
                    double sum = 0.0;
                    int read = position;
                    for(int tap = 0; tap < taps; ++tap){
                        sum += fir[static_cast<std::size_t>(tap)] *
                            history[static_cast<std::size_t>(read)];
                        if(--read < 0){
                            read = taps - 1;
                        }
                    }
                    position = (position + 1) % taps;
                    data[index] = dry * (1.0 - wet) + sum * wet;
                }
                firPos[static_cast<std::size_t>(channel)] = position;
            }
        }else{
            for(int channel = 0; channel < 2; ++channel){
                std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
                std::vector<double> dry = data;
                processDirectForm(data, channel);
                for(std::size_t index = 0; index < frames; ++index){
                    data[index] = dry[index] * (1.0 - wet) +
                        data[index] * wet;
                }
            }
        }
        return;
    }
    if(type == "echo" || type == "reverb"){
        for(int channel = 0; channel < 2; ++channel){
            std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
            std::vector<double>& line = delay[static_cast<std::size_t>(channel)];
            if(line.empty()){
                continue;
            }
            int position = delayPos[static_cast<std::size_t>(channel)];
            double damp = dampState[static_cast<std::size_t>(channel)];
            for(std::size_t index = 0; index < frames; ++index){
                const double dry = data[index];
                const double delayed = line[static_cast<std::size_t>(position)];
                damp = delayed * (1.0 - damping) + damp * damping;
                line[static_cast<std::size_t>(position)] =
                    dry + damp * feedback;
                position = (position + 1) % static_cast<int>(line.size());
                data[index] = dry + wet * damp;
            }
            delayPos[static_cast<std::size_t>(channel)] = position;
            dampState[static_cast<std::size_t>(channel)] = damp;
        }
        return;
    }
    if(type == "chorus" || type == "flanger"){
        for(int channel = 0; channel < 2; ++channel){
            std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
            std::vector<double>& line = delay[static_cast<std::size_t>(channel)];
            if(line.empty()){
                continue;
            }
            int position = delayPos[static_cast<std::size_t>(channel)];
            double currentPhase = phase;
            const double step = 2.0 * kPi * rate / kSampleRate;
            for(std::size_t index = 0; index < frames; ++index){
                const double dry = data[index];
                const double modulation = 0.5 + 0.5 * std::sin(currentPhase);
                const int delaySamples = std::max(
                    1,
                    static_cast<int>(delayBase + delayDepth * modulation)
                );
                const int readPosition = (position - delaySamples +
                    static_cast<int>(line.size())) % static_cast<int>(line.size());
                const double delayed = line[static_cast<std::size_t>(readPosition)];
                line[static_cast<std::size_t>(position)] = dry + delayed * feedback;
                position = (position + 1) % static_cast<int>(line.size());
                currentPhase += step;
                if(currentPhase > 2.0 * kPi){
                    currentPhase -= 2.0 * kPi;
                }
                data[index] = dry + wet * delayed;
            }
            delayPos[static_cast<std::size_t>(channel)] = position;
            if(channel == 1){
                phase = currentPhase;
            }
        }
        return;
    }
    if(type == "compressor"){
        for(int channel = 0; channel < 2; ++channel){
            std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
            double env = envelope[static_cast<std::size_t>(channel)];
            for(std::size_t index = 0; index < frames; ++index){
                const double dry = data[index];
                env += (std::fabs(dry) - env) *
                    (std::fabs(dry) > env ? attack : release);
                const double threshold = 0.25;
                double gainReduction = 1.0;
                if(env > threshold){
                    const double over = env / threshold;
                    gainReduction = std::pow(over, -0.75);
                }
                data[index] = dry * (1.0 - wet) +
                    dry * gainReduction * outputGain * wet;
            }
            envelope[static_cast<std::size_t>(channel)] = env;
        }
        return;
    }
    if(type == "distortion"){
        for(std::vector<double>* channel : channels){
            for(double& sample : *channel){
                const double dry = sample;
                const double shaped = std::tanh(dry * drive);
                sample = dry * (1.0 - wet) + shaped * wet;
            }
        }
        return;
    }
    if(type == "ringmodulator"){
        const double step = 2.0 * kPi * frequency / kSampleRate;
        for(std::size_t index = 0; index < frames; ++index){
            double carrier = 0.0;
            if(triangle){
                const double normalized = std::fmod(phase / (2.0 * kPi), 1.0);
                carrier = 4.0 * std::fabs(normalized - 0.5) - 1.0;
            }else{
                carrier = std::sin(phase);
            }
            phase += step;
            if(phase > 2.0 * kPi){
                phase -= 2.0 * kPi;
            }
            left[index] = left[index] * (1.0 - wet) +
                left[index] * carrier * wet;
            right[index] = right[index] * (1.0 - wet) +
                right[index] * carrier * wet;
        }
        return;
    }
    if(type == "autowah"){
        for(int channel = 0; channel < 2; ++channel){
            std::vector<double>& data = *channels[static_cast<std::size_t>(channel)];
            std::vector<double> dry = data;
            processDirectForm(data, channel);
            double env = envelope[static_cast<std::size_t>(channel)];
            for(std::size_t index = 0; index < frames; ++index){
                env += (std::fabs(dry[index]) - env) *
                    (std::fabs(dry[index]) > env ? attack : release);
                const double gain = 1.0 + peakGain * env;
                data[index] = dry[index] * (1.0 - wet) +
                    data[index] * gain * wet;
            }
            envelope[static_cast<std::size_t>(channel)] = env;
        }
        return;
    }
    // Unknown custom processing nodes are pass-through rather than silently
    // pretending to apply an unimplemented effect.
    (void)channels;
}

struct PathState {
    int outputChannel = 1;
    std::vector<EffectState> effects;
};

} // namespace

struct AudioGraphMixer::Impl {
    std::vector<PathState> paths;
    std::array<std::vector<double>, 2> input;
    std::array<std::vector<double>, 2> work;
    std::array<std::vector<double>, 2> output;
};

AudioGraphMixer::AudioGraphMixer() : impl_(std::make_unique<Impl>()){}

AudioGraphMixer::~AudioGraphMixer() = default;

AudioGraphMixer::AudioGraphMixer(AudioGraphMixer&&) noexcept = default;

AudioGraphMixer& AudioGraphMixer::operator=(AudioGraphMixer&&) noexcept = default;

void AudioGraphMixer::configure(const std::vector<AudioGraphPath>& paths){
    impl_->paths.clear();
    impl_->paths.reserve(paths.size());
    for(const AudioGraphPath& path : paths){
        PathState state;
        state.outputChannel = path.outputChannel;
        state.effects.reserve(path.effects.size());
        for(const AudioEffectConfig& effect : path.effects){
            EffectState processor;
            processor.configure(effect);
            state.effects.push_back(std::move(processor));
        }
        impl_->paths.push_back(std::move(state));
    }
}

bool AudioGraphMixer::empty() const{
    return impl_->paths.empty();
}

void AudioGraphMixer::process(
    std::int16_t* interleavedStereo,
    std::size_t frames
){
    if(interleavedStereo == nullptr || frames == 0){
        return;
    }
    for(std::size_t channel = 0; channel < 2; ++channel){
        impl_->input[channel].resize(frames);
        impl_->work[channel].resize(frames);
        impl_->output[channel].assign(frames, 0.0);
    }
    for(std::size_t frame = 0; frame < frames; ++frame){
        impl_->input[0][frame] = static_cast<double>(
            interleavedStereo[frame * 2]
        ) / 32768.0;
        impl_->input[1][frame] = static_cast<double>(
            interleavedStereo[frame * 2 + 1]
        ) / 32768.0;
    }
    for(PathState& path : impl_->paths){
        impl_->work[0] = impl_->input[0];
        impl_->work[1] = impl_->input[1];
        for(EffectState& effect : path.effects){
            effect.process(impl_->work[0], impl_->work[1]);
        }
        const std::size_t destination =
            path.outputChannel == 2 ? 1 : 0;
        for(std::size_t frame = 0; frame < frames; ++frame){
            impl_->output[destination][frame] +=
                impl_->work[destination][frame];
        }
    }
    for(std::size_t frame = 0; frame < frames; ++frame){
        const double left = std::clamp(impl_->output[0][frame], -1.0, 1.0);
        const double right = std::clamp(impl_->output[1][frame], -1.0, 1.0);
        interleavedStereo[frame * 2] = static_cast<std::int16_t>(
            std::lrint(left * 32767.0)
        );
        interleavedStereo[frame * 2 + 1] = static_cast<std::int16_t>(
            std::lrint(right * 32767.0)
        );
    }
}
