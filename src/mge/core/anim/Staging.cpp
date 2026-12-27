#include <mge/core/anim/Staging.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace mge {

    namespace {
        constexpr float kUsualSpeed = 1.4f;
        constexpr float kUsualApproach = 0.45f;
        constexpr float kUsualSeconds = 0.6f;
        constexpr float kPoseFade = 0.25f; // Between the clips of a pose
        constexpr float kShuffle = 0.6f;   // Metres. For less, nobody turns to where they are going
        constexpr float kLookAhead = 0.3f; // Metres. Corners aren't turned at once
        constexpr float kMoves = 0.05f;    // Metres. A root that goes less doesn't take the body with it
        constexpr int kTravelSteps = 32;
        constexpr float kStepAside = 0.5f; // How much one steps when turning on the spot

        float fade(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float ratio(float a, float b) {
            return b > 0.0f ? a / b : 1.0f;
        }

        float wrapDegrees(float degrees) { // [-180, 180)
            return degrees - 360.0f * std::floor((degrees + 180.0f) / 360.0f);
        }

        float yawTowards(const glm::vec3& from, const glm::vec3& to, float fallback) {
            const float x = to.x - from.x, z = to.z - from.z;
            return x * x + z * z < 1e-8f ? fallback : glm::degrees(std::atan2(x, z));
        }

        float flatDistance(const glm::vec3& a, const glm::vec3& b) {
            return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
        }

        // A table of the same steps, from 0 to 1
        float sampleTable(const std::vector<float>& table, float t, float fallback) {
            if (table.size() < 2) return fallback;
            const float at = std::clamp(t, 0.0f, 1.0f) * float(table.size() - 1);
            const std::size_t i = std::min(std::size_t(at), table.size() - 2);
            return table[i] + (table[i + 1] - table[i]) * (at - float(i));
        }

        // How far a gait goes in the first `seconds` of its clip
        float distanceIn(const StageGait& gait, float seconds) {
            if (gait.travel.size() < 2) return (gait.speed > 0.0f ? gait.speed : kUsualSpeed) * seconds;
            const float turns = std::floor(seconds / gait.duration);
            return turns * gait.travel.back() +
                   sampleTable(gait.travel, seconds / gait.duration - turns, 0.0f);
        }

        float secondsFor(const StageGait& gait, float distance) {
            if (gait.travel.size() < 2) return distance / (gait.speed > 0.0f ? gait.speed : kUsualSpeed);
            const float turns = std::floor(distance / gait.travel.back());
            const float left = distance - turns * gait.travel.back();
            for (std::size_t i = 1; i < gait.travel.size(); ++i) {
                if (gait.travel[i] < left) continue;
                const float step = gait.travel[i] - gait.travel[i - 1];
                const float t =
                    (float(i - 1) + ratio(left - gait.travel[i - 1], step)) / float(gait.travel.size() - 1);
                return (turns + t) * gait.duration;
            }
            return (turns + 1.0f) * gait.duration;
        }

        glm::vec3 pointAt(const std::vector<glm::vec3>& way, const std::vector<float>& along,
                          float distance) {
            const auto next = std::upper_bound(along.begin(), along.end(), distance);
            if (next == along.begin()) return way.front();
            if (next == along.end()) return way.back();
            const auto i = std::size_t(next - along.begin());
            return glm::mix(way[i - 1], way[i], (distance - along[i - 1]) / (along[i] - along[i - 1]));
        }

        const AnimationClip* clipNamed(const std::vector<AnimationClip>& clips, const std::string& name) {
            if (name.empty()) return nullptr;
            const auto found = std::find_if(clips.begin(), clips.end(),
                                            [&](const AnimationClip& clip) { return clip.name == name; });
            if (found != clips.end()) return &*found;
            MGE_LOG_WARN("Animation", "an actor has no clip \"", name, "\"");
            return nullptr;
        }

        // How far the root goes at each moment of the clip, along the line from its start to its end. Empty:
        // it doesn't
        std::vector<float> travelOf(const AnimationClip& clip, const Skeleton& skeleton, int root,
                                    float scale) {
            if (root < 0 || clip.duration <= 0.0f) return {};
            Pose pose;
            std::vector<glm::mat4> joints;
            const auto at = [&](float t) {
                skeleton.restPose(pose);
                samplePose(clip, t * clip.duration, false, pose);
                computeGlobalMatrices(skeleton, pose, joints);
                const glm::vec4 position = joints[std::size_t(root)][3];
                return glm::vec2(position.x, position.z) * scale;
            };
            const glm::vec2 start = at(0.0f), way = at(1.0f) - start;
            const float length = glm::length(way);
            if (length < kMoves) return {};
            std::vector<float> travel;
            for (int i = 0; i <= kTravelSteps; ++i)
                travel.push_back(glm::dot(at(float(i) / float(kTravelSteps)) - start, way / length));
            return travel;
        }

        // The head, from the ground below the root
        glm::vec3 headIn(const Skeleton& skeleton, const AnimationClip* clip, float time, int root,
                         int head) {
            Pose pose;
            std::vector<glm::mat4> joints;
            skeleton.restPose(pose);
            if (clip) samplePose(*clip, time, false, pose);
            computeGlobalMatrices(skeleton, pose, joints);
            const glm::vec3 ground(glm::vec3(joints[std::size_t(root)][3]) * glm::vec3(1.0f, 0.0f, 1.0f));
            return glm::vec3(joints[std::size_t(head)][3]) - ground;
        }

        int headOf(const Skeleton& skeleton) {
            constexpr std::string_view kHead = "head";
            for (int i = 0; i < skeleton.jointCount(); ++i) {
                std::string name = skeleton.joint(i).name;
                for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (name.size() >= kHead.size() && name.substr(name.size() - kHead.size()) == kHead) return i;
            }
            return -1;
        }

        std::vector<float> backwards(const std::vector<float>& travel) { // From 0 to 1, too
            std::vector<float> out(travel.rbegin(), travel.rend());
            for (float& t : out) t = 1.0f - t;
            return out;
        }
    } // namespace

    glm::quat facing(float yawDegrees) {
        return glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    }

    float yawOf(const glm::quat& rotation) {
        const glm::vec3 ahead = rotation * glm::vec3(0.0f, 0.0f, 1.0f);
        return yawTowards({}, ahead, 0.0f);
    }

    // ---- The stage ----

    const StageMark* StageSet::find(std::string_view name) const {
        constexpr std::string_view kPrefix = "MARK_";
        auto found = marks.find(name);
        if (found == marks.end() && name.substr(0, kPrefix.size()) == kPrefix)
            found = marks.find(name.substr(kPrefix.size()));
        return found == marks.end() ? nullptr : &found->second;
    }

    std::vector<glm::vec3> StageSet::way(const glm::vec3& from, const glm::vec3& to) const {
        if (!floor) return {from, to};
        std::vector<glm::vec3> corners = floor->findPath(from, to).points;
        if (corners.empty()) return corners;
        // A mark can be a little off the floor, which keeps away from walls
        corners.insert(corners.begin(), from);
        corners.push_back(to);

        std::vector<glm::vec3> out{from};
        for (std::size_t i = 1; i < corners.size(); ++i) {
            const glm::vec3 a = corners[i - 1], b = corners[i];
            const int steps = std::max(1, int(std::ceil(flatDistance(a, b) / 0.5f)));
            for (int step = 1; step <= steps; ++step) {
                glm::vec3 p = glm::mix(a, b, float(step) / float(steps));
                if (step == steps) {
                    p = b;
                } else { // Only where it goes up or down
                    const NavPoint ground = floor->findNearest(p, 2.0f);
                    if (!ground.valid() || flatDistance(ground.position, p) > 0.05f ||
                        std::abs(ground.position.y - p.y) < 0.01f)
                        continue;
                    p.y = ground.position.y;
                }
                if (flatDistance(out.back(), p) > 1e-3f) out.push_back(p);
            }
        }
        if (out.size() == 1)
            out.push_back(to);
        else
            out.back() = to;
        return out;
    }

    // ---- What they know ----

    void StageMoves::useClips(const std::vector<AnimationClip>& clips, const Skeleton& skeleton,
                              float scale) {
        if (root.empty() && skeleton.jointCount() > 0) root = skeleton.joint(skeleton.order().front()).name;
        const int joint = skeleton.find(root);
        if (joint < 0) MGE_LOG_WARN("Animation", "an actor has no joint \"", root, "\"");
        const AnimationClip* standing = clipNamed(clips, idle);
        const int top = head.empty() ? headOf(skeleton) : skeleton.find(head);
        for (auto& entry : gaits) {
            StageGait& gait = entry.second;
            const AnimationClip* clip = clipNamed(clips, gait.clip);
            if (!clip) continue;
            gait.duration = std::max(clip->duration, 1e-3f);
            gait.travel = travelOf(*clip, skeleton, joint, scale);
        }
        for (auto& entry : poses) {
            StagePose& pose = entry.second;
            const AnimationClip* enter = clipNamed(clips, pose.enter);
            const AnimationClip* exit = clipNamed(clips, pose.exit);
            const AnimationClip* loop = clipNamed(clips, pose.loop);
            const AnimationClip* there = loop ? loop : enter ? enter : exit;
            if (joint >= 0 && top >= 0 && there)
                pose.head = headIn(skeleton, there, there == enter ? enter->duration : 0.0f, joint, top) -
                            headIn(skeleton, standing, 0.0f, joint, top);
            const bool same = !exit || !enter; // One of them, in both directions
            if (!enter) enter = exit;
            if (!exit) exit = enter;
            if (!enter) {
                pose.enterSeconds = pose.exitSeconds = pose.seconds > 0.0f ? pose.seconds : kUsualSeconds;
                continue;
            }
            pose.enterLength = enter->duration;
            pose.exitLength = exit->duration;
            pose.enterSeconds = pose.seconds > 0.0f ? pose.seconds : enter->duration;
            pose.exitSeconds = pose.seconds > 0.0f ? pose.seconds : exit->duration;
            const auto shares = [&](const AnimationClip& clip) {
                std::vector<float> travel = travelOf(clip, skeleton, joint, scale);
                if (travel.empty()) return travel;
                const float length = travel.back();
                if (pose.approach < 0.0f) pose.approach = length;
                for (float& t : travel) t /= length;
                return travel;
            };
            pose.enterTravel = shares(*enter);
            pose.exitTravel = shares(*exit);
            if (same && pose.enter.empty()) pose.enterTravel = backwards(pose.enterTravel);
            if (same && pose.exit.empty()) pose.exitTravel = backwards(pose.exitTravel);
        }
    }

    // ---- What to do ----

    const StageGait& Staging::gaitOf(const Plan& plan) const {
        static const StageGait kPlain;
        if (!moves) return kPlain;
        const auto found = moves->gaits.find(plan.gait);
        return found == moves->gaits.end() ? kPlain : found->second;
    }

    const StagePose* Staging::poseOf(const std::string& name) const {
        if (!moves || name.empty()) return nullptr;
        const auto found = moves->poses.find(name);
        return found == moves->poses.end() ? nullptr : &found->second;
    }

    const std::string& Staging::pose() const {
        static const std::string kNone;
        return m_ordered ? m_plan.enter : kNone;
    }

    Staging::Plan Staging::leave(const Transform& at) const {
        Plan plan;
        const Transform now = transformAt(at);
        plan.from = plan.start = now.position;
        plan.yawFrom = yawOf(now.rotation);
        plan.gait = "walk";
        if (!m_ordered) return plan;
        const float time = m_time * m_plan.rate;
        const bool seated = !m_plan.enter.empty() && time >= 0.5f * (m_plan.enterStart + m_plan.enterEnd);
        const bool stillSeated = !m_plan.exit.empty() && time < 0.5f * m_plan.exitEnd;
        plan.exit = seated ? m_plan.enter : stillSeated ? m_plan.exit : std::string();
        if (const StagePose* pose = poseOf(plan.exit)) {
            const float approach = pose->approach < 0.0f ? kUsualApproach : pose->approach;
            // If it wasn't all the way there, what is left
            const float whole =
                seated ? flatDistance(m_plan.stop, m_plan.to) : flatDistance(m_plan.from, m_plan.start);
            const float gone =
                seated ? flatDistance(now.position, m_plan.to) : flatDistance(now.position, m_plan.from);
            const float left = whole > 1e-3f && !m_settled ? approach * (1.0f - gone / whole) : approach;
            plan.start = plan.from + facing(plan.yawFrom) * glm::vec3(0.0f, 0.0f, std::max(left, 0.0f));
        } else {
            plan.exit.clear();
        }
        return plan;
    }

    bool Staging::go(const StageSet& stage, const Transform& at, const StageMark& mark, bool faces,
                     const Walk& how) {
        if (!moves) {
            MGE_LOG_WARN("Animation", "an actor without StageMoves can't walk");
            return false;
        }
        Plan plan = leave(at);
        plan.gait = how.gait;
        if (moves->gaits.find(plan.gait) == moves->gaits.end()) {
            MGE_LOG_WARN("Animation", "an actor has no gait \"", plan.gait, "\"");
            plan.gait = "walk";
        }
        plan.to = plan.stop = mark.position;
        plan.yawTo = yawOf(mark.rotation);
        if (const StagePose* pose = poseOf(mark.pose)) {
            plan.enter = mark.pose;
            const float approach = pose->approach < 0.0f ? kUsualApproach : pose->approach;
            plan.stop += facing(plan.yawTo) * glm::vec3(0.0f, 0.0f, approach);
        } else if (!mark.pose.empty()) {
            MGE_LOG_WARN("Animation", "an actor doesn't know how to \"", mark.pose, "\"");
        }
        if (!plan.exit.empty() && plan.exit == plan.enter && m_settled &&
            glm::distance(plan.from, plan.to) < 1e-3f)
            return true; // It's there

        plan.way = stage.way(plan.start, plan.stop);
        if (plan.way.empty()) {
            MGE_LOG_WARN("Animation", "an actor finds no way to its mark");
            return false;
        }
        float left = how.shortOf;
        while (left > 0.0f && plan.way.size() > 1) {
            const glm::vec3 last = plan.way.back(), before = plan.way[plan.way.size() - 2];
            const float length = flatDistance(before, last);
            if (length > left) {
                plan.way.back() = glm::mix(last, before, left / length);
                break;
            }
            left -= length;
            plan.way.pop_back();
        }
        if (how.shortOf > 0.0f) {
            plan.stop = plan.to = plan.way.back();
            plan.enter.clear();
        }
        schedule(plan, faces, how.seconds);
        order(std::move(plan));
        return true;
    }

    // When it does each thing
    void Staging::schedule(Plan& plan, bool faces, float seconds) const {
        if (plan.way.empty()) plan.way = {plan.start};
        plan.along = {0.0f};
        for (std::size_t i = 1; i < plan.way.size(); ++i)
            plan.along.push_back(plan.along.back() + flatDistance(plan.way[i - 1], plan.way[i]));
        const float length = plan.along.back();
        const StageGait& gait = gaitOf(plan);
        const float turnSpeed = std::max(gait.turnSpeed, 1.0f);

        // The clip starts and stops little by little, and with it how far one gets
        const float own = gait.travel.size() < 2 ? 1.0f : gait.travel.back() / gait.duration;
        const float cruise = gait.travel.size() < 2 || gait.speed <= 0.0f ? 1.0f : gait.speed / own;
        const float ramp = std::max(gait.ramp, 0.0f);
        plan.strides = length > 0.0f ? secondsFor(gait, length) : 0.0f;
        plan.pace = plan.strides >= cruise * ramp ? cruise : std::sqrt(plan.strides * cruise / ramp);
        plan.ramp = ramp * plan.pace / cruise;
        const float walking = plan.pace > 0.0f ? plan.strides / plan.pace + plan.ramp : 0.0f;

        const StagePose* exit = poseOf(plan.exit);
        plan.exitEnd = exit ? exit->exitSeconds : 0.0f;
        plan.ahead = length >= kShuffle;
        const float first =
            plan.ahead ? yawTowards(plan.way.front(), pointAt(plan.way, plan.along, kLookAhead), plan.yawFrom)
                       : plan.yawFrom;
        const float last = plan.ahead ? yawTowards(pointAt(plan.way, plan.along, length - kLookAhead),
                                                   plan.way.back(), first)
                                      : plan.yawFrom;
        plan.turnEnd = plan.exitEnd + std::abs(wrapDegrees(first - plan.yawFrom)) / turnSpeed;
        plan.walkStart = std::max(plan.exitEnd, plan.turnEnd - ramp);
        plan.walkEnd = plan.walkStart + walking;
        if (!faces) plan.yawTo = last;
        plan.faceStart = plan.ahead ? std::max(plan.walkEnd - plan.ramp, plan.turnEnd) : plan.walkStart;
        plan.faceEnd = plan.faceStart + std::abs(wrapDegrees(plan.yawTo - last)) / turnSpeed;
        const StagePose* enter = poseOf(plan.enter);
        plan.enterStart = std::max(plan.walkEnd, plan.faceEnd);
        plan.enterEnd = plan.enterStart + (enter ? enter->enterSeconds : 0.0f);
        plan.rate = seconds > 0.0f && plan.enterEnd > 0.0f ? plan.enterEnd / seconds : 1.0f;
        plan.duration = plan.enterEnd / plan.rate;
    }

    void Staging::order(Plan plan) {
        m_hadBefore = m_ordered;
        if (m_ordered) {
            m_before = std::move(m_plan);
            m_beforeTime = m_time;
        }
        m_plan = std::move(plan);
        m_time = 0.0f;
        m_ordered = m_fresh = true;
        m_held = m_settled = false;
    }

    bool Staging::walk(const StageSet& stage, const Transform& at, std::string_view mark, const Walk& how) {
        const StageMark* to = stage.find(mark);
        if (!to) MGE_LOG_WARN("Animation", "there is no mark \"", mark, "\"");
        return to && go(stage, at, *to, true, how);
    }

    bool Staging::walk(const StageSet& stage, const Transform& at, const glm::vec3& point,
                       std::optional<float> yaw, const Walk& how) {
        return go(stage, at, {point, facing(yaw.value_or(0.0f)), {}}, yaw.has_value(), how);
    }

    void Staging::turn(const Transform& at, float yaw, float seconds) {
        Plan plan = leave(at);
        plan.stop = plan.to = plan.start;
        plan.yawTo = yaw;
        schedule(plan, true, seconds);
        order(std::move(plan));
    }

    void Staging::turn(const Transform& at, const glm::vec3& point, float seconds) {
        const Plan plan = leave(at);
        turn(at, yawTowards(plan.start, point, plan.yawFrom), seconds);
    }

    void Staging::stand(const Transform& at) {
        Plan plan = leave(at);
        if (plan.exit.empty() && !busy()) return;
        plan.stop = plan.to = plan.start;
        schedule(plan, false, 0.0f);
        order(std::move(plan));
    }

    void Staging::place(const StageMark& mark) {
        Plan plan;
        plan.from = plan.start = plan.stop = plan.to = mark.position;
        plan.yawFrom = plan.yawTo = yawOf(mark.rotation);
        plan.gait = "walk";
        plan.way = {mark.position};
        plan.along = {0.0f};
        if (poseOf(mark.pose))
            plan.enter = mark.pose;
        else if (!mark.pose.empty())
            MGE_LOG_WARN("Animation", "an actor doesn't know how to \"", mark.pose, "\"");
        // Since long ago
        plan.exitEnd = plan.turnEnd = plan.walkStart = plan.walkEnd = plan.faceStart = plan.faceEnd =
            plan.enterStart = plan.enterEnd = plan.duration = -10.0f;
        order(std::move(plan));
        m_hadBefore = false;
    }

    void Staging::finish() {
        m_time = std::max(m_time, m_plan.duration);
        m_hadBefore = false;
    }

    void Staging::letGo() {
        finish();
        m_settled = true;
    }

    void Staging::stop() {
        m_ordered = m_held = m_hadBefore = false;
        m_time = 0.0f;
    }

    void Staging::hold(float sinceOrder) {
        m_time = std::max(sinceOrder, 0.0f);
        m_held = true;
    }

    void Staging::release() {
        if (m_held) m_fresh = true;
        m_held = false;
    }

    void Staging::advance(float dt) {
        if (m_ordered) m_time += std::max(dt, 0.0f);
    }

    // ---- Where it is ----

    Staging::Moment Staging::momentOf(const Plan& plan, float time) const {
        // After it, clips go on at their own speed
        const float now = time < plan.duration ? time * plan.rate : plan.enterEnd + time - plan.duration;
        Moment out;
        const float length = plan.along.back();
        const StageGait& gait = gaitOf(plan);

        // The clip, and how far it has taken it
        const float walked = now - plan.walkStart, walking = plan.walkEnd - plan.walkStart;
        if (walked <= 0.0f) {
            out.clip = walked;
        } else if (walked >= walking) {
            out.clip = plan.strides + walked - walking;
        } else {
            const float slope = plan.ramp > 0.0f ? plan.pace / plan.ramp : 0.0f;
            const float left = walking - walked;
            if (walked < plan.ramp)
                out.clip = 0.5f * slope * walked * walked;
            else if (left < plan.ramp)
                out.clip = plan.strides - 0.5f * slope * left * left;
            else
                out.clip = plan.pace * (walked - 0.5f * plan.ramp);
            const float edge = std::min(walked, left);
            out.walk = fade(plan.ramp > 0.0f ? 2.0f * plan.pace * edge / plan.ramp : 1.0f);
        }
        const float distance = walked <= 0.0f      ? 0.0f
                               : walked >= walking ? length
                                                   : std::clamp(distanceIn(gait, out.clip), 0.0f, length);

        const auto progress = [](const std::vector<float>& travel, float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t >= 1.0f ? 1.0f : sampleTable(travel, t, fade(t));
        };
        if (const StagePose* exit = poseOf(plan.exit); exit && now < plan.exitEnd)
            out.position =
                glm::mix(plan.from, plan.start, progress(exit->exitTravel, ratio(now, plan.exitEnd)));
        else if (const StagePose* enter = poseOf(plan.enter); enter && now >= plan.enterStart)
            out.position = glm::mix(
                plan.stop, plan.to,
                progress(enter->enterTravel, ratio(now - plan.enterStart, plan.enterEnd - plan.enterStart)));
        else
            out.position = now >= plan.walkEnd ? plan.stop : pointAt(plan.way, plan.along, distance);

        // Turns by the shorter side, also when what it turns to moves meanwhile
        const auto towards = [&](float from, float to, float side, float t) {
            return from + (side + wrapDegrees(to - from - side)) * fade(t);
        };
        const auto heading = [&](float at) {
            return plan.ahead ? yawTowards(pointAt(plan.way, plan.along, std::max(at - kLookAhead, 0.0f)),
                                           pointAt(plan.way, plan.along, std::min(at + kLookAhead, length)),
                                           plan.yawFrom)
                              : plan.yawFrom;
        };
        const float first = wrapDegrees(heading(0.0f) - plan.yawFrom);
        const float last = wrapDegrees(plan.yawTo - heading(length));
        out.yaw = towards(plan.yawFrom, heading(distance), first,
                          now < plan.exitEnd ? 0.0f : ratio(now - plan.exitEnd, plan.turnEnd - plan.exitEnd));
        if (now > plan.faceStart)
            out.yaw = towards(out.yaw, plan.yawTo, last,
                              ratio(now - plan.faceStart, plan.faceEnd - plan.faceStart));

        const auto steps = [&](float angle, float start, float end) {
            const float edge = std::min(now - start, end - now);
            return edge <= 0.0f ? 0.0f
                                : kStepAside * std::min(std::abs(angle) / 60.0f, 1.0f) * fade(edge / 0.15f);
        };
        out.walk = std::max(
            {out.walk, steps(first, plan.exitEnd, plan.turnEnd), steps(last, plan.faceStart, plan.faceEnd)});
        return out;
    }

    Transform Staging::transformAt(const Transform& rest) const {
        if (!m_ordered || m_settled) return rest;
        const Moment moment = momentOf(m_plan, m_time);
        Transform out = rest;
        out.position = moment.position;
        out.rotation = facing(moment.yaw);
        return out;
    }

    glm::vec3 Staging::headOffset() const {
        glm::vec3 out(0.0f);
        if (!m_ordered) return out;
        const float now = m_time < m_plan.duration ? m_time * m_plan.rate : m_plan.duration * m_plan.rate;
        if (const StagePose* exit = poseOf(m_plan.exit); exit && now < m_plan.exitEnd)
            out += exit->head * (1.0f - fade(ratio(now, m_plan.exitEnd)));
        if (const StagePose* enter = poseOf(m_plan.enter); enter && now >= m_plan.enterStart)
            out += enter->head * fade(ratio(now - m_plan.enterStart, m_plan.enterEnd - m_plan.enterStart));
        return out;
    }

    void Staging::play(const Plan& plan, float time, float weight, AnimationOverlay& overlay) const {
        const float now = time < plan.duration ? time * plan.rate : plan.enterEnd + time - plan.duration;
        const auto add = [&](const std::string& clip, float at, bool loop, float much) {
            if (clip.empty() || much <= 0.0f) return;
            overlay.play({clip,
                          at,
                          loop,
                          much * weight,
                          {},
                          OverlaySource::Staging,
                          LayerBlend::Replace,
                          moves->root});
        };
        // `clip`, or without it `other` backwards. t: from 0 to 1
        const auto move = [&](const std::string& clip, const std::string& other, float length, float t,
                              float much) {
            t = std::clamp(t, 0.0f, 1.0f);
            if (!clip.empty())
                add(clip, t * length, false, much);
            else
                add(other, (1.0f - t) * length, false, much);
        };
        add(moves->idle, time, true, 1.0f);
        if (const StagePose* pose = poseOf(plan.exit); pose && now < plan.exitEnd + kPoseFade) {
            const float left = 1.0f - fade((now - plan.exitEnd) / kPoseFade);
            if (pose->enter.empty() && pose->exit.empty()) {
                add(pose->loop, now, true, 1.0f - fade(ratio(now, plan.exitEnd)));
            } else {
                add(pose->loop, now, true, now < kPoseFade ? 1.0f : 0.0f);
                move(pose->exit, pose->enter, pose->exitLength, ratio(now, plan.exitEnd),
                     pose->loop.empty() ? left : std::min(left, fade(now / kPoseFade)));
            }
        }
        const Moment moment = momentOf(plan, time);
        add(gaitOf(plan).clip, moment.clip, true, moment.walk);
        if (const StagePose* pose = poseOf(plan.enter); pose && now >= plan.enterStart) {
            const float since = now - plan.enterStart, taken = now - plan.enterEnd;
            if (pose->enter.empty() && pose->exit.empty()) {
                add(pose->loop, since, true, fade(ratio(since, plan.enterEnd - plan.enterStart)));
            } else {
                if (taken < kPoseFade || pose->loop.empty())
                    move(pose->enter, pose->exit, pose->enterLength,
                         ratio(since, plan.enterEnd - plan.enterStart), fade(since / kPoseFade));
                add(pose->loop, taken, true, taken > 0.0f ? fade(taken / kPoseFade) : 0.0f);
            }
        }
    }

    void Staging::write(AnimationOverlay& overlay) const {
        overlay.clear(OverlaySource::Staging);
        if (!m_ordered || !moves) return;
        play(m_plan, m_time, 1.0f, overlay);
        if (m_hadBefore && m_time < blend)
            play(m_before, m_beforeTime + m_time, 1.0f - fade(m_time / blend), overlay);
    }

    // ---- For entities ----

    namespace {
        Staging* actorOf(Registry& registry, Entity actor, const Transform*& at) {
            Staging* staging = registry.valid(actor) ? registry.tryGet<Staging>(actor) : nullptr;
            at = staging ? registry.tryGet<Transform>(actor) : nullptr;
            if (at) return staging;
            MGE_LOG_WARN("Animation", "an entity without Staging and Transform isn't an actor");
            return nullptr;
        }
    } // namespace

    bool stageWalk(Registry& registry, Entity actor, const StageSet& stage, std::string_view mark,
                   const Staging::Walk& how) {
        const Transform* at = nullptr;
        Staging* staging = actorOf(registry, actor, at);
        return staging && staging->walk(stage, *at, mark, how);
    }

    bool stageWalk(Registry& registry, Entity actor, const StageSet& stage, const glm::vec3& point,
                   std::optional<float> yaw, const Staging::Walk& how) {
        const Transform* at = nullptr;
        Staging* staging = actorOf(registry, actor, at);
        return staging && staging->walk(stage, *at, point, yaw, how);
    }

    bool stageTurn(Registry& registry, Entity actor, const glm::vec3& point) {
        const Transform* at = nullptr;
        Staging* staging = actorOf(registry, actor, at);
        if (staging) staging->turn(*at, point);
        return staging != nullptr;
    }

    bool stageStand(Registry& registry, Entity actor) {
        const Transform* at = nullptr;
        Staging* staging = actorOf(registry, actor, at);
        if (staging) staging->stand(*at);
        return staging != nullptr;
    }

    bool stagePlace(Registry& registry, Entity actor, const StageSet& stage, std::string_view mark) {
        const Transform* at = nullptr;
        Staging* staging = actorOf(registry, actor, at);
        const StageMark* to = stage.find(mark);
        if (!to) MGE_LOG_WARN("Animation", "there is no mark \"", mark, "\"");
        if (staging && to) staging->place(*to);
        return staging && to;
    }

    void updateStaging(Registry& registry, float dt) {
        registry.each<Staging, Transform>([&](Entity entity, Staging& staging, Transform& place) {
            if (staging.m_held) return;
            if (!staging.m_fresh) staging.advance(dt);
            staging.m_fresh = false;
            AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(entity);
            if (!staging.m_ordered) {
                if (overlay) overlay->clear(OverlaySource::Staging);
                return;
            }
            place = staging.transformAt(place);
            if (!staging.busy()) staging.m_settled = true;
            staging.write(overlay ? *overlay : registry.add<AnimationOverlay>(entity));
        });
    }

    void addStagingSystem(World& world) {
        world.addSystem(SystemPhase::Update, "staging",
                        [](World& w, float dt) { updateStaging(w.registry(), dt); });
    }

} // namespace mge
