#ifndef EDITOR_PANELS_AUDIOPIPELINEUI_HPP
#define EDITOR_PANELS_AUDIOPIPELINEUI_HPP

#include <engine/audio/AudioPipeline.hpp>

#include "editor/project/ProjectData.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace editor {

inline const std::vector<std::string>& audioEffectTypeNames(){
    static const std::vector<std::string> names = {
        "lowpass", "highpass", "bandpass",
        "reverb", "echo", "chorus", "flanger", "compressor",
        "equalizer", "distortion", "ringmodulator", "autowah"
    };
    return names;
}

// Processing node types available in the audio graph. "copy" is a routing
// node with one input and two outputs; the rest map to OpenAL EFX effects.
inline const std::vector<std::string>& audioGraphToolTypeNames(){
    static const std::vector<std::string> names = []{
        std::vector<std::string> result;
        result.push_back("copy");
        result.push_back("mix");
        const std::vector<std::string>& effects = audioEffectTypeNames();
        result.insert(result.end(), effects.begin(), effects.end());
        return result;
    }();
    return names;
}

inline const std::vector<std::string>& audioGraphFixedInputTypeNames(){
    static const std::vector<std::string> names = {"empty"};
    return names;
}

inline std::map<std::string, double> defaultEffectParams(const std::string& type){
    if(type == "mix"){
        return {};
    }
<<<<<<< HEAD
    if(type == "empty"){
        return {};
    }
=======
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
    if(type == "lowpass"){
        return {{"gain", 1.0}, {"gainHF", 1.0}};
    }
    if(type == "highpass"){
        return {{"gain", 1.0}, {"gainLF", 1.0}};
    }
    if(type == "bandpass"){
        return {{"gain", 1.0}, {"gainLF", 1.0}, {"gainHF", 1.0}};
    }
    if(type == "reverb"){
        return {{"room", 0.6}, {"damping", 0.5}, {"decayTime", 1.5}, {"wet", 1.0}};
    }
    if(type == "echo"){
        return {{"delay", 0.1}, {"lrDelay", 0.1}, {"damping", 0.5},
                {"feedback", 0.5}, {"spread", -1.0}, {"wet", 0.5}};
    }
    if(type == "chorus"){
        return {{"rate", 1.1}, {"depth", 0.1}, {"feedback", 0.25},
                {"delay", 0.016}, {"wet", 0.5}};
    }
    if(type == "flanger"){
        return {{"rate", 0.27}, {"depth", 1.0}, {"feedback", 0.0},
                {"delay", 0.002}, {"wet", 0.5}};
    }
    if(type == "compressor"){
        return {{"enabled", 1.0}, {"makeup", 1.0}, {"wet", 1.0}};
    }
    if(type == "equalizer"){
        return {
            {"lowGain", 1.0},
            {"lowCutoff", 200.0},
            {"mid1Gain", 1.0},
            {"mid1Center", 500.0},
            {"mid1Width", 1.0},
            {"mid2Gain", 1.0},
            {"mid2Center", 3000.0},
            {"mid2Width", 1.0},
            {"highGain", 1.0},
            {"highCutoff", 6000.0},
            {"wet", 1.0}
        };
    }
    if(type == "distortion"){
        return {{"edge", 0.2}, {"gain", 0.05}, {"wet", 0.5}};
    }
    if(type == "ringmodulator"){
        return {{"frequency", 440.0}, {"highpassCutoff", 800.0},
                {"waveform", 0.0}, {"wet", 0.5}};
    }
    if(type == "autowah"){
        return {{"attackTime", 0.06}, {"releaseTime", 0.6},
                {"resonance", 1000.0}, {"peakGain", 1.0}, {"wet", 0.5}};
    }
    return {};
}

inline double audioEqParam(
    const AudioEffectConfig& effect,
    const char* name,
    double fallback
){
    const auto it = effect.params.find(name);
    return it == effect.params.end() ? fallback : it->second;
}

