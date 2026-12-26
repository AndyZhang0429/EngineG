#include <engine/EngineProperties.hpp>
#include <engine/audio/AudioAcoustics.hpp>
#include <engine/audio/AudioGraph.hpp>
#include <engine/audio/AudioPipeline.hpp>
#include <engine/audio/AudioSystem.hpp>
#include <engine/objects/properties/AcousticProp.hpp>
#include <engine/objects/properties/AudioEmitterProp.hpp>
#include <engine/objects/properties/AudioSource2DProp.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {

int failureCount = 0;

void check(bool condition, const char* expression, int line){
    if(!condition){
        std::fprintf(stderr, "audio_tests:%d: check failed: %s\n", line, expression);
        ++failureCount;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

bool approx(double left, double right, double epsilon){
    return std::fabs(left - right) <= epsilon;
}

void writeLe16(std::ofstream& stream, std::uint16_t value){
    const unsigned char bytes[2] = {
        static_cast<unsigned char>(value & 0xFF),
        static_cast<unsigned char>((value >> 8) & 0xFF)
    };
    stream.write(reinterpret_cast<const char*>(bytes), 2);
}

void writeLe32(std::ofstream& stream, std::uint32_t value){
    const unsigned char bytes[4] = {
        static_cast<unsigned char>(value & 0xFF),
        static_cast<unsigned char>((value >> 8) & 0xFF),
        static_cast<unsigned char>((value >> 16) & 0xFF),
        static_cast<unsigned char>((value >> 24) & 0xFF)
    };
    stream.write(reinterpret_cast<const char*>(bytes), 4);
}

void writeToneWav(
    const fs::path& path,
    double seconds,
    double frequency,
    int sampleRate = 48000
){
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    const std::uint32_t frames = static_cast<std::uint32_t>(seconds * sampleRate);
    const std::uint32_t dataBytes = frames * 2u * 2u;
    const std::uint32_t riffSize = 36u + dataBytes;

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write("RIFF", 4);
    writeLe32(stream, riffSize);
    stream.write("WAVEfmt ", 8);
    writeLe32(stream, 16); // PCM fmt chunk size
    writeLe16(stream, 1);  // PCM format
    writeLe16(stream, 2);  // stereo
    writeLe32(stream, static_cast<std::uint32_t>(sampleRate));
    writeLe32(stream, static_cast<std::uint32_t>(sampleRate * 4));
    writeLe16(stream, 4);  // block align
    writeLe16(stream, 16); // bits per sample
    stream.write("data", 4);
    writeLe32(stream, dataBytes);
    constexpr double pi = 3.14159265358979323846;
    for(std::uint32_t frame = 0; frame < frames; ++frame){
        const double phase = 2.0 * pi * frequency * frame / sampleRate;
        const std::int16_t sample = static_cast<std::int16_t>(
            std::sin(phase) * 0.25 * 32767.0
        );
        writeLe16(stream, static_cast<std::uint16_t>(sample));
        writeLe16(stream, static_cast<std::uint16_t>(sample));
    }
}

template <typename Predicate>
bool waitFor(Predicate predicate, int timeoutMs = 2500){
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    while(Clock::now() < deadline){
        if(predicate()){
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return predicate();
}

AudioAcousticTriangle triangle(
    const void* object,
    std::array<float, 3> a,
    std::array<float, 3> b,
    std::array<float, 3> c,
    float absorption,
    float transmission
){
    AudioAcousticTriangle result;
    result.object = object;
    result.p0 = a;
    result.p1 = b;
    result.p2 = c;
    result.absorption = {absorption, absorption, absorption};
    result.transmission = {transmission, transmission, transmission};
    return result;
}

void addWall(
    AudioSceneSnapshot& snapshot,
    const void* object,
    float absorption,
    float transmission
){
    // 10x10 wall in the z = -5 plane, facing the listener at the origin.
    const std::array<float, 3> a = {-5.0f, -5.0f, -5.0f};
    const std::array<float, 3> b = {5.0f, -5.0f, -5.0f};
    const std::array<float, 3> c = {5.0f, 5.0f, -5.0f};
    const std::array<float, 3> d = {-5.0f, 5.0f, -5.0f};
    snapshot.triangles.push_back(triangle(object, a, b, c, absorption, transmission));
    snapshot.triangles.push_back(triangle(object, a, c, d, absorption, transmission));
}

void addCubeRoom(AudioSceneSnapshot& snapshot, const void* object){
    const float h = 5.0f;
    const std::array<float, 3> corners[8] = {
        {-h, -h, -h}, {h, -h, -h}, {h, h, -h}, {-h, h, -h},
        {-h, -h, h}, {h, -h, h}, {h, h, h}, {-h, h, h}
    };
    const int faces[12][3] = {
        {0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6},
        {0, 4, 5}, {0, 5, 1}, {3, 2, 6}, {3, 6, 7},
        {0, 3, 7}, {0, 7, 4}, {1, 5, 6}, {1, 6, 2}
    };
    for(const auto& face : faces){
        snapshot.triangles.push_back(triangle(
            object,
            corners[face[0]],
            corners[face[1]],
            corners[face[2]],
            0.15f,
            0.0f
        ));
    }
}

AudioSourceDesc listenerSourceForEmitter(const AudioEmitterProp* emitter){
    AudioSourceDesc desc;
    desc.owner = emitter;
    desc.object = emitter;
    desc.spatial = true;
    desc.clip = emitter->clip;
    desc.autoplay = emitter->autoplay;
    desc.loop = emitter->loop;
    desc.volume = emitter->volume;
    desc.pitch = emitter->pitch;
    desc.occlusion = emitter->occlusion;
    desc.reflections = emitter->reflections;
    desc.minDistance = emitter->minDistance;
    desc.maxDistance = emitter->maxDistance;
    desc.rolloff = emitter->rolloff;
    desc.attenuationModel = static_cast<int>(emitter->attenuationModel);
    return desc;
}

void testPipelineParsing(){
    const AudioPipeline builtin = AudioPipeline::builtinDefault();
    CHECK(validateAudioPipeline(builtin).empty());
    AudioGraph emptyGraph;
    const AudioGraphRuntime emptyRuntime = buildAudioGraphRuntime(
        builtin, emptyGraph
    );
    CHECK(emptyRuntime.routes.empty());
    CHECK(emptyRuntime.buses.empty());

    const std::string sample = R"({
  "format": "engineg.audiopipeline",
  "version": 1,
  "sampleRate": 48000,
  "maxVoices": 64,
  "acoustics": { "quality": "medium", "maxDistance": 100.0 },
  "doppler": { "enabled": true, "speedOfSound": 343.0, "metersPerUnit": 1.0, "maxShift": 0.5 }
})";
    std::vector<AudioPipelineDiagnostic> diagnostics;
    AudioPipeline pipeline;
    CHECK(parseAudioPipeline(sample, pipeline, diagnostics, "Audio/pipeline.json"));
    CHECK(pipeline.maxVoices == 64);
    CHECK(pipeline.acoustics.quality == "medium");

    const std::string serialized = serializeAudioPipeline(pipeline);
    CHECK(serialized.find("\"buses\"") == std::string::npos);
    AudioPipeline roundTrip;
    CHECK(parseAudioPipeline(serialized, roundTrip, diagnostics, "roundtrip.json"));
    CHECK(roundTrip.maxVoices == 64);
    CHECK(roundTrip.acoustics.quality == "medium");

    AudioPipeline legacy;
    CHECK(parseAudioPipeline(
        R"({
  "format": "engineg.audiopipeline", "version": 1,
  "buses": [ { "name": "A" } ]
})",
        legacy,
        diagnostics
    ));
    bool legacyWarning = false;
    for(const AudioPipelineDiagnostic& diagnostic : diagnostics){
        if(diagnostic.severity == AudioDiagnosticSeverity::Warning &&
           diagnostic.message.find("legacy audio buses") != std::string::npos){
            legacyWarning = true;
        }
    }
    CHECK(legacyWarning);
    AudioPipeline invalid;
    CHECK(!parseAudioPipeline(
        R"({ "format": "engineg.audiopipeline", "version": 1, "bogus": true })",
        invalid,
        diagnostics
    ));
    CHECK(!parseAudioPipeline("{ not json", invalid, diagnostics));
}

