#include <mge/core/ScratchVector.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <utility>

namespace mge {

    namespace {
        constexpr float kStep = 1.0f / 60.0f;
        constexpr int kMostSteps = 8; // A frame that took longer isn't made up for
        constexpr float kGravity = 9.81f;
        constexpr float kTwoPi = 6.2831853f;

        // As a matrix of a joint, without its shear
        struct Frame {
            glm::vec3 position{0.0f};
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
            glm::vec3 scale{1.0f};

            glm::vec3 point(const glm::vec3& p) const { return position + rotation * (scale * p); }
            Frame child(const Transform& local) const {
                return {point(local.position), rotation * local.rotation, scale * local.scale};
            }
        };
        Frame frameOf(const glm::mat4& m) {
            Frame out;
            out.position = glm::vec3(m[3]);
            glm::mat3 axes(m);
            for (int i = 0; i < 3; ++i) {
                out.scale[i] = glm::length(axes[i]);
                axes[i] = out.scale[i] > 1.0e-8f ? axes[i] / out.scale[i] : glm::mat3(1.0f)[i];
            }
            if (glm::determinant(axes) < 0.0f) { // A mirror isn't a rotation
                out.scale.x = -out.scale.x;
                axes[0] = -axes[0];
            }
            out.rotation = glm::normalize(glm::quat_cast(axes));
            return out;
        }

        // The shortest one from a direction to another, both of length 1
        glm::quat between(const glm::vec3& from, const glm::vec3& to) {
            const float cosine = glm::dot(from, to);
            if (cosine < -0.9999f) { // Any axis across
                const glm::vec3 across =
                    std::abs(from.x) < 0.8f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                return glm::angleAxis(0.5f * kTwoPi, glm::normalize(glm::cross(from, across)));
            }
            const glm::vec3 axis = glm::cross(from, to);
            return glm::normalize(glm::quat(1.0f + cosine, axis.x, axis.y, axis.z));
        }

        // What a chain does in one step: the exact movement of a spring with damping, so that no stiffness
        // and no step makes it explode
        struct Spring {
            float air = 0.0f;            // Metres per second squared, for each metre per second
            float give = 0.0f;           // Metres for each metre per second squared
            glm::vec2 place{1.0f, 0.0f}; // After the step, from the place and the speed before
            glm::vec2 speed{0.0f, 1.0f};
        };
        Spring springOf(const SpringChain& chain, float h) {
            Spring out;
            const float rate = kTwoPi * std::clamp(chain.stiffness, 0.05f, 1000.0f), rate2 = rate * rate;
            const float damping = 2.0f * std::max(chain.damping, 0.0f) * rate;
            out.air = std::max(chain.air, 0.0f);
            out.give = 1.0f / rate2;
            const float half = 0.5f * (damping + out.air), left = rate2 - half * half;
            float c = 0.0f, s = 0.0f; // Times the exponential
            if (left > 1.0e-4f * rate2) {
                const float w = std::sqrt(left), e = std::exp(-half * h);
                c = e * std::cos(w * h);
                s = e * std::sin(w * h) / w;
            } else if (left < -1.0e-4f * rate2) {
                const float w = std::sqrt(-left);
                const float slow = std::exp((w - half) * h), fast = std::exp((-w - half) * h);
                c = 0.5f * (slow + fast);
                s = 0.5f * (slow - fast) / w;
            } else {
                c = std::exp(-half * h);
                s = c * h;
            }
            out.place = {c + half * s, s};
            out.speed = {-rate2 * s, c - half * s};
            return out;
        }

        struct Capsule {
            glm::vec3 a{0.0f}, b{0.0f};
            float radius = 0.0f;
        };
        // Out of it by the shortest way; from its very middle, against `away`
        bool pushOut(const Capsule& capsule, float radius, const glm::vec3& away, glm::vec3& point) {
            const glm::vec3 along = capsule.b - capsule.a;
            const float length2 = glm::dot(along, along);
            const float t =
                length2 > 0.0f ? std::clamp(glm::dot(point - capsule.a, along) / length2, 0.0f, 1.0f) : 0.0f;
            const glm::vec3 center = capsule.a + along * t;
            const glm::vec3 out = point - center;
            const float distance = glm::length(out), least = capsule.radius + radius;
            if (distance >= least) return false;
            point = center + (distance > 1.0e-6f ? out / distance : away) * least;
            return true;
        }

