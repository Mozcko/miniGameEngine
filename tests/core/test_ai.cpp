#include <doctest/doctest.h>

#include <mge/core/ai/BehaviorTree.h>
#include <mge/core/ai/Perception.h>
#include <mge/core/ai/StateMachine.h>

#include <string>
#include <vector>

using namespace mge;

namespace doctest {
    template <> struct StringMaker<BtStatus> {
        static String convert(BtStatus s) { return btStatusName(s); }
    };
} // namespace doctest

namespace {
    struct Log {
        std::vector<std::string> events;
        float health = 1.0f;
        bool alarm = false;
    };

    std::string join(const std::vector<std::string>& v) {
        std::string out;
        for (const std::string& s : v) out += (out.empty() ? "" : " ") + s;
        return out;
    }

    StateMachine<Log>::StateDesc logging(const std::string& name) {
        StateMachine<Log>::StateDesc d;
        d.onEnter = [name](Log& l) { l.events.push_back("+" + name); };
        d.onUpdate = [name](Log& l, float) { l.events.push_back(name); };
        d.onExit = [name](Log& l) { l.events.push_back("-" + name); };
        return d;
    }

    std::string traceString(const BehaviorTree& tree) {
        std::string out;
        for (const auto& [node, status] : tree.trace())
            out += (out.empty() ? "" : " ") + node->name() + ":" + btStatusName(status)[0];
        return out;
    }
} // namespace

TEST_CASE("StateMachine: enter/update/exit order, nested states and parent transitions (#210)") {
    StateMachine<Log> fsm;
    const int calm = fsm.addState("Calm", logging("Calm"));
    const int patrol = fsm.addState("Patrol", logging("Patrol"), calm);
    const int idle = fsm.addState("Idle", logging("Idle"), calm);
    const int alert = fsm.addState("Alert", logging("Alert"));
    const int chase = fsm.addState("Chase", logging("Chase"), alert);
    const int search = fsm.addState("Search", logging("Search"), alert);
    // Parent transition: from anywhere inside Calm
    fsm.addTransition(calm, alert, [](const Log& l) { return l.alarm; });
    fsm.addTransition(chase, search, [](const Log& l) { return !l.alarm; });
    fsm.addTransition(search, calm, [](const Log& l) { return l.health < 0.5f; });
    fsm.addTransition(patrol, idle, [&](const Log&) { return fsm.timeInState() >= 1.0f; });

    Log log;
    fsm.start(log);
    CHECK(join(log.events) == "+Calm +Patrol");
    CHECK(fsm.current() == patrol);
    CHECK(fsm.isIn(calm));
    CHECK(fsm.path() == "Calm/Patrol");
    log.events.clear();
    fsm.update(log, 0.5f);
    CHECK(join(log.events) == "Calm Patrol"); // Outermost first
    log.events.clear();
    fsm.update(log, 0.6f);
    fsm.update(log, 0.1f); // timeInState ≥ 1: Patrol → Idle (siblings: Calm stays)
    CHECK(join(log.events) == "Calm Patrol -Patrol +Idle Calm Idle");
    CHECK(fsm.current() == idle);
    log.events.clear();
    log.alarm = true;
    fsm.update(log, 0.1f);
    CHECK(join(log.events) == "-Idle -Calm +Alert +Chase Alert Chase"); // Alert enters its first child
    CHECK(fsm.path() == "Alert/Chase");
    log.events.clear();
    log.alarm = false;
    fsm.update(log, 0.1f);
    CHECK(fsm.current() == search);
    CHECK(join(log.events) == "-Chase +Search Alert Search");
    log.health = 0.2f;
    fsm.update(log, 0.1f);
    CHECK(fsm.current() == patrol); // Calm's initial child
    // Forced change and re-entering the same state
    log.events.clear();
    fsm.changeState(log, patrol);
    CHECK(join(log.events) == "-Patrol +Patrol");
    fsm.setInitialChild(alert, search);
    fsm.changeState(log, alert);
    CHECK(fsm.current() == search);
    CHECK(fsm.stateCount() == 6);
}

TEST_CASE("BehaviorTree: sequence and selector order, running children resume (#210)") {
    Blackboard bb;
    int steps = 0;
    auto shoot = [](BtContext& c) {
        c.blackboard.set("shots", c.blackboard.get<int>("shots") + 1);
        return BtStatus::Success;
    };
    auto walk = [&](BtContext&) { return ++steps < 3 ? BtStatus::Running : BtStatus::Success; };
    BehaviorTree tree(
        bt::selector("root", bt::sequence("attack", bt::isTrue("seesPlayer"), bt::action("shoot", shoot)),
                     bt::sequence("patrol", bt::action("walk", walk), bt::wait("look", 0.5f))));
    tree.setTracing(true);
    CHECK(tree.tick(bb, 0.25f) == BtStatus::Running);
    CHECK(traceString(tree) == "seesPlayer:F attack:F walk:R patrol:R root:R");
    CHECK(tree.runningPath() == "root>patrol>walk");
    tree.tick(bb, 0.25f); // walk resumes directly (selector and sequence remember the running child)
    CHECK(traceString(tree) == "walk:R patrol:R root:R");
    tree.tick(bb, 0.25f);
    CHECK(traceString(tree) == "walk:S look:R patrol:R root:R");
    CHECK(tree.tick(bb, 0.25f) == BtStatus::Success); // look: 0.5 s
    // Next tick starts over from the first child
    bb.set("seesPlayer", true);
    CHECK(tree.tick(bb, 0.25f) == BtStatus::Success);
    CHECK(traceString(tree) == "seesPlayer:S shoot:S attack:S root:S");
    CHECK(bb.get<int>("shots") == 1);
}

