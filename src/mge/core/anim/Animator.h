#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Animation state machine (#202): layers of states with crossfading transitions driven by float/bool/trigger
// parameters, named events on the state timelines and exit times. It only tracks states and times; what a
// state plays is up to the game (a skeletal AnimationClip, a SpriteAnimation, ...), via AnimatorState::clip.
// Deterministic: the same parameters and time steps give the same states and events. Run it in the Fixed
// phase (addAnimatorSystem) so gameplay windows (hits, i-frames) line up with the simulation.
namespace mge {

    class World;

    enum class AnimatorParameterType {
        Float,
        Bool,
        Trigger // A bool that a transition using it resets (consumes)
    };

    enum class AnimatorConditionOp {
        Greater, // float > threshold
        Less,    // float < threshold
        IsTrue,  // bool or trigger set
        IsFalse  // bool not set
    };

    struct AnimatorCondition {
        std::string parameter;
        AnimatorConditionOp op = AnimatorConditionOp::IsTrue;
        float threshold = 0.0f;
    };

    // Named marker on a state's timeline (seconds from the state's start, in clip time)
    struct AnimatorEventMarker {
        float time = 0.0f;
        std::string name;
    };

    // Clips placed on a float parameter axis (#349): the two neighbours of the parameter's value are blended
    // (walk → jog → run by speed). Values outside the points clamp to the first/last clip.
    struct BlendSpace1D {
        std::string parameter;                     // A Float parameter of the controller
        std::vector<std::pair<float, int>> points; // (parameter value, clip index), any order

        bool empty() const { return points.empty(); }
    };

    struct BlendSpaceSample {
        int clip = -1;
        float weight = 0.0f;
    };

    // The (at most two) clips a 1D blend space plays at `value` and their weights (summing to 1). Returns the
    // number of samples written to out: 0 for an empty space, 1 at or beyond an end point or on an exact
    // point.
    int blendSpaceSamples(const BlendSpace1D& space, float value, BlendSpaceSample out[2]);

    // Clips placed on two float parameters (#370), e.g. strafing by (velocityX, velocityZ):
    // Delaunay-triangulated, barycentric weights inside the triangles, projection onto the nearest edge
    // outside the hull. Collinear points fall back to a 1D blend along their line.
    struct BlendSpace2D {
        struct Point {
            float x = 0.0f, y = 0.0f;
            int clip = -1;
        };
        std::string parameterX, parameterY; // Float parameters of the controller
        std::vector<Point> points;
        // Triangles as point indices, built by triangulate() (AnimatorLayer::addState calls it). Empty when
        // the points are fewer than 3 or collinear.
        std::vector<std::array<int, 3>> triangles;

        bool empty() const { return points.empty(); }
        void triangulate(); // Delaunay (Bowyer-Watson); call again after changing points
    };

    // The (at most three) clips a 2D blend space plays at (x, y) and their weights (summing to 1); returns
    // how many
    int blendSpaceSamples(const BlendSpace2D& space, float x, float y, BlendSpaceSample out[3]);

    struct AnimatorState {
        std::string name;
        float duration = 1.0f; // Clip length in seconds (> 0)
        float speed = 1.0f;    // Playback rate (>= 0)
        bool loop = true;
        int clip = -1; // Free for the game: index of the clip/sprite animation this state plays
        // Non-empty: the state plays these clips instead of `clip`, phase-matched: every clip runs at the
        // state's normalised time (phase * its own duration), so feet stay in sync. `duration` is the cycle.
        BlendSpace1D blendSpace;
        // Non-empty: like blendSpace, on two parameters (#370); takes precedence over blendSpace
        BlendSpace2D blendSpace2D;
        std::vector<AnimatorEventMarker> events;
    };

    struct AnimatorTransition {
        int from = -1; // State index, -1 = any state (never to itself)
        int to = 0;
        std::vector<AnimatorCondition> conditions; // All must hold
        // Normalised time of the source state (0..1) the transition waits for; < 0 = no exit time. A
        // looping state takes it once per loop; a one-shot state takes it any time after
        float exitTime = -1.0f;
        float duration = 0.1f; // Crossfade seconds (0 = cut)
    };

    // How a layer or a clip goes over what is below (#544)
    enum class LayerBlend : std::uint8_t {
        Replace,         // Instead of it, as much as the weight says
        Additive,        // On top: what the clip changes from its first frame
        AdditiveFromRest // What it changes from the rest pose of the skeleton
    };