void testAcousticTracer(){
    AudioSceneSnapshot base;
    base.listener.valid = true;
    base.listener.object = reinterpret_cast<const void*>(1);
    base.listener.position = {0.0f, 0.0f, 0.0f};

    AudioEmitterProp emitter;
    emitter.clip = "Clips/tone.wav";
    emitter.occlusion = true;
    emitter.reflections = true;
    AudioSourceDesc source = listenerSourceForEmitter(&emitter);
    source.position = {0.0f, 0.0f, -10.0f};
    source.forward = {0.0f, 0.0f, -1.0f};
    base.sources.push_back(source);

    AcousticTracer tracer;
    AcousticResponse open = tracer.compute(base, "medium", 100.0, 343.0, 1.0, 0);
    CHECK(open.emitters.count(&emitter) == 1);
    CHECK(approx(open.emitters[&emitter].directGain, 1.0, 1.0e-5));
    CHECK(!open.emitters[&emitter].occluded);
    CHECK(!open.tail.valid);

    AudioSceneSnapshot blocked = base;
    addWall(blocked, reinterpret_cast<const void*>(2), 0.1f, 0.0f);
    AcousticResponse blockedResponse =
        tracer.compute(blocked, "medium", 100.0, 343.0, 1.0, 0);
    CHECK(blockedResponse.emitters.at(&emitter).occluded);
    CHECK(blockedResponse.emitters.at(&emitter).directGain < 1.0e-5f);
    CHECK(blockedResponse.emitters.at(&emitter).lowpassHf < 0.1f);
    bool segmentBlocked = false;
    const auto glassBlocked = AcousticTracer::segmentTransmission(
        blocked,
        {0.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, -10.0f},
        base.listener.object,
        &emitter,
        segmentBlocked
    );
    CHECK(segmentBlocked);
    CHECK(glassBlocked[0] < 1.0e-6f);
    const AcousticResponse lowResponse =
        tracer.compute(blocked, "low", 100.0, 343.0, 1.0, 0);
    CHECK(lowResponse.emitters.at(&emitter).directGain < 1.0e-5f);
    const AcousticResponse offResponse =
        tracer.compute(blocked, "off", 100.0, 343.0, 1.0, 0);
    CHECK(offResponse.emitters.empty());

    AudioSceneSnapshot glass = base;
    addWall(glass, reinterpret_cast<const void*>(3), 0.05f, 0.6f);
    AcousticResponse glassResponse =
        tracer.compute(glass, "medium", 100.0, 343.0, 1.0, 0);
    const AcousticEmitterResponse& glassEmitter = glassResponse.emitters.at(&emitter);
    CHECK(glassEmitter.occluded);
    CHECK(approx(glassEmitter.directGain, 0.6, 0.02));
    CHECK(glassEmitter.lowpassHf > 0.95f);
    CHECK(approx(glassEmitter.directTransmission[0], 0.6, 1.0e-5));

    // A listener and emitter inside a closed cube: direct sound is clear and
    // listener rays produce early reflection taps plus a reverb tail estimate.
    AudioSceneSnapshot room;
    room.listener.valid = true;
    room.listener.object = reinterpret_cast<const void*>(10);
    room.listener.position = {0.0f, 0.0f, 0.0f};
    AudioSourceDesc roomSource = listenerSourceForEmitter(&emitter);
    roomSource.object = reinterpret_cast<const void*>(11);
    roomSource.position = {1.0f, 0.0f, 0.0f};
    roomSource.occlusion = true;
    roomSource.reflections = true;
    room.sources.push_back(roomSource);
    addCubeRoom(room, reinterpret_cast<const void*>(12));
    AcousticResponse roomResponse =
        tracer.compute(room, "high", 100.0, 343.0, 1.0, 4);
    CHECK(roomResponse.emitters.count(&emitter) == 1);
    CHECK(!roomResponse.emitters.at(&emitter).occluded);
    CHECK(approx(roomResponse.emitters.at(&emitter).directGain, 1.0, 1.0e-5));
    CHECK(!roomResponse.emitters.at(&emitter).taps.empty());
    CHECK(roomResponse.emitters.at(&emitter).taps.size() <= 8);
    for(const AcousticTap& tap : roomResponse.emitters.at(&emitter).taps){
        CHECK(tap.delaySeconds > 0.0);
        CHECK(tap.gain > 0.0f);
    }
    CHECK(roomResponse.tail.valid);
    CHECK(roomResponse.tail.gain > 0.0f);
    CHECK(roomResponse.tail.decaySeconds >= 0.2f &&
          roomResponse.tail.decaySeconds <= 10.0f);
    CHECK(roomResponse.tail.hfGain > 0.0f && roomResponse.tail.hfGain <= 1.0f);
}