        // In the cone around `from`; both of length 1
        glm::vec3 within(const glm::vec3& from, const glm::vec3& direction, float cosine, float sine) {
            const float now = glm::dot(from, direction);
            if (now >= cosine) return direction;
            const glm::vec3 across = direction - from * now;
            const float length = glm::length(across);
            if (length < 1.0e-6f) return from; // Straight back
            return from * cosine + across * (sine / length);
        }

        std::string lower(std::string_view text) {
            std::string out(text);
            for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }
    } // namespace

    SpringCollider SpringCollider::between(const Skeleton& skeleton, std::string_view from,
                                           std::string_view to, float radius) {
        SpringCollider out;
        out.radius = radius;
        const int first = skeleton.find(from), last = skeleton.find(to);
        if (first < 0) return out;
        out.joint = from;
        if (last < 0) return out;
        ScratchVector<glm::mat4> globals;
        computeGlobalMatrices(skeleton, skeleton.restPose(), *globals);
        out.b = glm::vec3(glm::inverse((*globals)[std::size_t(first)]) * (*globals)[std::size_t(last)][3]);
        return out;
    }

    void SpringBones::setChain(SpringChain chain) {
        for (SpringChain& known : chains)
            if (known.joint == chain.joint) {
                known = std::move(chain);
                return;
            }
        chains.push_back(std::move(chain));
    }

    int SpringBones::addChains(const Skeleton& skeleton, std::string_view name, const SpringChain& like) {
        const std::string wanted = lower(name);
        ScratchVector<char> below; // Or one of them
        below->assign(std::size_t(skeleton.jointCount()), 0);
        int added = 0;
        for (const int index : skeleton.order()) {
            const Joint& joint = skeleton.joint(index);
            char& is = (*below)[std::size_t(index)];
            if (joint.parent >= 0) is = (*below)[std::size_t(joint.parent)];
            if (is || lower(joint.name).find(wanted) == std::string::npos) continue;
            is = 1;
            SpringChain chain = like;
            chain.joint = joint.name;
            setChain(std::move(chain));
            ++added;
        }
        return added;
    }