TEST_CASE("BehaviorTree: reactive selector interrupts, decorators and parallel (#210)") {
    Blackboard bb;
    auto running = [](BtContext&) { return BtStatus::Running; };
    BehaviorTree tree(
        bt::reactiveSelector("root",
                             bt::guard(
                                 "danger", [](BtContext& c) { return c.blackboard.get<bool>("danger"); },
                                 bt::action("flee", running)),
                             bt::timeout(bt::action("work", running), 1.0f)));
    CHECK(tree.tick(bb, 0.4f) == BtStatus::Running);
    CHECK(tree.runningPath() == "root>timeout>work");
    bb.set("danger", true);
    tree.tick(bb, 0.4f);
    CHECK(tree.runningPath() == "root>danger>flee"); // Work was aborted
    bb.set("danger", false);
    tree.tick(bb, 0.4f);
    tree.tick(bb, 0.4f);
    CHECK(tree.tick(bb, 0.4f) == BtStatus::Failure); // Work timed out (fresh timer after the abort)

    // Inverter, succeeder, repeat, cooldown
    Blackboard b2;
    int count = 0;
    auto counter = [&](BtContext&) {
        ++count;
        return BtStatus::Success;
    };
    BehaviorTree rep(bt::repeat(bt::action("count", counter), 3));
    CHECK(rep.tick(b2, 0.1f) == BtStatus::Running);
    CHECK(rep.tick(b2, 0.1f) == BtStatus::Running);
    CHECK(rep.tick(b2, 0.1f) == BtStatus::Success);
    CHECK(count == 3);
    BehaviorTree cool(bt::cooldown(bt::action("count", counter), 0.3f));
    CHECK(cool.tick(b2, 0.1f) == BtStatus::Success);
    CHECK(cool.tick(b2, 0.1f) == BtStatus::Failure);
    CHECK(cool.tick(b2, 0.1f) == BtStatus::Failure);
    CHECK(cool.tick(b2, 0.1f) == BtStatus::Failure);
    CHECK(cool.tick(b2, 0.1f) == BtStatus::Success);
    BehaviorTree inv(bt::inverter(bt::condition("no", [](BtContext&) { return false; })));
    CHECK(inv.tick(b2, 0.1f) == BtStatus::Success);
    BehaviorTree succ(bt::succeeder(bt::condition("no", [](BtContext&) { return false; })));
    CHECK(succ.tick(b2, 0.1f) == BtStatus::Success);

    // Parallel: RequireAll waits for both, a finished child is not ticked again
    int aTicks = 0;
    auto quick = [&](BtContext&) {
        ++aTicks;
        return BtStatus::Success;
    };
    BehaviorTree par(bt::parallel("both", BtParallelPolicy::RequireAll, bt::action("quick", quick),
                                  bt::wait("slow", 0.3f)));
    CHECK(par.tick(b2, 0.1f) == BtStatus::Running);
    CHECK(par.tick(b2, 0.1f) == BtStatus::Running);
    CHECK(par.tick(b2, 0.1f) == BtStatus::Success);
    CHECK(aTicks == 1);
    BehaviorTree any(bt::parallel("any", BtParallelPolicy::RequireOne, bt::wait("slow", 1.0f),
                                  bt::condition("yes", [](BtContext&) { return true; })));
    CHECK(any.tick(b2, 0.1f) == BtStatus::Success);
    CHECK_FALSE(any.root()->child(0)->running()); // The slow branch was aborted
    any.reset(b2);
}

TEST_CASE("Blackboard: typed values with fallbacks (#210)") {
    Blackboard bb;
    bb.set("speed", 2.5f);
    bb.set("target", glm::vec3(1, 2, 3));
    bb.set("name", std::string("guard"));
    CHECK(bb.get<float>("speed") == 2.5f);
    CHECK(bb.get<int>("speed", -1) == -1); // Wrong type → fallback
    CHECK(bb.holds<glm::vec3>("target"));
    CHECK(bb.get<glm::vec3>("target") == glm::vec3(1, 2, 3));
    CHECK(bb.get<std::string>("name") == "guard");
    CHECK(bb.get<bool>("missing", true));
    bb.erase("speed");
    CHECK_FALSE(bb.has("speed"));
    CHECK(bb.size() == 2);
}

