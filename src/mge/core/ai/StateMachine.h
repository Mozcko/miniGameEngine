#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

// Hierarchical finite state machine (#210), headless and deterministic: states with enter/update/exit, nested
// states (a parent's transitions apply to all its children; entering a parent enters its initial child), and
// transitions checked from the innermost active state outwards, in the order they were added. Tick it from
// the Fixed phase. Context = whatever the callbacks need (an entity's components, a struct of references…).
namespace mge {

    template <typename Context> class StateMachine {
    public:
        using Action = std::function<void(Context&)>;
        using Update = std::function<void(Context&, float dt)>;
        using Condition = std::function<bool(const Context&)>;

        struct StateDesc {
            Action onEnter;
            Update onUpdate;
            Action onExit;
        };

        // Returns the state id. parent = -1 for a top-level state
        int addState(std::string name, StateDesc desc = {}, int parent = -1) {
            const int id = int(m_states.size());
            const int validParent = parent >= 0 && parent < id ? parent : -1;
            State s;
            s.name = std::move(name);
            s.desc = std::move(desc);
            s.parent = validParent;
            m_states.push_back(std::move(s));
            if (validParent < 0 && m_initial < 0) m_initial = id;
            if (validParent >= 0 && m_states[std::size_t(validParent)].initialChild < 0)
                m_states[std::size_t(validParent)].initialChild = id;
            return id;
        }
        // Top-level state entered by start() (default: the first one added)
        void setInitial(int state) { m_initial = state; }
        // Child entered when its parent is the target of a transition (default: the parent's first child)
        void setInitialChild(int parent, int child) { m_states[std::size_t(parent)].initialChild = child; }
        // Checked while `from` (or any of its descendants) is active
        void addTransition(int from, int to, Condition condition) {
            m_transitions.push_back({from, to, std::move(condition)});
        }

        // Enters the initial state (and its initial children)
        void start(Context& context) {
            m_current = -1;
            if (m_initial >= 0) enter(context, m_initial, -1);
        }
        // One tick: fires at most one transition, then updates the active states from the outermost inwards
        void update(Context& context, float dt) {
            if (m_current < 0) start(context);
            if (m_current < 0) return;
            for (int s = m_current; s >= 0 && !firedFrom(context, s); s = m_states[std::size_t(s)].parent) {}
            m_time += dt;
            std::vector<int>& chain = m_chain;
            chain.clear();
            for (int s = m_current; s >= 0; s = m_states[std::size_t(s)].parent) chain.push_back(s);
            for (auto it = chain.rbegin(); it != chain.rend(); ++it)
                if (const Update& u = m_states[std::size_t(*it)].desc.onUpdate) u(context, dt);
        }
        // Forced change (e.g. from an event): exits up to the common ancestor, enters down to `to`
        void changeState(Context& context, int to) {
            if (to < 0 || to >= int(m_states.size())) return;
            if (m_current < 0) {
                enter(context, to, -1);
                return;
            }
            const int common = commonAncestor(m_current, to);
            for (int s = m_current; s != common; s = m_states[std::size_t(s)].parent)
                if (const Action& a = m_states[std::size_t(s)].desc.onExit) a(context);
            enter(context, to, common);
        }

        int current() const { return m_current; } // Innermost active state (-1 before start)
        bool isIn(int state) const {
            for (int s = m_current; s >= 0; s = m_states[std::size_t(s)].parent)
                if (s == state) return true;
            return false;
        }
        const std::string& name(int state) const { return m_states[std::size_t(state)].name; }
        // "Alert/Chase" style path of the active states, for overlays and logs
        std::string path() const {
            std::string out;
            for (int s = m_current; s >= 0; s = m_states[std::size_t(s)].parent)
                out = out.empty() ? m_states[std::size_t(s)].name : m_states[std::size_t(s)].name + "/" + out;
            return out;
        }
        float timeInState() const { return m_time; } // Since the last transition
        int stateCount() const { return int(m_states.size()); }

    private:
        struct State {
            std::string name;
            StateDesc desc;
            int parent = -1;
            int initialChild = -1;
        };
        struct Transition {
            int from;
            int to;
            Condition condition;
        };

        bool firedFrom(Context& context, int state) {
            for (const Transition& t : m_transitions) {
                if (t.from != state || !t.condition || !t.condition(context)) continue;
                changeState(context, t.to);
                return true;
            }
            return false;
        }

        int commonAncestor(int a, int b) const {
            for (int x = a; x >= 0; x = m_states[std::size_t(x)].parent)
                for (int y = b; y >= 0; y = m_states[std::size_t(y)].parent)
                    if (x == y)
                        return x == b ? m_states[std::size_t(x)].parent : x; // Re-entering `to` itself
            return -1;
        }

        // Enters every state from below `above` down to `target`, then its initial children
        void enter(Context& context, int target, int above) {
            std::vector<int> down;
            for (int s = target; s >= 0 && s != above; s = m_states[std::size_t(s)].parent) down.push_back(s);
            for (auto it = down.rbegin(); it != down.rend(); ++it)
                if (const Action& a = m_states[std::size_t(*it)].desc.onEnter) a(context);
            int leaf = target;
            for (int guard = 0; guard < 64 && m_states[std::size_t(leaf)].initialChild >= 0; ++guard) {
                leaf = m_states[std::size_t(leaf)].initialChild;
                if (const Action& a = m_states[std::size_t(leaf)].desc.onEnter) a(context);
            }
            m_current = leaf;
            m_time = 0.0f;
        }

        std::vector<State> m_states;
        std::vector<Transition> m_transitions;
        std::vector<int> m_chain;
        int m_initial = -1;
        int m_current = -1;
        float m_time = 0.0f;
    };

} // namespace mge
