#ifndef OBJECT_PROPERTIES_PARTICLESYSTEMPROP_HPP
#define OBJECT_PROPERTIES_PARTICLESYSTEMPROP_HPP

#include "../Utils.hpp"

#include <cstdint>
#include <string>
#include <vector>

// A live 3D particle. Position and velocity are in world units when
// simulateInWorldSpace is true and in the owning object's local space
// otherwise. color already includes the startColor -> endColor fade.
struct Particle3D {
    Vec3 position = {0.0, 0.0, 0.0};
    Vec3 velocity = {0.0, 0.0, 0.0};
    double age = 0.0;
    double lifetime = 1.0;
    double size = 0.05;
    Vec4 color = {1.0, 1.0, 1.0, 1.0};
};

// CPU-simulated 3D particle emitter. Authored fields configure emission;
// runtime state is intentionally not written back to project data. Simulation
// advances in fixed 1/60 second steps so the same seed and update sequence
// produce the same particles.
class ParticleSystemProp {
    public:
        enum class Shape {
            Point,
            Sphere,
            Box
        };

        enum class BlendMode {
            Alpha,
            Additive
        };

        // Authored fields.
        std::string texture;                 // Relative to Assets/Images; empty = white quad.
        int maxParticles = 256;              // [1, 16384].
        double duration = 1.0;               // One emission cycle, seconds.
        bool loop = true;
        bool autoplay = true;
        double emissionRate = 20.0;          // Particles per second.
        int burstCount = 0;                  // Emitted at the start of each cycle.
        Vec2 lifetime = {0.5, 1.0};
        Vec2 startSpeed = {0.5, 1.5};
        Vec2 startSize = {0.05, 0.1};
        Vec4 startColor = {1.0, 1.0, 1.0, 1.0};
        Vec4 endColor = {1.0, 1.0, 1.0, 0.0};
        Vec3 gravity = {0.0, 0.0, 0.0};
        Shape shape = Shape::Point;
        Vec3 shapeSize = {0.0, 0.0, 0.0};
        bool simulateInWorldSpace = true;
        BlendMode blendMode = BlendMode::Alpha;
        int seed = 0;

        // Runtime state and controls.
        int activeCount() const{
            return static_cast<int>(particles_.size());
        }

        bool emitting() const{
            return emitting_;
        }

        void play();
        void stop();
        void restart();
        void emit(int count);

        // Engine-facing simulation entry point. Rotation is a quaternion
        // [x, y, z, w]; it is only applied when simulateInWorldSpace is true.
        void step(
            double deltaSeconds,
            const Vec3& ownerPosition = {0.0, 0.0, 0.0},
            const Vec4& ownerRotation = {0.0, 0.0, 0.0, 1.0},
            const Vec3& ownerScale = {1.0, 1.0, 1.0}
        );

        const std::vector<Particle3D>& particles() const{
            return particles_;
        }

    private:
        struct Rng {
            std::uint64_t state = 0x9e3779b97f4a7c15ULL;

            std::uint32_t nextUint32();
            double nextUnit();
            double range(double minimum, double maximum);
        };

        void ensureStarted();
        void beginCycle();
        void spawn(int count);
        void simulateStep(double deltaSeconds);

        std::vector<Particle3D> particles_;
        Rng rng_;
        bool started_ = false;
        bool emitting_ = false;
        bool beginCyclePending_ = false;
        bool burstPending_ = false;
        double cycleTime_ = 0.0;
        double emitAccumulator_ = 0.0;
        double stepAccumulator_ = 0.0;
        Vec3 lastPosition_ = {0.0, 0.0, 0.0};
        Vec4 lastRotation_ = {0.0, 0.0, 0.0, 1.0};
        Vec3 lastScale_ = {1.0, 1.0, 1.0};
};

#endif
