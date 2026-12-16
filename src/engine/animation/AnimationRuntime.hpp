#ifndef ENGINE_ANIMATION_RUNTIME_HPP
#define ENGINE_ANIMATION_RUNTIME_HPP

#include "../objects/properties/AnimatorProp.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class BasicObject;
class Mesh;
struct Skeleton;

// Engine-owned runtime for AnimatorProp. It resolves clips lazily against the
// mesh's current revision, advances playback, and keeps the latest skinning
// palette for rendering.
class AnimationRuntime {
    public:
        // Advances one object if it carries an AnimatorProp.
        void stepObject(BasicObject* object, double deltaSeconds);

        // Advances one animator against a specific mesh. Exposed for tests and
        // for the engine traversal.
        void step(AnimatorProp& animator, const Mesh* mesh, double deltaSeconds);

        // Render-time lookup. Returns null unless the stored palette was built
        // for the same mesh and revision.
        const std::vector<glm::mat4>* findPalette(
            const AnimatorProp* animator,
            const Mesh* mesh,
            uint64_t revision
        ) const;

        // Rest pose palette (bind local TRS, no clip).
        static std::vector<glm::mat4> restPalette(const Skeleton& skeleton);

        // Forgets all per-animator runtime state. Used when the editor swaps
        // preview objects and invalidates their cached owner pointers.
        void clear(){
            states_.clear();
            warnedNoMesh_.clear();
        }

    private:
        struct State {
            const AnimatorProp* animator = nullptr;
            const Mesh* mesh = nullptr;
            uint64_t revision = 0;
            std::string observedClip;
            int clipIndex = -1;
            bool warnedNoData = false;
            bool warnedMissingClip = false;
            std::vector<glm::mat4> palette;
        };

        State& stateFor(const AnimatorProp* animator);
        void bindState(State& state, AnimatorProp& animator, const Mesh& mesh);
        void switchClip(State& state, AnimatorProp& animator, const Mesh& mesh);
        void applyCommand(State& state, AnimatorProp& animator);
        void advance(State& state, AnimatorProp& animator, double deltaSeconds);

        std::unordered_map<const AnimatorProp*, State> states_;
        std::unordered_set<const AnimatorProp*> warnedNoMesh_;
};

#endif