void testAudioSystem(){
    const fs::path root = fs::temp_directory_path() /
        ("engineg_audio_tests_" + std::to_string(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                Clock::now().time_since_epoch()).count()));
    std::error_code fsError;
    fs::remove_all(root, fsError);
    fs::create_directories(root / "Assets" / "Audio" / "Clips", fsError);
    writeToneWav(root / "Assets" / "Audio" / "Clips" / "short.wav", 0.35, 330.0);
    writeToneWav(root / "Assets" / "Audio" / "Clips" / "loop.wav", 0.30, 440.0);
    AudioPipeline authoredPipeline = AudioPipeline::builtinDefault();
    authoredPipeline.maxVoices = 3;

    AudioSystem audio;
    EngineAudioProperties properties;
    properties.masterVolume = 0.8f;
    properties.muted = false;
    // Use OpenAL Soft's null backend so the test never depends on speakers.
    const bool started = audio.start(
        properties, root / "Assets", "Null", &authoredPipeline
    );
    if(!started){
        std::fprintf(stderr, "audio_tests: audio device unavailable: %s\n",
                     audio.startupWarning().c_str());
    }
    CHECK(started);
    CHECK(audio.available());
    if(!started){
        fs::remove_all(root, fsError);
        return;
    }
    CHECK(audio.startupWarning().empty());
    CHECK(audio.pipeline().maxVoices == 3);
    CHECK(approx(audio.masterVolume(), 0.8, 1.0e-6));
    CHECK(!audio.muted());
    audio.setMasterVolume(0.5f);
    CHECK(approx(audio.masterVolume(), 0.5, 1.0e-6));
    audio.setMasterVolume(2.0f);
    CHECK(approx(audio.masterVolume(), 1.0, 1.0e-6));
    audio.setMuted(true);
    CHECK(audio.muted());
    audio.setMuted(false);
    CHECK(audio.acousticsQuality() == "medium");
    audio.setAcousticsQuality("low");
    CHECK(audio.acousticsQuality() == "low");
    audio.setAcousticsQuality("bogus");
    CHECK(audio.acousticsQuality() == "low");
    audio.setAcousticsQuality("medium");

    AudioSource2DProp source2d;
    source2d.clip = "Clips/short.wav";
    source2d.autoplay = true;
    source2d.loop = false;
    source2d.volume = 0.8f;
    source2d.pan = 0.2f;

    AudioEmitterProp emitter;
    emitter.clip = "Clips/loop.wav";
    emitter.autoplay = false;
    emitter.loop = true;
    emitter.volume = 0.9f;
    emitter.occlusion = false;
    emitter.reflections = false;
    emitter.maxDistance = 50.0f;

    AudioSceneSnapshot scene;
    scene.epoch = 1;
    scene.listener.valid = true;
    scene.listener.object = reinterpret_cast<const void*>(77);
    scene.listener.position = {0.0f, 0.0f, 0.0f};
    scene.listener.forward = {0.0f, 0.0f, -1.0f};
    scene.listener.up = {0.0f, 1.0f, 0.0f};

    AudioSourceDesc spatialDesc = listenerSourceForEmitter(&emitter);
    spatialDesc.object = reinterpret_cast<const void*>(88);
    spatialDesc.position = {0.0f, 0.0f, -2.0f};
    spatialDesc.forward = {0.0f, 0.0f, -1.0f};
    scene.sources.push_back(spatialDesc);

    AudioSourceDesc flatDesc;
    flatDesc.owner = &source2d;
    flatDesc.object = reinterpret_cast<const void*>(99);
    flatDesc.spatial = false;
    flatDesc.clip = source2d.clip;
    flatDesc.autoplay = true;
    flatDesc.loop = false;
    flatDesc.volume = source2d.volume;
    flatDesc.pan = source2d.pan;
    scene.sources.push_back(flatDesc);

    CHECK(audio.updateScene(scene, 1.0 / 60.0));
    CHECK(waitFor([&]{
        return source2d.playing() && source2d.duration() > 0.3;
    }));
    CHECK(!emitter.playing());
    CHECK(source2d.playing());
    CHECK(!source2d.paused());
    CHECK(!source2d.finished());
    CHECK(approx(source2d.duration(), 0.35, 0.02));
    const double firstTime = source2d.time();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(source2d.time() > firstTime);
    CHECK(approx(source2d.time(), firstTime + 0.06, 0.08));

    CHECK(waitFor([&]{
        return source2d.finished();
    }, 3000));
    CHECK(!source2d.playing());
    CHECK(!source2d.paused());
    CHECK(approx(source2d.time(), source2d.duration(), 0.03));

    // Replay after finish, pause/resume, seek and stop.
    source2d.play();
    CHECK(waitFor([&]{
        return source2d.playing() && !source2d.finished();
    }));
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    source2d.pause();
    CHECK(waitFor([&]{
        return source2d.paused() && !source2d.playing();
    }));
    const double pausedTime = source2d.time();
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(approx(source2d.time(), pausedTime, 0.03));
    source2d.play();
    CHECK(waitFor([&]{
        return source2d.playing() && !source2d.paused();
    }));
    source2d.seek(0.15);
    CHECK(waitFor([&]{
        return approx(source2d.time(), 0.15, 0.06);
    }));
    source2d.stop();
    CHECK(waitFor([&]{
        return !source2d.playing() && !source2d.paused();
    }));
    CHECK(approx(source2d.time(), 0.0, 0.02));

    // 3D emitter with autoplay disabled, looping and bus sends.
    emitter.play();
    CHECK(waitFor([&]{
        return emitter.playing() && emitter.duration() > 0.25;
    }));
    CHECK(approx(emitter.duration(), 0.30, 0.02));
    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    CHECK(emitter.playing());
    CHECK(!emitter.finished());
    CHECK(emitter.time() >= 0.0 && emitter.time() < emitter.duration() + 0.02);
    AudioSystemStats stats = audio.stats();
    CHECK(stats.available);
    CHECK(stats.configuredMaxVoices == 3);
    CHECK(stats.sources == 2);
    CHECK(stats.playingVoices == 1); // only the emitter is playing now

    // 2D audio keeps working without a recorder/listener, while 3D is muted.
    AudioSceneSnapshot noListener = scene;
    noListener.epoch = 2;
    noListener.listener.valid = false;
    audio.updateScene(noListener, 1.0 / 60.0);
    source2d.play();
    CHECK(waitFor([&]{
        return source2d.playing();
    }));
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(source2d.playing());
    emitter.stop();
    source2d.stop();

    // setClip switches clips at the next audio block and resets the transport.
    source2d.setClip("Clips/loop.wav");
    CHECK(waitFor([&]{
        return source2d.playing() && !source2d.finished() &&
            approx(source2d.duration(), 0.30, 0.02);
    }));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(source2d.time() < 0.2);

    audio.setPaused(true);
    CHECK(audio.isPaused());
    CHECK(waitFor([&]{
        return source2d.paused() && !source2d.playing();
    }));
    audio.setPaused(false);
    CHECK(!audio.isPaused());
    CHECK(waitFor([&]{
        return source2d.playing() && !source2d.paused();
    }));

    // Project audio graph routing: source node -> processing node -> both
    // channel outputs. This recompiles the EFX routes while a voice is live.
    {
        AudioGraph graph;
        AudioGraphNode sourceNode;
        sourceNode.kind = AudioGraphNodeKind::Source2D;
        sourceNode.owner = &source2d;
        graph.nodes.push_back(sourceNode);
        AudioGraphNode effectNode;
        effectNode.kind = AudioGraphNodeKind::Effect;
        effectNode.effect.type = "echo";
        effectNode.effect.params["delay"] = 0.05;
        effectNode.effect.params["feedback"] = 0.3;
        effectNode.effect.params["wet"] = 0.4;
        graph.nodes.push_back(effectNode);
        AudioGraphNode leftNode;
        leftNode.kind = AudioGraphNodeKind::Output;
        leftNode.outputChannel = 1;
        graph.nodes.push_back(leftNode);
        AudioGraphNode rightNode;
        rightNode.kind = AudioGraphNodeKind::Output;
        rightNode.outputChannel = 2;
        graph.nodes.push_back(rightNode);
        graph.links.push_back(AudioGraphLink{0, 1, "outL", "in"});
        graph.links.push_back(AudioGraphLink{1, 2});
        graph.links.push_back(AudioGraphLink{1, 3});
        audio.setAudioGraph(graph);
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        CHECK(source2d.playing());
        const AudioSystemStats statsWhileGraph = audio.stats();
        CHECK(statsWhileGraph.available);
        CHECK(statsWhileGraph.sources == 2);
        audio.setAudioGraph(AudioGraph{});
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(source2d.playing());
    }

    audio.stop();
    CHECK(!audio.available());
    CHECK(!audio.updateScene(scene, 1.0 / 60.0));
    fs::remove_all(root, fsError);
}

