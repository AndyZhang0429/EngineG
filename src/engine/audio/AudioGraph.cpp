#include "AudioGraph.hpp"

#include <algorithm>
#include <functional>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t kMaximumPathsPerSource = 64;

bool hasChannelOutput(int channel){
    return channel == 1 || channel == 2;
}

} // namespace

AudioGraphRuntime buildAudioGraphRuntime(
    const AudioPipeline& pipeline,
    const AudioGraph& graph
){
    (void)pipeline;
    AudioGraphRuntime runtime;
    runtime.active = true;

    const std::size_t nodeCount = graph.nodes.size();
    std::vector<std::vector<int>> outgoing(nodeCount);
    std::unordered_set<std::string> usedOutputs;
    for(const AudioGraphLink& link : graph.links){
        if(link.from < 0 || link.to < 0 ||
           static_cast<std::size_t>(link.from) >= nodeCount ||
           static_cast<std::size_t>(link.to) >= nodeCount ||
           link.from == link.to){
            continue;
        }
        // One output port has at most one destination. Extra links (which the
        // editor validation rejects) are ignored to avoid implicit copies.
        if(!usedOutputs.insert(
               std::to_string(link.from) + ":" + link.fromPort
           ).second){
            continue;
        }
        outgoing[static_cast<std::size_t>(link.from)].push_back(link.to);
    }

    for(std::size_t sourceIndex = 0; sourceIndex < nodeCount; ++sourceIndex){
        const AudioGraphNode& source = graph.nodes[sourceIndex];
        if(source.kind != AudioGraphNodeKind::Source2D){
            continue;
        }

        std::vector<AudioGraphPath> paths;
        int channelMask = 0;
        std::vector<AudioEffectConfig> effects;
        std::vector<bool> onPath(nodeCount, false);
        onPath[sourceIndex] = true;

        std::function<void(int)> visit = [&](int current){
            if(paths.size() >= kMaximumPathsPerSource){
                return;
            }
            for(const int next : outgoing[static_cast<std::size_t>(current)]){
                if(next < 0 || static_cast<std::size_t>(next) >= nodeCount ||
                   onPath[static_cast<std::size_t>(next)]){
                    continue;
                }
                const AudioGraphNode& node =
                    graph.nodes[static_cast<std::size_t>(next)];
                onPath[static_cast<std::size_t>(next)] = true;
                if(node.kind == AudioGraphNodeKind::Output){
                    if(hasChannelOutput(node.outputChannel)){
                        AudioGraphPath path;
                        path.effects = effects;
                        path.outputChannel = node.outputChannel;
                        channelMask |= node.outputChannel == 1 ? 1 : 2;
                        paths.push_back(std::move(path));
                    }
                }else if(node.kind == AudioGraphNodeKind::Effect){
                    if(node.effect.type == "copy"){
                        visit(next);
                    }else{
                        effects.push_back(node.effect);
                        visit(next);
                        effects.pop_back();
                    }
                }else if(node.kind == AudioGraphNodeKind::Recorder){
                    visit(next);
                }
                onPath[static_cast<std::size_t>(next)] = false;
                if(paths.size() >= kMaximumPathsPerSource){
                    return;
                }
            }
        };
        visit(static_cast<int>(sourceIndex));

        if(paths.empty()){
            continue;
        }
        AudioGraphRoute route;
        route.owner = source.owner;
        route.channelMask = channelMask;
        route.paths = std::move(paths);
        runtime.routes.push_back(std::move(route));
    }
    return runtime;
}
