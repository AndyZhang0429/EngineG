#include <engine/objects/properties/ParticleSystem2DProp.hpp>
#include <engine/objects/properties/ParticleSystemProp.hpp>

#include <cmath>
#include <cstdio>

namespace {

int failureCount = 0;

void check(bool condition, const char* expression, int line){
    if(!condition){
        std::fprintf(stderr, "particle_tests:%d: check failed: %s\n", line, expression);
        ++failureCount;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

bool near(double left, double right, double tolerance = 1.0e-9){
    return std::fabs(left - right) <= tolerance;
}

void testEmissionCapAndLifetime(){
    ParticleSystemProp particles;
    particles.maxParticles = 4;
    particles.burstCount = 10;
    particles.emissionRate = 0.0;
    particles.duration = 0.05;
    particles.loop = false;
    particles.lifetime = {0.2, 0.2};

    particles.step(1.0 / 60.0);
    CHECK(particles.activeCount() == 4);
    CHECK(particles.emitting());

    // The cycle ends, so no new burst is emitted, but live particles remain.
    for(int step = 0; step < 3; ++step){
        particles.step(1.0 / 60.0);
    }
    CHECK(!particles.emitting());
    CHECK(particles.activeCount() == 4);
    for(int step = 0; step < 10; ++step){
        particles.step(1.0 / 60.0);
    }
    CHECK(particles.activeCount() == 0);

    // play() starts a fresh cycle and emits the configured burst again.
    particles.play();
    particles.step(1.0 / 60.0);
    CHECK(particles.activeCount() == 4);
    CHECK(particles.emitting());
}

void testDeterminism(){
    ParticleSystemProp first;
    first.maxParticles = 64;
    first.burstCount = 16;
    first.emissionRate = 0.0;
    first.duration = 100.0;
    first.lifetime = {1.0, 1.0};
    first.seed = 17;
    first.shape = ParticleSystemProp::Shape::Sphere;
    first.shapeSize = {0.5, 0.5, 0.5};

    ParticleSystemProp second = first;
    for(int step = 0; step < 30; ++step){
        first.step(1.0 / 60.0);
        second.step(1.0 / 60.0);
    }
    CHECK(first.activeCount() == second.activeCount());
    CHECK(first.activeCount() == 16);
    for(std::size_t index = 0; index < first.particles().size(); ++index){
        const Particle3D& left = first.particles()[index];
        const Particle3D& right = second.particles()[index];
        CHECK(near(left.position.x, right.position.x));
        CHECK(near(left.position.y, right.position.y));
        CHECK(near(left.position.z, right.position.z));
        CHECK(near(left.velocity.x, right.velocity.x));
        CHECK(near(left.size, right.size));
    }
}

void testAutoplayAndControls(){
    ParticleSystemProp particles;
    particles.autoplay = false;
    particles.burstCount = 2;
    particles.emissionRate = 0.0;
    particles.duration = 100.0;
    particles.step(0.5);
    CHECK(particles.activeCount() == 0);
    CHECK(!particles.emitting());

    particles.play();
    particles.step(1.0 / 60.0);
    CHECK(particles.activeCount() == 2);
    particles.stop();
    particles.step(0.5);
    CHECK(!particles.emitting());
    CHECK(particles.activeCount() == 2);

    particles.restart();
    CHECK(particles.emitting());
    particles.step(1.0 / 60.0);
    CHECK(particles.activeCount() == 2);

    particles.emit(1000);
    CHECK(particles.activeCount() <= particles.maxParticles);
}

void testLocalAndWorldSpace(){
    ParticleSystemProp local;
    local.autoplay = false;
    local.burstCount = 1;
    local.emissionRate = 0.0;
    local.startSpeed = {0.0, 0.0};
    local.gravity = {0.0, -1.0, 0.0};
    local.simulateInWorldSpace = false;
    local.step(1.0 / 60.0, {10.0, 20.0, 30.0});
    local.emit(1);
    CHECK(local.activeCount() == 1);
    CHECK(near(local.particles()[0].position.y, 0.0));

    ParticleSystemProp world;
    world.autoplay = false;
    world.burstCount = 1;
    world.emissionRate = 0.0;
    world.startSpeed = {0.0, 0.0};
    world.simulateInWorldSpace = true;
    world.step(1.0 / 60.0, {10.0, 20.0, 30.0});
    world.emit(1);
    CHECK(world.activeCount() == 1);
    if(!world.particles().empty()){
        const Particle3D& particle = world.particles()[0];
        CHECK(near(particle.position.x, 10.0, 0.2));
        CHECK(near(particle.position.y, 20.0, 0.2));
        CHECK(near(particle.position.z, 30.0, 0.2));
    }
}

void testParticleSystem2D(){
    ParticleSystem2DProp particles;
    particles.autoplay = false;
    particles.burstCount = 3;
    particles.emissionRate = 0.0;
    particles.duration = 10.0;
    particles.lifetime = {0.5, 0.5};
    particles.startSpeed = {0.0, 0.0};
    particles.shape = ParticleSystem2DProp::Shape::Circle;
    particles.shapeSize = {0.1, 0.0};
    particles.seed = 3;
    particles.step(1.0 / 60.0, {0.5, 0.25, 1.0});
    CHECK(particles.activeCount() == 0);
    particles.emit(3);
    CHECK(particles.activeCount() == 3);
    for(const Particle2D& particle : particles.particles()){
        const double dx = particle.position.x - 0.5;
        const double dy = particle.position.y - 0.25;
        CHECK(std::sqrt(dx * dx + dy * dy) <= 0.1 + 1.0e-9);
        CHECK(particle.size > 0.0);
    }
    for(int step = 0; step < 40; ++step){
        particles.step(1.0 / 60.0);
    }
    CHECK(particles.activeCount() == 0);
}

} // namespace

int main(){
    testEmissionCapAndLifetime();
    testDeterminism();
    testAutoplayAndControls();
    testLocalAndWorldSpace();
    testParticleSystem2D();

    if(failureCount != 0){
        std::fprintf(stderr, "particle_tests: %d check(s) failed\n", failureCount);
        return 1;
    }
    std::printf("particle_tests: all checks passed\n");
    return 0;
}