TEST_CASE("Perception: sight cone, occluders, hearing and memory (#210)") {
    Perception eyes;
    eyes.settings.sight.range = 10.0f;
    eyes.settings.sight.fovDegrees = 90.0f;
    eyes.settings.memorySeconds = 2.0f;
    const glm::vec3 eye(0.0f);
    const glm::vec3 forward(0.0f, 0.0f, -1.0f);
    const Entity player{1, 0}, rat{2, 0};
    CHECK(inSightCone(eye, forward, {0.0f, 0.0f, -5.0f}, eyes.settings.sight));
    CHECK(inSightCone(eye, forward, {3.0f, 0.0f, -5.0f}, eyes.settings.sight));
    CHECK_FALSE(inSightCone(eye, forward, {6.0f, 0.0f, -5.0f}, eyes.settings.sight));  // > 45° off
    CHECK_FALSE(inSightCone(eye, forward, {0.0f, 0.0f, 5.0f}, eyes.settings.sight));   // Behind
    CHECK(inSightCone(eye, forward, {0.0f, 0.0f, 1.0f}, eyes.settings.sight));         // Close range
    CHECK_FALSE(inSightCone(eye, forward, {0.0f, 0.0f, -11.0f}, eyes.settings.sight)); // Too far
    const std::vector<glm::vec3> cone = sightConeOutline(eye, forward, eyes.settings.sight, 4);
    REQUIRE(cone.size() == 7);
    CHECK(glm::distance(cone[3], glm::vec3(0, 0, -10)) < 1e-4f); // Middle of the arc straight ahead

    // A wall at z = -3 blocks everything beyond it
    const LineOfSight wall = [](const glm::vec3& a, const glm::vec3& b) {
        return !(a.z > -3.0f && b.z < -3.0f);
    };
    eyes.update(eye, forward, {{player, {0.0f, 0.0f, -5.0f}}}, {}, wall, 0.1f);
    CHECK_FALSE(eyes.seesAnything());
    eyes.update(eye, forward, {{player, {0.0f, 0.0f, -2.0f}}}, {}, wall, 0.1f);
    REQUIRE(eyes.find(player));
    CHECK(eyes.find(player)->visible);
    CHECK(eyes.find(player)->lastKnownPosition == glm::vec3(0, 0, -2));
    // Player walks behind the wall: no longer visible, last known position kept
    eyes.update(eye, forward, {{player, {0.0f, 0.0f, -6.0f}}}, {}, wall, 0.1f);
    CHECK_FALSE(eyes.find(player)->visible);
    CHECK(eyes.find(player)->lastKnownPosition == glm::vec3(0, 0, -2));
    // A noise behind the agent is heard (no line of sight needed) and updates the position
    eyes.update(eye, forward, {}, {{{0.0f, 0.0f, 4.0f}, 6.0f, rat}}, wall, 0.1f);
    REQUIRE(eyes.find(rat));
    CHECK(eyes.find(rat)->heard);
    CHECK_FALSE(eyes.find(rat)->everSeen);
    CHECK(eyes.best()->entity == rat); // Most recently sensed
    eyes.update(eye, forward, {}, {{{0.0f, 0.0f, 9.0f}, 6.0f, rat}}, wall, 0.1f);
    CHECK_FALSE(eyes.find(rat)->heard); // Out of earshot
    // Memory fades
    for (int i = 0; i < 25; ++i) eyes.update(eye, forward, {}, {}, wall, 0.1f);
    CHECK(eyes.memory().empty());
    CHECK(eyes.best() == nullptr);
}

TEST_CASE("Utility AI: compensated scores pick the best option deterministically (#210)") {
    struct Colonist {
        float hunger;
        float tiredness;
        float foodNearby;
    };
    std::vector<UtilityOption<Colonist>> options = {
        {"eat",
         1.0f,
         {[](const Colonist& c) { return c.hunger; }, [](const Colonist& c) { return c.foodNearby; }}},
        {"sleep", 1.0f, {[](const Colonist& c) { return c.tiredness; }}},
        {"work", 0.4f, {[](const Colonist&) { return 1.0f; }}},
    };
    std::vector<float> scores;
    CHECK(chooseUtility(options, Colonist{0.9f, 0.3f, 1.0f}, &scores) == 0);
    CHECK(scores.size() == 3);
    CHECK(chooseUtility(options, Colonist{0.9f, 0.3f, 0.0f}) == 2); // No food: work
    CHECK(chooseUtility(options, Colonist{0.1f, 0.95f, 1.0f}) == 1);
    CHECK(utilityScore({}) == 0.0f);
    CHECK(utilityScore({1.0f, 1.0f}) == doctest::Approx(1.0f));
    CHECK(utilityScore({0.5f, 0.5f}) > 0.25f); // Compensated
    CHECK(utilityScore({0.5f}, 2.0f) == doctest::Approx(1.0f));
}