// Visualization model for the OpenAL EFX equalizer: low shelf, two bell bands
// and high shelf. The runtime still uses the exact EFX parameters; this is the
// editor curve used for display and control-point editing.
inline double audioEqGainDb(
    const AudioEffectConfig& effect,
    double frequency
){
    const double f = std::clamp(frequency, 20.0, 20000.0);
    const auto gainDb = [](double gain){
        return 20.0 * std::log10(std::max(gain, 1.0e-6));
    };
    const double lowGain = gainDb(audioEqParam(effect, "lowGain", 1.0));
    const double lowCutoff = std::clamp(
        audioEqParam(effect, "lowCutoff", 200.0), 50.0, 800.0
    );
    const double mid1Gain = gainDb(audioEqParam(effect, "mid1Gain", 1.0));
    const double mid1Center = std::clamp(
        audioEqParam(effect, "mid1Center", 500.0), 100.0, 8000.0
    );
    const double mid1Width = std::clamp(
        audioEqParam(effect, "mid1Width", 1.0), 0.01, 1.0
    );
    const double mid2Gain = gainDb(audioEqParam(effect, "mid2Gain", 1.0));
    const double mid2Center = std::clamp(
        audioEqParam(effect, "mid2Center", 3000.0), 100.0, 8000.0
    );
    const double mid2Width = std::clamp(
        audioEqParam(effect, "mid2Width", 1.0), 0.01, 1.0
    );
    const double highGain = gainDb(audioEqParam(effect, "highGain", 1.0));
    const double highCutoff = std::clamp(
        audioEqParam(effect, "highCutoff", 6000.0), 4000.0, 16000.0
    );
    const double logFrequency = std::log10(f);
    const double lowWeight = 0.5 * (
        1.0 - std::tanh((logFrequency - std::log10(lowCutoff)) * 3.0)
    );
    const double highWeight = 0.5 * (
        1.0 + std::tanh((logFrequency - std::log10(highCutoff)) * 3.0)
    );
    const double mid1Sigma = 0.30 + 1.25 * mid1Width;
    const double mid2Sigma = 0.30 + 1.25 * mid2Width;
    const double mid1 = mid1Gain * std::exp(
        -0.5 * std::pow(std::log2(f / mid1Center) / mid1Sigma, 2.0)
    );
    const double mid2 = mid2Gain * std::exp(
        -0.5 * std::pow(std::log2(f / mid2Center) / mid2Sigma, 2.0)
    );
    return lowGain * lowWeight + mid1 + mid2 + highGain * highWeight;
}

