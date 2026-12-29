#include "ParticleSystem2DProp.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

double clamp01(double value){
    return std::min(1.0, std::max(0.0, value));
}

double randomRange(
    double minimum,
    double maximum,
    double unit
){
    return minimum + (maximum - minimum) * unit;
}

} // namespace

std::uint32_t ParticleSystem2DProp::Rng::nextUint32(){
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z = z ^ (z >> 31);
    return static_cast<std::uint32_t>(z >> 32);
}

double ParticleSystem2DProp::Rng::nextUnit(){
    return static_cast<double>(nextUint32()) / 4294967296.0;
}

double ParticleSystem2DProp::Rng::range(double minimum, double maximum){
    return minimum + (maximum - minimum) * nextUnit();
}

void ParticleSystem2DProp::ensureStarted(){
    if(started_){
        return;
    }
    started_ = true;
    rng_.state = static_cast<std::uint64_t>(static_cast<std::uint32_t>(seed));
    emitting_ = autoplay;
    if(emitting_){
        beginCycle();
    }
}

void ParticleSystem2DProp::beginCycle(){
    cycleTime_ = 0.0;
    emitAccumulator_ = 0.0;
    burstPending_ = true;
}

void ParticleSystem2DProp::play(){
    ensureStarted();
    if(!emitting_){
        emitting_ = true;
        beginCycle();
    }
}

void ParticleSystem2DProp::stop(){
    ensureStarted();
    emitting_ = false;
    beginCyclePending_ = false;
    burstPending_ = false;
    cycleTime_ = 0.0;
    emitAccumulator_ = 0.0;
}

void ParticleSystem2DProp::restart(){
    ensureStarted();
    rng_.state = static_cast<std::uint64_t>(static_cast<std::uint32_t>(seed));
    particles_.clear();
    stepAccumulator_ = 0.0;
    emitting_ = true;
    beginCycle();
}

void ParticleSystem2DProp::emit(int count){
    ensureStarted();
    if(count > 0){
        spawn(count);
    }
}

void ParticleSystem2DProp::spawn(int count){
    if(count <= 0){
        return;
    }
    const int cap = std::clamp(maxParticles, 1, 16384);
    const int available = std::max(0, cap - static_cast<int>(particles_.size()));
    count = std::min(count, available);
    if(count <= 0){
        return;
    }

    for(int index = 0; index < count; ++index){
        Vec2 offset{0.0, 0.0};
        if(shape == Shape::Circle){
            const double radius = std::max(0.0, shapeSize.x);
            const double angle = rng_.nextUnit() * 6.283185307179586;
            const double distance = radius * std::sqrt(rng_.nextUnit());
            offset = {
                distance * std::cos(angle),
                distance * std::sin(angle)
            };
        }else if(shape == Shape::Rect){
            offset = {
                rng_.range(-0.5, 0.5) * shapeSize.x,
                rng_.range(-0.5, 0.5) * shapeSize.y
            };
        }

        const double speed = randomRange(
            std::min(startSpeed.x, startSpeed.y),
            std::max(startSpeed.x, startSpeed.y),
            rng_.nextUnit()
        );
        const double angle = rng_.nextUnit() * 6.283185307179586;
        Vec2 velocity{
            speed * std::cos(angle),
            speed * std::sin(angle)
        };
        if(simulateInWorldSpace){
            offset.x += lastPosition_.x;
            offset.y += lastPosition_.y;
        }

        Particle2D particle;
        particle.position = offset;
        particle.velocity = velocity;
        particle.lifetime = std::max(
            1.0e-6,
            randomRange(
                std::min(lifetime.x, lifetime.y),
                std::max(lifetime.x, lifetime.y),
                rng_.nextUnit()
            )
        );
        particle.size = std::max(
            1.0e-6,
            randomRange(
                std::min(startSize.x, startSize.y),
                std::max(startSize.x, startSize.y),
                rng_.nextUnit()
            )
        );
        particle.color = startColor;
        particles_.push_back(particle);
    }
}

void ParticleSystem2DProp::simulateStep(double deltaSeconds){
    if(!(deltaSeconds > 0.0)){
        return;
    }

    if(beginCyclePending_){
        beginCyclePending_ = false;
        beginCycle();
    }

    const double cycleDuration = duration > 0.0 ? duration : 1.0;

    if(emitting_){
        if(burstPending_){
            spawn(std::max(0, burstCount));
            burstPending_ = false;
        }
        if(emissionRate > 0.0){
            emitAccumulator_ += emissionRate * deltaSeconds;
            const double whole = std::floor(emitAccumulator_);
            if(whole >= 1.0){
                emitAccumulator_ -= whole;
                int count = static_cast<int>(
                    std::min(whole, static_cast<double>(std::numeric_limits<int>::max()))
                );
                spawn(count);
            }
        }
        cycleTime_ += deltaSeconds;
        if(cycleTime_ + 1.0e-12 >= cycleDuration){
            if(loop){
                cycleTime_ = std::fmod(cycleTime_, cycleDuration);
                beginCycle();
            }else{
                emitting_ = false;
                burstPending_ = false;
                cycleTime_ = 0.0;
                emitAccumulator_ = 0.0;
            }
        }
    }

    for(Particle2D& particle : particles_){
        particle.age += deltaSeconds;
        particle.velocity.x += gravity.x * deltaSeconds;
        particle.velocity.y += gravity.y * deltaSeconds;
        particle.position.x += particle.velocity.x * deltaSeconds;
        particle.position.y += particle.velocity.y * deltaSeconds;
        const double life = clamp01(particle.age / particle.lifetime);
        particle.color = {
            startColor.x + (endColor.x - startColor.x) * life,
            startColor.y + (endColor.y - startColor.y) * life,
            startColor.z + (endColor.z - startColor.z) * life,
            startColor.w + (endColor.w - startColor.w) * life
        };
    }
    particles_.erase(
        std::remove_if(
            particles_.begin(),
            particles_.end(),
            [](const Particle2D& particle){
                return particle.age >= particle.lifetime;
            }
        ),
        particles_.end()
    );
}

void ParticleSystem2DProp::step(
    double deltaSeconds,
    const Vec3& ownerPosition
){
    lastPosition_ = ownerPosition;
    ensureStarted();
    if(!(deltaSeconds > 0.0)){
        return;
    }

    constexpr double fixedStep = 1.0 / 60.0;
    stepAccumulator_ += deltaSeconds;
    int iterations = 0;
    while(stepAccumulator_ + 1.0e-12 >= fixedStep && iterations < 240){
        simulateStep(fixedStep);
        stepAccumulator_ -= fixedStep;
        ++iterations;
    }
    if(iterations >= 240){
        stepAccumulator_ = 0.0;
    }
}