    struct AnimatorLayer {
        std::string name;
        std::vector<AnimatorState> states;
        std::vector<AnimatorTransition> transitions; // Checked in order; the first that fires wins
        int defaultState = 0;
        float weight = 1.0f; // For the game's blending of layers
        // Per-joint mask (#350): how much this layer writes each joint, multiplied by `weight` (index =
        // joint). Empty = every joint at 1; joints past the end count as 0. See maskFromJoint
        // (AnimatorPose.h).
        std::vector<float> jointWeights;
        LayerBlend blend = LayerBlend::Replace; // Not for the first layer, which has nothing below

        int addState(AnimatorState state);
        AnimatorTransition& addTransition(int from, int to, float duration = 0.1f);
        int findState(std::string_view name) const; // -1 if unknown
    };

    // Shared, immutable definition (many Animators can use one controller)
    struct AnimatorController {
        struct Parameter {
            std::string name;
            AnimatorParameterType type = AnimatorParameterType::Float;
        };
        std::vector<Parameter> parameters;
        std::vector<AnimatorLayer> layers;

        void addParameter(std::string name, AnimatorParameterType type);
        int addLayer(std::string name);
    };

    // Delivered once per crossing of a marker (also when a step jumps over it or the clip loops)
    struct AnimationEvent {
        int layer = 0;
        int state = 0;
        std::string name;
        bool operator==(const AnimationEvent& o) const {
            return layer == o.layer && state == o.state && name == o.name;
        }
    };

    // Runtime state of one layer
    struct AnimatorLayerState {
        int state = -1;
        float time = 0.0f;      // Seconds in the state (not wrapped for looping states)
        int previousState = -1; // While crossfading: the state fading out
        float previousTime = 0.0f;
        float fade = 0.0f; // Seconds into the crossfade
        float fadeDuration = 0.0f;

        bool inTransition() const { return previousState >= 0; }
        // Weight of `state` in the blend (1 when not transitioning); the previous state gets 1 - weight
        float weight() const { return inTransition() && fadeDuration > 0.0f ? fade / fadeDuration : 1.0f; }
        bool operator==(const AnimatorLayerState& o) const {
            return state == o.state && time == o.time && previousState == o.previousState &&
                   previousTime == o.previousTime && fade == o.fade && fadeDuration == o.fadeDuration;
        }
    };

    // ECS component: one per animated entity
    class Animator {
    public:
        Animator() = default;
        explicit Animator(std::shared_ptr<const AnimatorController> controller);

        bool valid() const { return static_cast<bool>(m_controller); }
        const AnimatorController& controller() const { return *m_controller; }

        void setFloat(std::string_view name, float value);
        void setBool(std::string_view name, bool value);
        void setTrigger(std::string_view name);
        void resetTrigger(std::string_view name);
        float getFloat(std::string_view name) const;
        bool getBool(std::string_view name) const; // Also for triggers (still set = not consumed yet)

        // Advances every layer by dt: plays, takes at most one transition per layer, collects events
        void update(float dt);
        // Events of the last update(), in time order per layer
        const std::vector<AnimationEvent>& events() const { return m_events; }
        bool fired(std::string_view name) const; // Did the last update() deliver this event?

        const AnimatorLayerState& layer(int index = 0) const {
            return m_layers[static_cast<std::size_t>(index)];
        }
        int layerCount() const { return static_cast<int>(m_layers.size()); }
        int currentState(int layer = 0) const { return m_layers[static_cast<std::size_t>(layer)].state; }
        const AnimatorState& currentStateDesc(int layer = 0) const;
        // 0..1 within the current loop (looping) or of the whole clip (one-shot, clamped)
        float normalizedTime(int layer = 0) const;
        bool finished(int layer = 0) const; // One-shot state played to its end
        // Jumps to a state without a crossfade (time 0)
        void play(int layer, int state);

        bool operator==(const Animator& o) const { return m_layers == o.m_layers && m_values == o.m_values; }

    private:
        int parameterIndex(std::string_view name) const;
        bool conditionsHold(const AnimatorTransition& t) const;
        void consumeTriggers(const AnimatorTransition& t);
        void advance(int layer, int state, float& time, float dt);

        std::shared_ptr<const AnimatorController> m_controller;
        std::vector<float> m_values; // One per controller parameter (bools/triggers: 0 or 1)
        std::vector<AnimatorLayerState> m_layers;
        std::vector<AnimationEvent> m_events;
    };

    // Normalised time helper shared with transitions
    float animatorNormalizedTime(const AnimatorState& state, float time);

    // Adds the Fixed-phase system that updates every Animator component
    void addAnimatorSystem(World& world);

} // namespace mge