// Smooth (monotone cubic Hermite) interpolation through an Audacity-style
// control-point EQ curve. Frequencies are interpolated in log10 space.
inline double audioEqCurveGainDb(
    const std::vector<AudioEqPointData>& points,
    double frequency
){
    if(points.empty()){
        return 0.0;
    }
    if(points.size() == 1){
        return points.front().gainDb;
    }
    const double logFrequency = std::log10(
        std::clamp(frequency, 20.0, 20000.0)
    );
    std::vector<double> xs(points.size());
    std::vector<double> ys(points.size());
    for(std::size_t index = 0; index < points.size(); ++index){
        xs[index] = std::log10(
            std::clamp(points[index].frequency, 20.0, 20000.0)
        );
        ys[index] = points[index].gainDb;
        if(index > 0 && xs[index] <= xs[index - 1]){
            xs[index] = xs[index - 1] + 1.0e-6;
        }
    }
    if(logFrequency <= xs.front()){
        return ys.front();
    }
    if(logFrequency >= xs.back()){
        return ys.back();
    }
    const std::size_t count = points.size();
    std::vector<double> slopes(count - 1, 0.0);
    for(std::size_t index = 0; index + 1 < count; ++index){
        const double h = xs[index + 1] - xs[index];
        slopes[index] = h > 1.0e-9 ? (ys[index + 1] - ys[index]) / h : 0.0;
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
    while(segment + 1 < count &&
          logFrequency > xs[segment + 1]){
        ++segment;
    }
    const double h = std::max(xs[segment + 1] - xs[segment], 1.0e-9);
    const double t = std::clamp(
        (logFrequency - xs[segment]) / h, 0.0, 1.0
    );
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    const double h10 = t3 - 2.0 * t2 + t;
    const double h01 = -2.0 * t3 + 3.0 * t2;
    const double h11 = t3 - t2;
    return h00 * ys[segment] +
        h10 * h * tangents[segment] +
        h01 * ys[segment + 1] +
        h11 * h * tangents[segment + 1];
}

// OpenAL EFX equalizer has four bands, so playback fits the freeform curve to
// low shelf, two bells and high shelf. The editor keeps the full curve.
inline void audioEqCurveApply(AudioToolData& tool){
    if(tool.eqCurve.empty()){
        return;
    }
    auto& effect = tool.effect;
    if(tool.eqCurve.size() == 1){
        // A single control point is a broadband gain. Codegen turns it into a
        // graph gain node, so keep the OpenAL equalizer itself flat.
        effect.params["lowCutoff"] = 200.0;
        effect.params["lowGain"] = 1.0;
        effect.params["mid1Center"] = 500.0;
        effect.params["mid1Gain"] = 1.0;
        effect.params["mid1Width"] = 1.0;
        effect.params["mid2Center"] = 3000.0;
        effect.params["mid2Gain"] = 1.0;
        effect.params["mid2Width"] = 1.0;
        effect.params["highCutoff"] = 6000.0;
        effect.params["highGain"] = 1.0;
        effect.params["wet"] = 1.0;
        return;
    }
    const auto gainLinear = [](double gainDb){
        return std::clamp(
            std::pow(10.0, gainDb / 20.0), 0.126, 7.943
        );
    };
    const double lowCutoff = 200.0;
    const double highCutoff = 6000.0;
    const double lowGain = gainLinear(
        audioEqCurveGainDb(tool.eqCurve, 100.0)
    );
    const double highGain = gainLinear(
        audioEqCurveGainDb(tool.eqCurve, 12000.0)
    );
    effect.params["lowCutoff"] = lowCutoff;
    effect.params["lowGain"] = lowGain;
    effect.params["highCutoff"] = highCutoff;
    effect.params["highGain"] = highGain;
    effect.params["wet"] = 1.0;
    effect.params["mid1Width"] = 0.6;
    effect.params["mid2Width"] = 0.6;
    effect.params["mid1Gain"] = 1.0;
    effect.params["mid2Gain"] = 1.0;

    const auto peakResidual = [&](double minimumFrequency,
                                  double maximumFrequency,
                                  double& frequencyOut,
                                  double& gainDbOut){
        constexpr int kSteps = 48;
        double bestMagnitude = -1.0;
        frequencyOut = std::sqrt(minimumFrequency * maximumFrequency);
        gainDbOut = 0.0;
        for(int step = 0; step <= kSteps; ++step){
            const double t =
                static_cast<double>(step) / static_cast<double>(kSteps);
            const double frequency = minimumFrequency *
                std::pow(maximumFrequency / minimumFrequency, t);
            const double residual =
                audioEqCurveGainDb(tool.eqCurve, frequency) -
                audioEqGainDb(tool.effect, frequency);
            if(std::fabs(residual) > bestMagnitude){
                bestMagnitude = std::fabs(residual);
                frequencyOut = frequency;
                gainDbOut = residual;
            }
        }
    };
    double mid1Center = 500.0;
    double mid1GainDb = 0.0;
    double mid2Center = 3000.0;
    double mid2GainDb = 0.0;
    peakResidual(250.0, 1500.0, mid1Center, mid1GainDb);
    peakResidual(1500.0, 7500.0, mid2Center, mid2GainDb);
    effect.params["mid1Center"] = std::clamp(mid1Center, 100.0, 8000.0);
    effect.params["mid2Center"] = std::clamp(mid2Center, 100.0, 8000.0);
    effect.params["mid1Gain"] = gainLinear(mid1GainDb);
    effect.params["mid2Gain"] = gainLinear(mid2GainDb);
}

} // namespace editor

#endif
