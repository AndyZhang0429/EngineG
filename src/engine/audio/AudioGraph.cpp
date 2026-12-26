#include "AudioGraph.hpp"

#include <functional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t kMaximumPathsPerSource = 64;

bool hasChannelOutput(int channel){
    return channel == 1 || channel == 2;
}

int sourceChannelForPort(const std::string& port){
    if(port == "outL"){
        return 1;
    }
    if(port == "outR"){
        return 2;
    }
    return 0;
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
    struct OutEdge {
        int to = -1;
        std::string fromPort;
    };
    std::vector<std::vector<OutEdge>> outgoing(nodeCount);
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
        outgoing[static_cast<std::size_t>(link.from)].push_back(
            OutEdge{link.to, link.fromPort}
        );
    }

    for(std::size_t sourceIndex = 0; sourceIndex < nodeCount; ++sourceIndex){
        const AudioGraphNode& source = graph.nodes[sourceIndex];
        if(source.kind != AudioGraphNodeKind::Source2D){
            continue;
        }

        std::vector<AudioGraphPath> paths;
        int channelMask = 0;

        for(const OutEdge& sourceEdge :
            outgoing[static_cast<std::size_t>(sourceIndex)]){
            // A Source2D node has two mono outputs. Mono clips are decoded to
            // two identical channels, so both ports are valid.
            const int sourceChannel = sourceChannelForPort(sourceEdge.fromPort);
            if(sourceChannel == 0){
                continue;
            }
            const int firstNode = sourceEdge.to;
            if(firstNode < 0 || static_cast<std::size_t>(firstNode) >= nodeCount){
                continue;
            }

            std::vector<AudioEffectConfig> effects;
            std::vector<bool> onPath(nodeCount, false);
            onPath[sourceIndex] = true;

            std::function<void(int)> enterNode = [&](int nodeIndex){
                if(paths.size() >= kMaximumPathsPerSource){
                    return;
                }
                const AudioGraphNode& node =
                    graph.nodes[static_cast<std::size_t>(nodeIndex)];
                if(node.kind == AudioGraphNodeKind::Output){
                    if(hasChannelOutput(node.outputChannel)){
                        AudioGraphPath path;
                        path.sourceChannel = sourceChannel;
                        path.effects = effects;
                        path.outputChannel = node.outputChannel;
                        channelMask |= node.outputChannel == 1 ? 1 : 2;
                        paths.push_back(std::move(path));
                    }
                    return;
                }
                if(node.kind == AudioGraphNodeKind::Effect){
                    const bool transparent =
                        node.effect.type == "copy" || node.effect.type == "mix";
                    if(!transparent){
                        effects.push_back(node.effect);
                    }
                    for(const OutEdge& edge :
                        outgoing[static_cast<std::size_t>(nodeIndex)]){
                        const int next = edge.to;
                        if(next < 0 || static_cast<std::size_t>(next) >= nodeCount ||
                           onPath[static_cast<std::size_t>(next)]){
                            continue;
                        }
                        onPath[static_cast<std::size_t>(next)] = true;
                        enterNode(next);
                        onPath[static_cast<std::size_t>(next)] = false;
                        if(paths.size() >= kMaximumPathsPerSource){
                            break;
                        }
                    }
                    if(!transparent){
                        effects.pop_back();
                    }
                    return;
                }
                if(node.kind == AudioGraphNodeKind::Recorder){
                    for(const OutEdge& edge :
                        outgoing[static_cast<std::size_t>(nodeIndex)]){
                        const int next = edge.to;
                        if(next < 0 || static_cast<std::size_t>(next) >= nodeCount ||
                           onPath[static_cast<std::size_t>(next)]){
                            continue;
                        }
                        onPath[static_cast<std::size_t>(next)] = true;
                        enterNode(next);
                        onPath[static_cast<std::size_t>(next)] = false;
                        if(paths.size() >= kMaximumPathsPerSource){
                            break;
                        }
                    }
                }
                // Source and Empty Audio nodes have no input and therefore
                // cannot be reached as intermediate nodes.
            };

            onPath[static_cast<std::size_t>(firstNode)] = true;
            enterNode(firstNode);
            onPath[static_cast<std::size_t>(firstNode)] = false;
        }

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
