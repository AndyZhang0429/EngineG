#include "AudioAcoustics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_set>

namespace {

constexpr float kEpsilon = 1.0e-4f;
constexpr std::size_t kMaximumReflectionTaps = 8;
constexpr int kMaximumNeeSources = 8;

struct Vec {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

Vec toVec(const std::array<float, 3>& value){
    return {value[0], value[1], value[2]};
}

std::array<float, 3> toArray(const Vec& value){
    return {value.x, value.y, value.z};
}

Vec operator+(const Vec& a, const Vec& b){
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec operator-(const Vec& a, const Vec& b){
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec operator*(const Vec& a, float scalar){
    return {a.x * scalar, a.y * scalar, a.z * scalar};
}

float dot(const Vec& a, const Vec& b){
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec cross(const Vec& a, const Vec& b){
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

float length(const Vec& value){
    return std::sqrt(dot(value, value));
}

Vec normalize(const Vec& value){
    const float len = length(value);
    if(len <= 1.0e-8f){
        return {0.0f, 0.0f, -1.0f};
    }
    return value * (1.0f / len);
}

float clamp01(float value){
    return std::clamp(value, 0.0f, 1.0f);
}

struct Triangle {
    Vec a, b, c;
    const void* object = nullptr;
    float absorption[3] = {0.0f, 0.0f, 0.0f};
    float transmission[3] = {0.0f, 0.0f, 0.0f};
    float scattering = 0.0f;
    Vec centroid;
};

struct Aabb {
    Vec minimum = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                   std::numeric_limits<float>::max()};
    Vec maximum = {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                   std::numeric_limits<float>::lowest()};
};

void expand(Aabb& box, const Vec& point){
    box.minimum.x = std::min(box.minimum.x, point.x);
    box.minimum.y = std::min(box.minimum.y, point.y);
    box.minimum.z = std::min(box.minimum.z, point.z);
    box.maximum.x = std::max(box.maximum.x, point.x);
    box.maximum.y = std::max(box.maximum.y, point.y);
    box.maximum.z = std::max(box.maximum.z, point.z);
}

bool intersectsAabb(const Aabb& box, const Vec& origin, const Vec& inverseDirection, float maxT){
    float tMin = 0.0f;
    float tMax = maxT;
    const float originValues[3] = {origin.x, origin.y, origin.z};
    const float inverseValues[3] = {inverseDirection.x, inverseDirection.y, inverseDirection.z};
    const float minimumValues[3] = {box.minimum.x, box.minimum.y, box.minimum.z};
    const float maximumValues[3] = {box.maximum.x, box.maximum.y, box.maximum.z};
    for(int axis = 0; axis < 3; ++axis){
        const float t1 = (minimumValues[axis] - originValues[axis]) * inverseValues[axis];
        const float t2 = (maximumValues[axis] - originValues[axis]) * inverseValues[axis];
        const float nearT = std::min(t1, t2);
        const float farT = std::max(t1, t2);
        tMin = std::max(tMin, nearT);
        tMax = std::min(tMax, farT);
        if(tMax < tMin){
            return false;
        }
    }
    return true;
}

struct BvhNode {
    Aabb bounds;
    int left = -1;
    int right = -1;
    int start = 0;
    int count = 0;
};

class Bvh {
    public:
        explicit Bvh(std::vector<Triangle> triangles) : triangles_(std::move(triangles)){
            indices_.resize(triangles_.size());
            std::iota(indices_.begin(), indices_.end(), 0);
            nodes_.reserve(triangles_.size() > 1 ? triangles_.size() * 2 : 1);
            if(!indices_.empty()){
                build(0, static_cast<int>(indices_.size()));
            }
        }

        const std::vector<Triangle>& triangles() const{
            return triangles_;
        }

        bool empty() const{
            return triangles_.empty();
        }

        // Returns every triangle hit along the segment excluding ignored
        // objects, sorted by distance.
        void intersectSegment(
            const Vec& from,
            const Vec& to,
            const void* excludeA,
            const void* excludeB,
            std::vector<std::pair<float, int>>& hits
        ) const{
            hits.clear();
            if(nodes_.empty()){
                return;
            }
            const Vec direction = to - from;
            const float maxT = 1.0f;
            const Vec inverseDirection = {
                std::fabs(direction.x) > 1.0e-8f ? 1.0f / direction.x : 1.0e30f,
                std::fabs(direction.y) > 1.0e-8f ? 1.0f / direction.y : 1.0e30f,
                std::fabs(direction.z) > 1.0e-8f ? 1.0f / direction.z : 1.0e30f
            };
            std::vector<int> stack;
            stack.push_back(0);
            while(!stack.empty()){
                const int nodeIndex = stack.back();
                stack.pop_back();
                const BvhNode& node = nodes_[static_cast<std::size_t>(nodeIndex)];
                if(!intersectsAabb(node.bounds, from, inverseDirection, maxT)){
                    continue;
                }
                if(node.count > 0){
                    for(int i = 0; i < node.count; ++i){
                        const int triangleIndex = indices_[static_cast<std::size_t>(node.start + i)];
                        const Triangle& triangle = triangles_[static_cast<std::size_t>(triangleIndex)];
                        if(triangle.object == excludeA || triangle.object == excludeB){
                            continue;
                        }
                        float t = 0.0f;
                        if(intersectTriangle(triangle, from, direction, t) &&
                           t > 1.0e-5f && t < 1.0f - 1.0e-5f){
                            hits.emplace_back(t, triangleIndex);
                        }
                    }
                }else{
                    if(node.left >= 0){
                        stack.push_back(node.left);
                    }
                    if(node.right >= 0){
                        stack.push_back(node.right);
                    }
                }
            }
            std::sort(hits.begin(), hits.end(), [](const auto& left, const auto& right){
                return left.first < right.first;
            });
        }

        bool nearestHit(
            const Vec& origin,
            const Vec& direction,
            float maxDistance,
            const void* excludeA,
            const void* excludeB,
            int& triangleIndex,
            float& distance
        ) const{
            triangleIndex = -1;
            distance = maxDistance;
            if(nodes_.empty()){
                return false;
            }
            const Vec inverseDirection = {
                std::fabs(direction.x) > 1.0e-8f ? 1.0f / direction.x : 1.0e30f,
                std::fabs(direction.y) > 1.0e-8f ? 1.0f / direction.y : 1.0e30f,
                std::fabs(direction.z) > 1.0e-8f ? 1.0f / direction.z : 1.0e30f
            };
            std::vector<int> stack;
            stack.push_back(0);
            while(!stack.empty()){
                const int nodeIndex = stack.back();
                stack.pop_back();
                const BvhNode& node = nodes_[static_cast<std::size_t>(nodeIndex)];
                if(!intersectsAabb(node.bounds, origin, inverseDirection, distance)){
                    continue;
                }
                if(node.count > 0){
                    for(int i = 0; i < node.count; ++i){
                        const int triIndex = indices_[static_cast<std::size_t>(node.start + i)];
                        const Triangle& triangle = triangles_[static_cast<std::size_t>(triIndex)];
                        if(triangle.object == excludeA || triangle.object == excludeB){
                            continue;
                        }
                        float t = 0.0f;
                        if(intersectTriangle(triangle, origin, direction, t) &&
                           t > 1.0e-4f && t < distance){
                            distance = t;
                            triangleIndex = triIndex;
                        }
                    }
                }else{
                    if(node.left >= 0){
                        stack.push_back(node.left);
                    }
                    if(node.right >= 0){
                        stack.push_back(node.right);
                    }
                }
            }
            return triangleIndex >= 0;
        }

    private:
        static bool intersectTriangle(const Triangle& tri, const Vec& origin, const Vec& direction, float& t){
            const Vec edge1 = tri.b - tri.a;
            const Vec edge2 = tri.c - tri.a;
            const Vec h = cross(direction, edge2);
            const float a = dot(edge1, h);
            if(std::fabs(a) < 1.0e-8f){
                return false;
            }
            const float f = 1.0f / a;
            const Vec s = origin - tri.a;
            const float u = f * dot(s, h);
            if(u < 0.0f || u > 1.0f){
                return false;
            }
            const Vec q = cross(s, edge1);
            const float v = f * dot(direction, q);
            if(v < 0.0f || u + v > 1.0f){
                return false;
            }
            t = f * dot(edge2, q);
            return t > 0.0f;
        }

        int build(int start, int count){
            const int nodeIndex = static_cast<int>(nodes_.size());
            nodes_.push_back(BvhNode{});
            BvhNode& node = nodes_.back();
            Aabb bounds;
            Aabb centroidBounds;
            for(int i = 0; i < count; ++i){
                const Triangle& triangle = triangles_[static_cast<std::size_t>(indices_[static_cast<std::size_t>(start + i)])];
                expand(bounds, triangle.a);
                expand(bounds, triangle.b);
                expand(bounds, triangle.c);
                expand(centroidBounds, triangle.centroid);
            }
            node.bounds = bounds;
            if(count <= 4){
                node.start = start;
                node.count = count;
                return nodeIndex;
            }
            const Vec extent = centroidBounds.maximum - centroidBounds.minimum;
            int axis = 0;
            if(extent.y > extent.x && extent.y >= extent.z){
                axis = 1;
            }else if(extent.z > extent.x && extent.z > extent.y){
                axis = 2;
            }
            const int middle = count / 2;
            auto beginIt = indices_.begin() + start;
            auto middleIt = beginIt + middle;
            auto endIt = beginIt + count;
            std::nth_element(beginIt, middleIt, endIt, [&](int left, int right){
                const Triangle& a = triangles_[static_cast<std::size_t>(left)];
                const Triangle& b = triangles_[static_cast<std::size_t>(right)];
                const float leftValue = axis == 0 ? a.centroid.x : (axis == 1 ? a.centroid.y : a.centroid.z);
                const float rightValue = axis == 0 ? b.centroid.x : (axis == 1 ? b.centroid.y : b.centroid.z);
                return leftValue < rightValue;
            });
            const int left = build(start, middle);
            const int right = build(start + middle, count - middle);
            nodes_[static_cast<std::size_t>(nodeIndex)].left = left;
            nodes_[static_cast<std::size_t>(nodeIndex)].right = right;
            nodes_[static_cast<std::size_t>(nodeIndex)].count = 0;
            return nodeIndex;
        }

        std::vector<Triangle> triangles_;
        std::vector<int> indices_;
        std::vector<BvhNode> nodes_;
};

struct DirectResult {
    std::array<float, 3> transmission = {1.0f, 1.0f, 1.0f};
    bool anyHit = false;
};

DirectResult traceDirect(
    const Bvh& bvh,
    const Vec& from,
    const Vec& to,
    const void* excludeA,
    const void* excludeB
){
    DirectResult result;
    std::vector<std::pair<float, int>> hits;
    bvh.intersectSegment(from, to, excludeA, excludeB, hits);
    std::unordered_set<const void*> seenObjects;
    for(const auto& hit : hits){
        const Triangle& triangle = bvh.triangles()[static_cast<std::size_t>(hit.second)];
        if(!seenObjects.insert(triangle.object).second){
            continue;
        }
        result.anyHit = true;
        for(int band = 0; band < 3; ++band){
            result.transmission[static_cast<std::size_t>(band)] *=
                clamp01(triangle.transmission[band]);
        }
    }
    return result;
}

void fillDirectResponse(AcousticEmitterResponse& response, const DirectResult& direct){
    response.occluded = direct.anyHit;
    response.directTransmission = direct.transmission;
    const float low = direct.transmission[0];
    const float mid = direct.transmission[1];
    const float high = direct.transmission[2];
    const float average = (low + mid + high) / 3.0f;
    response.directGain = clamp01(average);
    if(!direct.anyHit){
        response.directGain = 1.0f;
        response.lowpassHf = 1.0f;
        response.cutoffHz = 20000.0f;
        return;
    }
    if(average <= 1.0e-4f){
        response.directGain = 0.0f;
        response.lowpassHf = 0.02f;
        response.cutoffHz = 400.0f;
        return;
    }
    const float ratio = clamp01(high / std::max(mid, 1.0e-4f));
    response.lowpassHf = clamp01(std::max(ratio, 0.02f));
    // The low-pass cutoff is approximated from the high/mid transmission
    // ratio. Classic EFX filters have fixed slopes, so this plus directGain
    // reproduces the audible "wall behind" effect without full band DSP.
    response.cutoffHz = 300.0f + 18300.0f * ratio * ratio;
}

std::vector<Vec> reflectionDirections(int count, std::uint64_t cycle){
    std::vector<Vec> directions;
    directions.reserve(static_cast<std::size_t>(count));
    constexpr double alpha = 0.7548776662466927;
    constexpr double beta = 0.5698402909980532;
    for(int index = 0; index < count; ++index){
        const double u = 0.5 + alpha * static_cast<double>(index + 1) +
            0.017 * static_cast<double>(cycle & 7u);
        const double v = beta * static_cast<double>(index + 1) +
            0.011 * static_cast<double>(cycle & 7u);
        const double z = 1.0 - 2.0 * (u - std::floor(u));
        const double angle = 6.283185307179586 * (v - std::floor(v));
        const double radius = std::sqrt(std::max(0.0, 1.0 - z * z));
        directions.push_back(Vec{
            static_cast<float>(radius * std::cos(angle)),
            static_cast<float>(z),
            static_cast<float>(radius * std::sin(angle))
        });
    }
    return directions;
}

Vec triangleNormal(const Triangle& triangle){
    return normalize(cross(triangle.b - triangle.a, triangle.c - triangle.a));
}

std::vector<Triangle> makeTriangles(const AudioSceneSnapshot& snapshot){
    std::vector<Triangle> triangles;
    triangles.reserve(snapshot.triangles.size());
    for(const AudioAcousticTriangle& source : snapshot.triangles){
        Triangle triangle;
        triangle.a = toVec(source.p0);
        triangle.b = toVec(source.p1);
        triangle.c = toVec(source.p2);
        triangle.object = source.object;
        for(int band = 0; band < 3; ++band){
            triangle.absorption[band] = clamp01(source.absorption[static_cast<std::size_t>(band)]);
            triangle.transmission[band] = clamp01(source.transmission[static_cast<std::size_t>(band)]);
        }
        triangle.scattering = clamp01(source.scattering);
        triangle.centroid = (triangle.a + triangle.b + triangle.c) * (1.0f / 3.0f);
        triangles.push_back(triangle);
    }
    return triangles;
}

} // namespace

std::array<float, 3> AcousticTracer::segmentTransmission(
    const AudioSceneSnapshot& snapshot,
    const std::array<float, 3>& from,
    const std::array<float, 3>& to,
    const void* excludeObjectA,
    const void* excludeObjectB,
    bool& blocked
){
    Bvh bvh(makeTriangles(snapshot));
    const DirectResult direct = traceDirect(
        bvh, toVec(from), toVec(to), excludeObjectA, excludeObjectB);
    blocked = direct.anyHit;
    return direct.transmission;
}

AcousticResponse AcousticTracer::compute(
    const AudioSceneSnapshot& snapshot,
    const std::string& quality,
    double maxDistance,
    double speedOfSound,
    double metersPerUnit,
    std::uint64_t cycle
){
    AcousticResponse response;
    response.listener = snapshot.listener;
    if(quality == "off" || !snapshot.listener.valid ||
       speedOfSound <= 0.0 || metersPerUnit <= 0.0){
        return response;
    }
    if(snapshot.triangles.empty()){
        for(const AudioSourceDesc& source : snapshot.sources){
            if(source.spatial){
                response.emitters[source.owner] = AcousticEmitterResponse{};
            }
        }
        return response;
    }

    Bvh bvh(makeTriangles(snapshot));
    if(bvh.empty()){
        for(const AudioSourceDesc& source : snapshot.sources){
            if(source.spatial){
                response.emitters[source.owner] = AcousticEmitterResponse{};
            }
        }
        return response;
    }

    const Vec listenerPosition = toVec(snapshot.listener.position);
    std::vector<const AudioSourceDesc*> spatialSources;
    for(const AudioSourceDesc& source : snapshot.sources){
        if(!source.spatial){
            continue;
        }
        spatialSources.push_back(&source);
        AcousticEmitterResponse emitter;
        if(source.occlusion && quality == "low"){
            std::vector<std::pair<float, int>> hits;
            bvh.intersectSegment(
                listenerPosition,
                toVec(source.position),
                snapshot.listener.object,
                source.object,
                hits
            );
            if(!hits.empty()){
                emitter.occluded = true;
                emitter.directTransmission = {0.0f, 0.0f, 0.0f};
                emitter.directGain = 0.0f;
                emitter.lowpassHf = 0.02f;
                emitter.cutoffHz = 400.0f;
            }
        }else if(source.occlusion){
            const DirectResult direct = traceDirect(
                bvh,
                listenerPosition,
                toVec(source.position),
                snapshot.listener.object,
                source.object
            );
            fillDirectResponse(emitter, direct);
        }
        response.emitters[source.owner] = std::move(emitter);
    }

    if(quality != "medium" && quality != "high"){
        return response;
    }

    const int rayCount = quality == "high" ? 64 : 16;
    const int maxBounces = quality == "high" ? 2 : 1;
    const double maximumDistance = std::max(0.001, maxDistance);

    // Only emitters with reflections enabled participate in NEE. The nearest
    // ones are preferred so the tracing cost does not grow without bound.
    std::vector<const AudioSourceDesc*> reflectionSources;
    for(const AudioSourceDesc* source : spatialSources){
        if(source->reflections &&
           length(toVec(source->position) - listenerPosition) <= maximumDistance){
            reflectionSources.push_back(source);
        }
    }
    std::sort(
        reflectionSources.begin(),
        reflectionSources.end(),
        [&](const AudioSourceDesc* left, const AudioSourceDesc* right){
            return length(toVec(left->position) - listenerPosition) <
                length(toVec(right->position) - listenerPosition);
        }
    );
    if(reflectionSources.size() > static_cast<std::size_t>(kMaximumNeeSources)){
        reflectionSources.resize(static_cast<std::size_t>(kMaximumNeeSources));
    }

    struct TapAccumulator {
        double delaySeconds = 0.0;
        float gain = 0.0f;
        Vec direction = {0.0f, 0.0f, 1.0f};
        Vec position = {0.0f, 0.0f, 0.0f};
    };
    std::unordered_map<const void*, std::vector<TapAccumulator>> tapCandidates;
    for(const AudioSourceDesc* source : reflectionSources){
        tapCandidates[source->owner];
    }

    std::size_t rayHits = 0;
    double totalHitDistance = 0.0;
    double sumAbsorption[3] = {0.0, 0.0, 0.0};
    double sumReflection[3] = {0.0, 0.0, 0.0};
    double sumScattering = 0.0;
    double sumTransmission[3] = {0.0, 0.0, 0.0};
    std::size_t hitSurfaceCount = 0;

    const std::vector<Vec> directions = reflectionDirections(rayCount, cycle);
    for(const Vec& initialDirection : directions){
        Vec origin = listenerPosition;
        Vec direction = normalize(initialDirection);
        Vec firstHitPoint = origin;
        double accumulatedDistance = 0.0;
        double pathReflection[3] = {1.0, 1.0, 1.0};
        for(int bounce = 0; bounce < maxBounces; ++bounce){
            int triangleIndex = -1;
            float distance = 0.0f;
            const float remaining = static_cast<float>(maximumDistance) - static_cast<float>(accumulatedDistance);
            if(remaining <= 1.0e-3f ||
               !bvh.nearestHit(
                   origin,
                   direction,
                   remaining,
                   snapshot.listener.object,
                   nullptr,
                   triangleIndex,
                   distance)){
                break;
            }
            const Triangle& triangle = bvh.triangles()[static_cast<std::size_t>(triangleIndex)];
            const Vec hitPoint = origin + direction * distance;
            if(bounce == 0){
                firstHitPoint = hitPoint;
            }
            const double pathToHit = accumulatedDistance + distance;
            Vec normal = triangleNormal(triangle);
            if(dot(normal, direction) > 0.0f){
                normal = normal * -1.0f;
            }
            for(int band = 0; band < 3; ++band){
                const float absorption = triangle.absorption[band];
                const float transmission = triangle.transmission[band];
                const float reflection = clamp01(1.0f - absorption - transmission);
                pathReflection[band] *= static_cast<double>(reflection);
                sumAbsorption[band] += absorption;
                sumReflection[band] += reflection;
                sumTransmission[band] += transmission;
            }
            sumScattering += triangle.scattering;
            hitSurfaceCount += 1;

            for(const AudioSourceDesc* source : reflectionSources){
                if(source->object == triangle.object){
                    continue;
                }
                const Vec sourcePosition = toVec(source->position);
                const Vec toSource = sourcePosition - hitPoint;
                const float hitToSource = length(toSource);
                if(hitToSource <= 1.0e-4f){
                    continue;
                }
                const Vec neeStart = hitPoint + normalize(toSource) * 1.0e-3f;
                const DirectResult nee = traceDirect(
                    bvh,
                    neeStart,
                    sourcePosition,
                    snapshot.listener.object,
                    source->object
                );
                float energy = 0.0f;
                for(int band = 0; band < 3; ++band){
                    energy += static_cast<float>(
                        pathReflection[band] * nee.transmission[band]
                    ) / 3.0f;
                }
                if(energy <= 1.0e-4f){
                    continue;
                }
                const double totalDistance = pathToHit + hitToSource;
                const double delay = totalDistance * metersPerUnit / speedOfSound;
                const float distanceGain = 1.0f / static_cast<float>(1.0 + 0.35 * totalDistance);
                const float gain = clamp01(energy * distanceGain);
                if(gain <= 1.0e-4f){
                    continue;
                }
                TapAccumulator candidate;
                candidate.delaySeconds = delay;
                candidate.gain = gain;
                candidate.direction = normalize(firstHitPoint - listenerPosition);
                candidate.position = firstHitPoint;
                tapCandidates[source->owner].push_back(candidate);
            }

            rayHits += 1;
            totalHitDistance += pathToHit;
            accumulatedDistance = pathToHit;
            const Vec reflected = normalize(direction - normal * (2.0f * dot(direction, normal)));
            origin = hitPoint - normal * 1.0e-3f + reflected * 1.0e-3f;
            direction = reflected;
        }
    }

    // Cluster candidates into 10 ms delay buckets, keeping the strongest tap
    // per bucket, then retain the eight loudest taps per emitter.
    for(auto& entry : tapCandidates){
        std::vector<TapAccumulator>& candidates = entry.second;
        std::sort(candidates.begin(), candidates.end(), [](const TapAccumulator& left, const TapAccumulator& right){
            return left.gain > right.gain;
        });
        std::vector<TapAccumulator> selected;
        std::vector<long long> buckets;
        for(const TapAccumulator& candidate : candidates){
            const long long bucket = static_cast<long long>(std::llround(candidate.delaySeconds / 0.010));
            if(std::find(buckets.begin(), buckets.end(), bucket) != buckets.end()){
                continue;
            }
            buckets.push_back(bucket);
            selected.push_back(candidate);
            if(selected.size() >= kMaximumReflectionTaps){
                break;
            }
        }
        std::sort(selected.begin(), selected.end(), [](const TapAccumulator& left, const TapAccumulator& right){
            return left.delaySeconds < right.delaySeconds;
        });
        AcousticEmitterResponse& emitter = response.emitters[entry.first];
        emitter.taps.clear();
        for(const TapAccumulator& candidate : selected){
            AcousticTap tap;
            tap.delaySeconds = candidate.delaySeconds;
            tap.gain = candidate.gain;
            tap.direction = toArray(candidate.direction);
            tap.position = toArray(candidate.position);
            emitter.taps.push_back(tap);
        }
    }

    if(rayHits > 0 && hitSurfaceCount > 0){
        AcousticTailResponse& tail = response.tail;
        tail.valid = true;
        const double invHits = 1.0 / static_cast<double>(hitSurfaceCount);
        const double meanAbsorption =
            (sumAbsorption[0] + sumAbsorption[1] + sumAbsorption[2]) * invHits / 3.0;
        const double meanReflection =
            (sumReflection[0] + sumReflection[1] + sumReflection[2]) * invHits / 3.0;
        const double meanHitDistance = totalHitDistance / static_cast<double>(rayHits);
        const double hitRate = static_cast<double>(rayHits) / static_cast<double>(rayCount);
        const double sabine = 0.04025 * std::max(meanHitDistance, 0.1) *
            metersPerUnit / std::max(meanAbsorption, 0.02);
        tail.decaySeconds = static_cast<float>(std::clamp(sabine, 0.2, 10.0));
        tail.gain = clamp01(static_cast<float>(hitRate * meanReflection * 0.6));
        const double midReflection = std::max(sumReflection[1] * invHits, 0.05);
        const double highReflection = sumReflection[2] * invHits;
        tail.hfGain = clamp01(static_cast<float>(highReflection / midReflection));
        tail.damping = clamp01(1.0f - tail.hfGain);
        tail.diffusion = clamp01(
            static_cast<float>(0.5 + 0.5 * sumScattering * invHits)
        );
    }
    return response;
}