void testAudioReflectionVoices(){
    const fs::path root = fs::temp_directory_path() /
        ("engineg_audio_reflection_tests_" + std::to_string(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                Clock::now().time_since_epoch()).count()));
    std::error_code fsError;
    fs::remove_all(root, fsError);
    fs::create_directories(root / "Assets" / "Audio" / "Clips", fsError);
    writeToneWav(root / "Assets" / "Audio" / "Clips" / "room.wav", 0.5, 220.0);
    AudioPipeline authoredPipeline = AudioPipeline::builtinDefault();
    authoredPipeline.maxVoices = 8;
    authoredPipeline.acoustics.quality = "high";
    authoredPipeline.acoustics.maxDistance = 50.0;

    AudioSystem audio;
    EngineAudioProperties properties;
    properties.masterVolume = 0.8f;
    const bool started = audio.start(
        properties, root / "Assets", "Null", &authoredPipeline
    );
    CHECK(started);
    if(!started){
        fs::remove_all(root, fsError);
        return;
    }

    AudioEmitterProp emitter;
    emitter.clip = "Clips/room.wav";
    emitter.autoplay = true;
    emitter.loop = true;
    emitter.volume = 1.0f;
    emitter.occlusion = false;
    emitter.reflections = true;
    emitter.maxDistance = 50.0f;
    emitter.minDistance = 1.0f;

    AudioSceneSnapshot scene;
    scene.epoch = 1;
    scene.listener.valid = true;
    scene.listener.object = reinterpret_cast<const void*>(1);
    scene.listener.position = {0.0f, 0.0f, 0.0f};
    scene.listener.forward = {0.0f, 0.0f, -1.0f};
    scene.listener.up = {0.0f, 1.0f, 0.0f};
    AudioSourceDesc desc = listenerSourceForEmitter(&emitter);
    desc.object = reinterpret_cast<const void*>(2);
    desc.position = {1.0f, 0.0f, 0.0f};
    desc.forward = {0.0f, 0.0f, -1.0f};
    desc.occlusion = false;
    desc.reflections = true;
    scene.sources.push_back(desc);
    addCubeRoom(scene, reinterpret_cast<const void*>(3));

    CHECK(audio.updateScene(scene, 1.0 / 60.0));
    CHECK(waitFor([&]{
        return emitter.playing() && audio.stats().reflectionVoices > 0;
    }, 4000));
    const AudioSystemStats stats = audio.stats();
    CHECK(stats.reflectionVoices > 0);
    CHECK(stats.reflectionVoices <= 8);
    CHECK(stats.acousticCycles > 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(emitter.playing());
    CHECK(audio.stats().reflectionVoices > 0);

    emitter.pause();
    CHECK(waitFor([&]{
        return emitter.paused() && !emitter.playing();
    }));
    emitter.play();
    CHECK(waitFor([&]{
        return emitter.playing() && !emitter.paused();
    }));
    emitter.stop();
    CHECK(waitFor([&]{
        return !emitter.playing() && !emitter.paused();
    }));

    audio.stop();
    fs::remove_all(root, fsError);
}