    void applySprings(const SpringBones& springs, const Skeleton& skeleton, Pose& pose,
                      const glm::mat4& modelToWorld, float dt, SpringState& state) {
        const auto count = std::size_t(skeleton.jointCount());
        if (pose.local.size() != count || springs.chains.empty() || springs.strength <= 0.0f) {
            state.clear();
            return;
        }

        // The joints that move, parents first
        struct Moving {
            std::size_t joint;
            const SpringChain* chain;
            std::size_t spring; // The place of the chain
            std::size_t above;  // Its place in this list; kFirst: it is the first of its chain
            glm::vec3 tail;     // The far end of its bone, in its axes
            Frame frame;
        };
        constexpr std::size_t kFirst = ~std::size_t(0);
        ScratchVector<const SpringChain*> chainOf;
        chainOf->assign(count, nullptr);
        for (const SpringChain& chain : springs.chains)
            if (const int joint = skeleton.find(chain.joint); joint >= 0)
                (*chainOf)[std::size_t(joint)] = &chain;
        ScratchVector<Moving> moving;
        ScratchVector<std::size_t> placeOf;
        placeOf->assign(count, kFirst);
        for (const int index : skeleton.order()) {
            const auto joint = std::size_t(index);
            const int parent = skeleton.joint(index).parent;
            const SpringChain*& chain = (*chainOf)[joint];
            if (!chain && parent >= 0) chain = (*chainOf)[std::size_t(parent)];
            if (!chain) continue;
            (*placeOf)[joint] = moving->size();
            moving->push_back({joint,
                               chain,
                               std::size_t(chain - springs.chains.data()),
                               parent >= 0 ? (*placeOf)[std::size_t(parent)] : kFirst,
                               glm::vec3(0.0f),
                               {}});
        }
        if (moving->empty()) {
            state.clear();
            return;
        }
        // The end of a bone is the joint after it, or between those; the last one goes on like the one before
        ScratchVector<float> children;
        children->assign(moving->size(), 0.0f);
        for (const Moving& one : *moving)
            if (one.above != kFirst) {
                (*moving)[one.above].tail += pose.local[one.joint].position;
                (*children)[one.above] += 1.0f;
            }
        for (std::size_t i = 0; i < moving->size(); ++i) {
            Moving& one = (*moving)[i];
            const Transform& local = pose.local[one.joint];
            one.tail = (*children)[i] > 0.0f ? one.tail / (*children)[i]
                                             : glm::conjugate(local.rotation) * local.position;
        }

        ScratchVector<glm::mat4> globals;
        computeGlobalMatrices(skeleton, pose, *globals);
        const auto anchorOf = [&](const Moving& one) {
            const int parent = skeleton.joint(int(one.joint)).parent;
            return frameOf(modelToWorld *
                           (parent >= 0 ? (*globals)[std::size_t(parent)] : skeleton.rootTransform));
        };

        const bool starts = state.m_bones.size() != count || state.m_resets != springs.resets;
        const auto start = [&] { // Those that weren't moving, from the animation
            for (Moving& one : *moving) {
                SpringState::Bone& bone = state.m_bones[one.joint];
                const Frame above = one.above == kFirst ? anchorOf(one) : (*moving)[one.above].frame;
                one.frame = above.child(pose.local[one.joint]);
                if (bone.moves) continue;
                bone = {};
                bone.moves = true;
                bone.tail = one.frame.point(one.tail);
                bone.head = one.frame.position;
                bone.anchor = above.position;
                bone.anchorRotation = above.rotation;
                bone.restDown = glm::conjugate(restRotation(skeleton, int(one.joint))) * glm::vec3(0, -1, 0);
            }
        };
        if (starts) {
            state.m_bones.assign(count, {});
            state.m_resets = springs.resets;
        } else {
            // Put somewhere else: they go along, as they were
            const Frame before = frameOf(state.m_model), now = frameOf(modelToWorld);
            const glm::quat turn = now.rotation * glm::conjugate(before.rotation);
            if (glm::distance(before.position, now.position) > springs.carryBeyond ||
                std::abs(turn.w) < 0.7f) { // More than a quarter turn
                const auto carried = [&](const glm::vec3& p) {
                    return now.position + turn * (p - before.position);
                };
                for (const Moving& one : *moving) {
                    SpringState::Bone& bone = state.m_bones[one.joint];
                    bone.tail = carried(bone.tail);
                    bone.velocity = turn * bone.velocity;
                    bone.head = carried(bone.head);
                    bone.anchor = carried(bone.anchor);
                    bone.anchorRotation = turn * bone.anchorRotation;
                }
            }
        }
        state.m_model = modelToWorld;
        for (std::size_t i = 0; i < count; ++i)
            if (!(*chainOf)[i]) state.m_bones[i].moves = false;
        if (std::any_of(moving->begin(), moving->end(),
                        [&](const Moving& one) { return !state.m_bones[one.joint].moves; }))
            start();

        ScratchVector<Capsule> body;
        for (const SpringCollider& collider : springs.colliders) {
            const int joint = collider.joint.empty() ? -1 : skeleton.find(collider.joint);
            if (joint < 0 && !collider.joint.empty()) continue;
            const glm::mat4 place = joint < 0 ? modelToWorld : modelToWorld * (*globals)[std::size_t(joint)];
            const float scale = std::max({glm::length(glm::vec3(place[0])), glm::length(glm::vec3(place[1])),
                                          glm::length(glm::vec3(place[2]))});
            body->push_back({glm::vec3(place * glm::vec4(collider.a, 1.0f)),
                             glm::vec3(place * glm::vec4(collider.b, 1.0f)), collider.radius * scale});
        }

        const int steps =
            dt > 0.0f && !starts ? std::clamp(int(std::ceil(dt / kStep - 1.0e-3f)), 1, kMostSteps) : 0;
        const float h = steps > 0 ? std::min(dt / float(steps), kStep) : 0.0f;
        const float modelScale = std::abs(frameOf(modelToWorld).scale.y);
        ScratchVector<Spring> rates;
        for (const SpringChain& chain : springs.chains) rates->push_back(springOf(chain, h));
        for (int step = 0; step < std::max(steps, 1); ++step) {
            const float t = steps > 0 ? float(step + 1) / float(steps) : 1.0f;
            const bool last = step + 1 >= steps;
            for (Moving& one : *moving) {
                SpringState::Bone& bone = state.m_bones[one.joint];
                const SpringChain& chain = *one.chain;
                Frame above;
                if (one.above == kFirst) {
                    above = anchorOf(one);
                    if (!last) {
                        above.position = glm::mix(bone.anchor, above.position, t);
                        above.rotation = glm::normalize(glm::slerp(bone.anchorRotation, above.rotation, t));
                    } else {
                        bone.anchor = above.position;
                        bone.anchorRotation = above.rotation;
                    }
                } else {
                    above = (*moving)[one.above].frame;
                }
                Transform& local = pose.local[one.joint];
                one.frame = above.child(local);
                const glm::vec3 head = one.frame.position, target = one.frame.point(one.tail);
                const float length = glm::distance(head, target);
                const glm::vec3 headVelocity = h > 0.0f ? (head - bone.head) / h : glm::vec3(0.0f);
                bone.head = head;
                if (length < 1.0e-6f) { // It has no bone to turn
                    bone.tail = target;
                    continue;
                }
                const glm::vec3 straight = (target - head) / length;
                const float most = glm::radians(std::clamp(chain.maxDegrees, 0.0f, 180.0f));
                const float cosine = std::cos(most), sine = std::sin(most);

                if (steps > 0) {
                    // As seen from the head of the bone, which moves evenly during the step. In the rest
                    // pose, gravity is already in the shape: only what has turned since then pulls. Without
                    // the bone it would come to rest at `still`
                    const Spring& spring = (*rates)[one.spring];
                    const glm::vec3 weight = (glm::vec3(0, -1, 0) - one.frame.rotation * bone.restDown) *
                                             (kGravity * chain.gravity);
                    const glm::vec3 still =
                        (weight + (springs.wind - headVelocity) * spring.air) * spring.give;
                    const glm::vec3 from = bone.tail - (target - headVelocity * h) - still;
                    const glm::vec3 speed = bone.velocity - headVelocity;
                    const glm::vec3 free = target + still + from * spring.place[0] + speed * spring.place[1];
                    const glm::vec3 velocity =
                        headVelocity + from * spring.speed[0] + speed * spring.speed[1];
                    glm::vec3 tail = free;

                    const auto onItsBone = [&] {
                        const glm::vec3 out = tail - head;
                        const float away = glm::length(out);
                        const glm::vec3 direction = away > 1.0e-6f ? out / away : straight;
                        tail = head + within(straight, direction, cosine, sine) * length;
                    };
                    onItsBone();
                    for (int i = 0; i < 4; ++i) {
                        bool touched = false;
                        for (const Capsule& capsule : *body)
                            touched |= pushOut(capsule, chain.radius * modelScale, straight, tail);
                        if (!touched) break;
                        onItsBone();
                    }
                    bone.velocity = velocity + (tail - free) / h;
                    bone.tail = tail;
                }

                const glm::vec3 out = bone.tail - head;
                const float away = glm::length(out);
                if (away < 1.0e-6f) continue;
                const glm::quat turn = between(straight, within(straight, out / away, cosine, sine));
                one.frame.rotation = glm::normalize(turn * one.frame.rotation);
                if (!last && steps > 0) continue;
                const glm::quat parent = above.rotation;
                glm::quat turned = glm::normalize(glm::conjugate(parent) * one.frame.rotation);
                if (springs.strength < 1.0f) {
                    if (glm::dot(turned, local.rotation) < 0.0f) turned = -turned;
                    turned = glm::normalize(glm::slerp(local.rotation, turned, springs.strength));
                }
                local.rotation = turned;
            }
        }
    }

    const SpringBones* findSprings(Registry& registry, Entity entity) {
        if (registry.count<SpringBones>() == 0) return nullptr;
        for (int steps = 0; steps < 256 && registry.valid(entity); ++steps) { // Cycles
            if (const SpringBones* springs = registry.tryGet<SpringBones>(entity)) return springs;
            const Parent* parent = registry.tryGet<Parent>(entity);
            if (!parent) break;
            entity = parent->entity;
        }
        return nullptr;
    }

} // namespace mge
