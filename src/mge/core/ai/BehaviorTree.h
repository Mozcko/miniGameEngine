#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Behaviour trees (#210), headless and deterministic: composites (sequence, selector, parallel), decorators
// (inverter, succeeder, repeat, cooldown, timeout, condition guard), leaves (actions, conditions, wait) and a
// typed blackboard. Tick once per Fixed step. Build trees with the bt:: functions:
//   BehaviorTree tree(bt::selector("root",
//       bt::sequence("attack", bt::condition("seesPlayer", seesPlayer), bt::action("shoot", shoot)),
//       bt::action("patrol", patrol)));
namespace mge {

    enum class BtStatus : std::uint8_t {
        Success,
        Failure,
        Running
    };

    // Named values shared by the nodes of a tree (and the game)
    class Blackboard {
    public:
        using Value = std::variant<bool, int, float, glm::vec3, std::string>;

        template <typename T> void set(const std::string& key, T value) {
            m_values[key] = Value(std::move(value));
        }
        template <typename T> T get(const std::string& key, T fallback = T{}) const {
            const auto it = m_values.find(key);
            if (it == m_values.end()) return fallback;
            if (const T* v = std::get_if<T>(&it->second)) return *v;
            return fallback;
        }
        template <typename T> bool holds(const std::string& key) const {
            const auto it = m_values.find(key);
            return it != m_values.end() && std::holds_alternative<T>(it->second);
        }
        bool has(const std::string& key) const { return m_values.count(key) != 0; }
        void erase(const std::string& key) { m_values.erase(key); }
        void clear() { m_values.clear(); }
        std::size_t size() const { return m_values.size(); }

    private:
        std::map<std::string, Value, std::less<>> m_values;
    };

    struct BtContext {
        Blackboard& blackboard;
        float dt = 0.0f;
        void* user = nullptr; // The game's own data (cast back in its callbacks)
    };

    class BtNode {
    public:
        explicit BtNode(std::string name) : m_name(std::move(name)) {}
        virtual ~BtNode() = default;
        BtNode(const BtNode&) = delete;
        BtNode& operator=(const BtNode&) = delete;

        BtStatus tick(BtContext& context);
        // Abandons a running node (and its running children): called when a parent stops ticking it
        void abort(BtContext& context);
        const std::string& name() const { return m_name; }
        BtStatus lastStatus() const { return m_last; }
        bool running() const { return m_last == BtStatus::Running; }
        virtual std::size_t childCount() const { return 0; }
        virtual BtNode* child(std::size_t) { return nullptr; }

        // Every tick appends (node, status) here when set (debug overlay, tests)
        std::vector<std::pair<const BtNode*, BtStatus>>* trace = nullptr;

    protected:
        virtual BtStatus onTick(BtContext& context) = 0;
        virtual void onAbort(BtContext&) {}

    private:
        std::string m_name;
        BtStatus m_last = BtStatus::Failure;
    };

    using BtNodePtr = std::unique_ptr<BtNode>;
    using BtAction = std::function<BtStatus(BtContext&)>;
    using BtCondition = std::function<bool(BtContext&)>;

    enum class BtParallelPolicy : std::uint8_t {
        RequireAll, // Success when all succeed, failure as soon as one fails
        RequireOne, // Success as soon as one succeeds, failure when all fail
    };

    namespace bt {
        // Children in order until one fails (Running resumes from the running child)
        BtNodePtr sequence(std::string name, std::vector<BtNodePtr> children);
        // Children in order until one succeeds (Running resumes from the running child)
        BtNodePtr selector(std::string name, std::vector<BtNodePtr> children);
        // Like selector, but re-checks earlier children every tick (higher priorities interrupt a running
        // one)
        BtNodePtr reactiveSelector(std::string name, std::vector<BtNodePtr> children);
        // Ticks every child each tick
        BtNodePtr parallel(std::string name, BtParallelPolicy policy, std::vector<BtNodePtr> children);

        BtNodePtr inverter(BtNodePtr child);
        BtNodePtr succeeder(BtNodePtr child); // Failure → Success
        // Repeats the child `times` successes (≤ 0 = forever); fails when the child fails
        BtNodePtr repeat(BtNodePtr child, int times);
        // After the child finishes, fails for `seconds` without ticking it
        BtNodePtr cooldown(BtNodePtr child, float seconds);
        // Fails (aborting the child) if it is still running after `seconds`
        BtNodePtr timeout(BtNodePtr child, float seconds);
        // Ticks the child only while the condition holds (aborts it when it stops holding)
        BtNodePtr guard(std::string name, BtCondition condition, BtNodePtr child);

        BtNodePtr action(std::string name, BtAction action);
        BtNodePtr condition(std::string name, BtCondition condition);
        BtNodePtr wait(std::string name, float seconds); // Running for `seconds`, then Success
        // Success when the blackboard bool `key` is true
        BtNodePtr isTrue(std::string key);

        // Variadic forms: bt::sequence("attack", bt::isTrue("seesPlayer"), bt::action("shoot", shoot))
        template <typename... Nodes> std::vector<BtNodePtr> children(Nodes... nodes) {
            std::vector<BtNodePtr> v;
            v.reserve(sizeof...(nodes));
            (v.push_back(std::move(nodes)), ...);
            return v;
        }
        template <typename... Nodes> BtNodePtr sequence(std::string name, BtNodePtr first, Nodes... rest) {
            return sequence(std::move(name), children(std::move(first), std::move(rest)...));
        }
        template <typename... Nodes> BtNodePtr selector(std::string name, BtNodePtr first, Nodes... rest) {
            return selector(std::move(name), children(std::move(first), std::move(rest)...));
        }
        template <typename... Nodes>
        BtNodePtr reactiveSelector(std::string name, BtNodePtr first, Nodes... rest) {
            return reactiveSelector(std::move(name), children(std::move(first), std::move(rest)...));
        }
        template <typename... Nodes>
        BtNodePtr parallel(std::string name, BtParallelPolicy policy, BtNodePtr first, Nodes... rest) {
            return parallel(std::move(name), policy, children(std::move(first), std::move(rest)...));
        }
    } // namespace bt

    class BehaviorTree {
    public:
        BehaviorTree() = default;
        explicit BehaviorTree(BtNodePtr root);

        BtStatus tick(Blackboard& blackboard, float dt, void* user = nullptr);
        // Aborts anything running (e.g. when the agent dies)
        void reset(Blackboard& blackboard);

        // Records (node, status) of every node ticked in the last tick()
        void setTracing(bool on);
        const std::vector<std::pair<const BtNode*, BtStatus>>& trace() const { return m_trace; }
        // "patrol>walk" — names of the running nodes from the root
        std::string runningPath() const;
        BtNode* root() { return m_root.get(); }

    private:
        BtNodePtr m_root;
        std::vector<std::pair<const BtNode*, BtStatus>> m_trace;
    };

    const char* btStatusName(BtStatus status);

} // namespace mge