void testAudioGraphRuntime(){
    const AudioPipeline pipeline = AudioPipeline::builtinDefault();
    int emitterOwner = 0;
    int sourceOwner = 0;
    int recorderOwner = 0;
    AudioGraph graph;
    AudioGraphNode emitterNode;
    emitterNode.kind = AudioGraphNodeKind::Emitter;
    emitterNode.owner = &emitterOwner;
    graph.nodes.push_back(emitterNode);

    AudioGraphNode sourceNode;
    sourceNode.kind = AudioGraphNodeKind::Source2D;
    sourceNode.owner = &sourceOwner;
    graph.nodes.push_back(sourceNode);

    AudioGraphNode effectNode;
    effectNode.kind = AudioGraphNodeKind::Effect;
    effectNode.effect.type = "echo";
    effectNode.effect.params["delay"] = 0.05;
    graph.nodes.push_back(effectNode);

    AudioGraphNode recorderNode;
    recorderNode.kind = AudioGraphNodeKind::Recorder;
    recorderNode.owner = &recorderOwner;
    graph.nodes.push_back(recorderNode);

    for(int channel : {1, 2}){
        AudioGraphNode outputNode;
        outputNode.kind = AudioGraphNodeKind::Output;
        outputNode.outputChannel = channel;
        graph.nodes.push_back(outputNode);
    }

    graph.links.push_back(AudioGraphLink{0, 2});
    graph.links.push_back(AudioGraphLink{2, 3});
    graph.links.push_back(AudioGraphLink{3, 4});
    graph.links.push_back(AudioGraphLink{3, 5});
    graph.links.push_back(AudioGraphLink{1, 4, "outL", "in"});

    const AudioGraphRuntime runtime = buildAudioGraphRuntime(pipeline, graph);
    CHECK(runtime.active);
    // 3D emitters are intentionally not part of the audio graph; only the
    // 2D source route is compiled here.
    CHECK(runtime.routes.size() == 1);
    CHECK(runtime.buses.empty());
    bool emitterRoute = false;
    bool sourceRoute = false;
    for(const AudioGraphRoute& route : runtime.routes){
        if(route.owner == &emitterOwner){
            emitterRoute = route.channelMask == 3 && !route.paths.empty();
        }
        if(route.owner == &sourceOwner){
            sourceRoute = route.channelMask == 1 && !route.paths.empty();
        }
    }
    CHECK(!emitterRoute);
    CHECK(sourceRoute);

    // A 2D source exposes Left/Right mono outputs; each output port starts
    // its own mono path. Mono clips are decoded to two equal channels.
    AudioGraph stereoGraph;
    AudioGraphNode stereoSource;
    stereoSource.kind = AudioGraphNodeKind::Source2D;
    stereoSource.owner = &sourceOwner;
    stereoGraph.nodes.push_back(stereoSource);
    AudioGraphNode stereoLeft;
    stereoLeft.kind = AudioGraphNodeKind::Output;
    stereoLeft.outputChannel = 1;
    stereoGraph.nodes.push_back(stereoLeft);
    AudioGraphNode stereoRight;
    stereoRight.kind = AudioGraphNodeKind::Output;
    stereoRight.outputChannel = 2;
    stereoGraph.nodes.push_back(stereoRight);
    stereoGraph.links.push_back(
        AudioGraphLink{0, 1, "outL", "in"}
    );
    stereoGraph.links.push_back(
        AudioGraphLink{0, 2, "outR", "in"}
    );
    const AudioGraphRuntime stereoRuntime = buildAudioGraphRuntime(
        pipeline, stereoGraph
    );
    CHECK(stereoRuntime.routes.size() == 1);
    if(!stereoRuntime.routes.empty()){
        const AudioGraphRoute& route = stereoRuntime.routes[0];
        CHECK(route.paths.size() == 2);
        bool leftFromLeft = false;
        bool rightFromRight = false;
        for(const AudioGraphPath& path : route.paths){
            if(path.sourceChannel == 1 && path.outputChannel == 1){
                leftFromLeft = true;
            }
            if(path.sourceChannel == 2 && path.outputChannel == 2){
                rightFromRight = true;
            }
        }
        CHECK(leftFromLeft);
        CHECK(rightFromRight);
    }

    AudioGraph inactive;
    AudioGraphNode noLinkSource;
    noLinkSource.kind = AudioGraphNodeKind::Emitter;
    noLinkSource.owner = &emitterOwner;
    inactive.nodes.push_back(noLinkSource);
    AudioGraphNode noLinkOutput;
    noLinkOutput.kind = AudioGraphNodeKind::Output;
    noLinkOutput.outputChannel = 1;
    inactive.nodes.push_back(noLinkOutput);
    const AudioGraphRuntime inactiveRuntime = buildAudioGraphRuntime(
        pipeline, inactive
    );
    CHECK(inactiveRuntime.active);
    CHECK(inactiveRuntime.routes.empty());
    CHECK(inactiveRuntime.buses.empty());

    AudioGraph noOutput = graph;
    noOutput.links.clear();
    noOutput.links.push_back(AudioGraphLink{0, 2});
    noOutput.links.push_back(AudioGraphLink{1, 2, "outL", "in"});
    const AudioGraphRuntime mutedRuntime = buildAudioGraphRuntime(
        pipeline, noOutput
    );
    CHECK(mutedRuntime.active);
    CHECK(mutedRuntime.routes.empty());

    // A Copy node is pass-through routing with two separately connected
    // outputs; both channel destinations remain reachable.
    AudioGraph copied;
    AudioGraphNode copySource;
    copySource.kind = AudioGraphNodeKind::Source2D;
    copySource.owner = &sourceOwner;
    copied.nodes.push_back(copySource);
    AudioGraphNode copyNode;
    copyNode.kind = AudioGraphNodeKind::Effect;
    copyNode.effect.type = "copy";
    copied.nodes.push_back(copyNode);
    AudioGraphNode copyLeft;
    copyLeft.kind = AudioGraphNodeKind::Output;
    copyLeft.outputChannel = 1;
    copied.nodes.push_back(copyLeft);
    AudioGraphNode copyRight;
    copyRight.kind = AudioGraphNodeKind::Output;
    copyRight.outputChannel = 2;
    copied.nodes.push_back(copyRight);
    copied.links.push_back(AudioGraphLink{0, 1, "outL", "in"});
    copied.links.push_back(AudioGraphLink{1, 2, "out1", "in"});
    copied.links.push_back(AudioGraphLink{1, 3, "out2", "in"});
    const AudioGraphRuntime copyRuntime = buildAudioGraphRuntime(
        pipeline, copied
    );
    CHECK(copyRuntime.routes.size() == 1);
    if(!copyRuntime.routes.empty()){
        CHECK(copyRuntime.routes[0].owner == &sourceOwner);
        CHECK(copyRuntime.routes[0].channelMask == 3);
    }
    // A duplicated link on the same output port is ignored rather than copied.
    copied.links.push_back(AudioGraphLink{1, 2, "out1", "in"});
    const AudioGraphRuntime copyFanoutRuntime = buildAudioGraphRuntime(
        pipeline, copied
    );
    CHECK(copyFanoutRuntime.routes.size() == 1);
    if(!copyFanoutRuntime.routes.empty()){
        CHECK(copyFanoutRuntime.routes[0].channelMask == 3);
    }

    // A single-point EQ curve is compiled as a broadband graph gain.
    AudioGraph gainGraph;
    AudioGraphNode gainSource;
    gainSource.kind = AudioGraphNodeKind::Source2D;
    gainSource.owner = &sourceOwner;
    gainGraph.nodes.push_back(gainSource);
    AudioGraphNode gainNode;
    gainNode.kind = AudioGraphNodeKind::Effect;
    gainNode.effect.type = "gain";
    gainNode.effect.params["gain"] = 0.5;
    gainGraph.nodes.push_back(gainNode);
    AudioGraphNode gainOutput;
    gainOutput.kind = AudioGraphNodeKind::Output;
    gainOutput.outputChannel = 1;
    gainGraph.nodes.push_back(gainOutput);
    gainGraph.links.push_back(AudioGraphLink{0, 1, "outL", "in"});
    gainGraph.links.push_back(AudioGraphLink{1, 2, "out", "in"});
    const AudioGraphRuntime gainRuntime = buildAudioGraphRuntime(
        pipeline, gainGraph
    );
    CHECK(gainRuntime.routes.size() == 1);
    CHECK(gainRuntime.routes.size() == 1);
    if(!gainRuntime.routes.empty()){
        const AudioGraphRoute& route = gainRuntime.routes[0];
        CHECK(route.paths.size() == 1);
        if(!route.paths.empty()){
            CHECK(route.paths[0].outputChannel == 1);
            CHECK(route.paths[0].effects.size() == 1);
            if(route.paths[0].effects.size() == 1){
                CHECK(route.paths[0].effects[0].type == "gain");
                CHECK(approx(
                    route.paths[0].effects[0].params.at("gain"),
                    0.5,
                    1.0e-9
                ));
            }
        }
    }
}

} // namespace

int main(){
    testPipelineParsing();
    testAcousticTracer();
    testAudioSystem();
    testAudioReflectionVoices();
    testAudioGraphRuntime();
    if(failureCount != 0){
        std::fprintf(stderr, "audio_tests: %d check(s) failed\n", failureCount);
        return 1;
    }
    std::printf("audio_tests: all checks passed\n");
    return 0;
}
