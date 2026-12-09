#include <mge/core/ai/BehaviorTree.h>

#include <algorithm>
#include <functional>
#include <utility>

namespace mge {

    BtStatus BtNode::tick(BtContext& context) {
        m_last = onTick(context);
        if (trace) trace->emplace_back(this, m_last);
        return m_last;
    }

    void BtNode::abort(BtContext& context) {
        if (m_last != BtStatus::Running) return;
        onAbort(context);
        m_last = BtStatus::Failure;
    }

    namespace {
        class Composite : public BtNode {
        public:
            Composite(std::string name, std::vector<BtNodePtr> children)
                : BtNode(std::move(name)), m_children(std::move(children)) {}
            std::size_t childCount() const override { return m_children.size(); }
            BtNode* child(std::size_t i) override { return m_children[i].get(); }

        protected:
            void abortFrom(BtContext& context, std::size_t first) {
                for (std::size_t i = first; i < m_children.size(); ++i) m_children[i]->abort(context);
            }
            void onAbort(BtContext& context) override {
                abortFrom(context, 0);
                m_index = 0;
            }
            std::vector<BtNodePtr> m_children;
            std::size_t m_index = 0; // Child to resume from
        };

        class Sequence final : public Composite {
        public:
            using Composite::Composite;

        protected:
            BtStatus onTick(BtContext& context) override {
                for (std::size_t i = m_index; i < m_children.size(); ++i) {
                    const BtStatus s = m_children[i]->tick(context);
                    if (s == BtStatus::Running) {
                        m_index = i;
                        return s;
                    }
                    if (s == BtStatus::Failure) {
                        m_index = 0;
                        return s;
                    }
                }
                m_index = 0;
                return BtStatus::Success;
            }
        };

        class Selector final : public Composite {
        public:
            using Composite::Composite;

        protected:
            BtStatus onTick(BtContext& context) override {
                for (std::size_t i = m_index; i < m_children.size(); ++i) {
                    const BtStatus s = m_children[i]->tick(context);
                    if (s == BtStatus::Running) {
                        m_index = i;
                        return s;
                    }
                    if (s == BtStatus::Success) {
                        m_index = 0;
                        return s;
                    }
                }
                m_index = 0;
                return BtStatus::Failure;
            }
        };

        class ReactiveSelector final : public Composite {
        public:
            using Composite::Composite;

        protected:
            BtStatus onTick(BtContext& context) override {
                for (std::size_t i = 0; i < m_children.size(); ++i) {
                    const BtStatus s = m_children[i]->tick(context);
                    if (s != BtStatus::Failure) {
                        abortFrom(context, i + 1); // A higher priority took over
                        return s;
                    }
                }
                return BtStatus::Failure;
            }
        };

        class Parallel final : public Composite {
        public:
            Parallel(std::string name, BtParallelPolicy policy, std::vector<BtNodePtr> children)
                : Composite(std::move(name), std::move(children)), m_policy(policy),
                  m_done(m_children.size(), BtStatus::Running) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                std::size_t successes = 0, failures = 0;
                for (std::size_t i = 0; i < m_children.size(); ++i) {
                    if (m_done[i] == BtStatus::Running) m_done[i] = m_children[i]->tick(context);
                    successes += m_done[i] == BtStatus::Success ? 1 : 0;
                    failures += m_done[i] == BtStatus::Failure ? 1 : 0;
                }
                BtStatus result = BtStatus::Running;
                if (m_policy == BtParallelPolicy::RequireAll) {
                    if (failures > 0)
                        result = BtStatus::Failure;
                    else if (successes == m_children.size())
                        result = BtStatus::Success;
                } else {
                    if (successes > 0)
                        result = BtStatus::Success;
                    else if (failures == m_children.size())
                        result = BtStatus::Failure;
                }
                if (result != BtStatus::Running) finish(context);
                return result;
            }
            void onAbort(BtContext& context) override { finish(context); }

        private:
            void finish(BtContext& context) {
                abortFrom(context, 0);
                std::fill(m_done.begin(), m_done.end(), BtStatus::Running);
            }
            BtParallelPolicy m_policy;
            std::vector<BtStatus> m_done;
        };

        class Decorator : public BtNode {
        public:
            Decorator(std::string name, BtNodePtr child)
                : BtNode(std::move(name)), m_child(std::move(child)) {}
            std::size_t childCount() const override { return m_child ? 1 : 0; }
            BtNode* child(std::size_t) override { return m_child.get(); }

        protected:
            void onAbort(BtContext& context) override {
                if (m_child) m_child->abort(context);
            }
            BtNodePtr m_child;
        };

        class Inverter final : public Decorator {
        public:
            using Decorator::Decorator;

        protected:
            BtStatus onTick(BtContext& context) override {
                const BtStatus s = m_child->tick(context);
                if (s == BtStatus::Running) return s;
                return s == BtStatus::Success ? BtStatus::Failure : BtStatus::Success;
            }
        };

        class Succeeder final : public Decorator {
        public:
            using Decorator::Decorator;

        protected:
            BtStatus onTick(BtContext& context) override {
                const BtStatus s = m_child->tick(context);
                return s == BtStatus::Running ? s : BtStatus::Success;
            }
        };

        class Repeat final : public Decorator {
        public:
            Repeat(BtNodePtr child, int times) : Decorator("repeat", std::move(child)), m_times(times) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                const BtStatus s = m_child->tick(context);
                if (s == BtStatus::Running) return s;
                if (s == BtStatus::Failure) {
                    m_count = 0;
                    return s;
                }
                if (m_times > 0 && ++m_count >= m_times) {
                    m_count = 0;
                    return BtStatus::Success;
                }
                return BtStatus::Running;
            }
            void onAbort(BtContext& context) override {
                Decorator::onAbort(context);
                m_count = 0;
            }

        private:
            int m_times;
            int m_count = 0;
        };

        class Cooldown final : public Decorator {
        public:
            Cooldown(BtNodePtr child, float seconds)
                : Decorator("cooldown", std::move(child)), m_seconds(seconds) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                if (m_remaining > 1e-5f) {
                    m_remaining -= context.dt;
                    return BtStatus::Failure;
                }
                const BtStatus s = m_child->tick(context);
                if (s != BtStatus::Running) m_remaining = m_seconds;
                return s;
            }

        private:
            float m_seconds;
            float m_remaining = 0.0f;
        };

        class Timeout final : public Decorator {
        public:
            Timeout(BtNodePtr child, float seconds)
                : Decorator("timeout", std::move(child)), m_seconds(seconds) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                m_elapsed += context.dt;
                const BtStatus s = m_child->tick(context);
                if (s != BtStatus::Running) {
                    m_elapsed = 0.0f;
                    return s;
                }
                if (m_elapsed >= m_seconds) {
                    m_child->abort(context);
                    m_elapsed = 0.0f;
                    return BtStatus::Failure;
                }
                return s;
            }
            void onAbort(BtContext& context) override {
                Decorator::onAbort(context);
                m_elapsed = 0.0f;
            }

        private:
            float m_seconds;
            float m_elapsed = 0.0f;
        };

        class Guard final : public Decorator {
        public:
            Guard(std::string name, BtCondition condition, BtNodePtr child)
                : Decorator(std::move(name), std::move(child)), m_condition(std::move(condition)) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                if (!m_condition || !m_condition(context)) {
                    m_child->abort(context);
                    return BtStatus::Failure;
                }
                return m_child->tick(context);
            }

        private:
            BtCondition m_condition;
        };

        class ActionNode final : public BtNode {
        public:
            ActionNode(std::string name, BtAction action)
                : BtNode(std::move(name)), m_action(std::move(action)) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                return m_action ? m_action(context) : BtStatus::Failure;
            }

        private:
            BtAction m_action;
        };

        class ConditionNode final : public BtNode {
        public:
            ConditionNode(std::string name, BtCondition condition)
                : BtNode(std::move(name)), m_condition(std::move(condition)) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                return m_condition && m_condition(context) ? BtStatus::Success : BtStatus::Failure;
            }

        private:
            BtCondition m_condition;
        };

        class Wait final : public BtNode {
        public:
            Wait(std::string name, float seconds) : BtNode(std::move(name)), m_seconds(seconds) {}

        protected:
            BtStatus onTick(BtContext& context) override {
                m_elapsed += context.dt;
                if (m_elapsed + 1e-6f >= m_seconds) {
                    m_elapsed = 0.0f;
                    return BtStatus::Success;
                }
                return BtStatus::Running;
            }
            void onAbort(BtContext&) override { m_elapsed = 0.0f; }

        private:
            float m_seconds;
            float m_elapsed = 0.0f;
        };

        void forEachNode(BtNode* node, const std::function<void(BtNode&)>& fn) {
            if (!node) return;
            fn(*node);
            for (std::size_t i = 0; i < node->childCount(); ++i) forEachNode(node->child(i), fn);
        }
    } // namespace

    namespace bt {
        BtNodePtr sequence(std::string name, std::vector<BtNodePtr> children) {
            return std::make_unique<Sequence>(std::move(name), std::move(children));
        }
        BtNodePtr selector(std::string name, std::vector<BtNodePtr> children) {
            return std::make_unique<Selector>(std::move(name), std::move(children));
        }
        BtNodePtr reactiveSelector(std::string name, std::vector<BtNodePtr> children) {
            return std::make_unique<ReactiveSelector>(std::move(name), std::move(children));
        }
        BtNodePtr parallel(std::string name, BtParallelPolicy policy, std::vector<BtNodePtr> children) {
            return std::make_unique<Parallel>(std::move(name), policy, std::move(children));
        }
        BtNodePtr inverter(BtNodePtr child) {
            return std::make_unique<Inverter>("not", std::move(child));
        }
        BtNodePtr succeeder(BtNodePtr child) {
            return std::make_unique<Succeeder>("succeed", std::move(child));
        }
        BtNodePtr repeat(BtNodePtr child, int times) {
            return std::make_unique<Repeat>(std::move(child), times);
        }
        BtNodePtr cooldown(BtNodePtr child, float seconds) {
            return std::make_unique<Cooldown>(std::move(child), seconds);
        }
        BtNodePtr timeout(BtNodePtr child, float seconds) {
            return std::make_unique<Timeout>(std::move(child), seconds);
        }
        BtNodePtr guard(std::string name, BtCondition condition, BtNodePtr child) {
            return std::make_unique<Guard>(std::move(name), std::move(condition), std::move(child));
        }
        BtNodePtr action(std::string name, BtAction action) {
            return std::make_unique<ActionNode>(std::move(name), std::move(action));
        }
        BtNodePtr condition(std::string name, BtCondition condition) {
            return std::make_unique<ConditionNode>(std::move(name), std::move(condition));
        }
        BtNodePtr wait(std::string name, float seconds) {
            return std::make_unique<Wait>(std::move(name), seconds);
        }
        BtNodePtr isTrue(std::string key) {
            std::string name = key;
            return condition(std::move(name), [key = std::move(key)](BtContext& c) {
                return c.blackboard.get<bool>(key, false);
            });
        }
    } // namespace bt

    BehaviorTree::BehaviorTree(BtNodePtr root) : m_root(std::move(root)) {}

    BtStatus BehaviorTree::tick(Blackboard& blackboard, float dt, void* user) {
        m_trace.clear();
        if (!m_root) return BtStatus::Failure;
        BtContext context{blackboard, dt, user};
        return m_root->tick(context);
    }

    void BehaviorTree::reset(Blackboard& blackboard) {
        if (!m_root) return;
        BtContext context{blackboard, 0.0f, nullptr};
        m_root->abort(context);
    }

    void BehaviorTree::setTracing(bool on) {
        forEachNode(m_root.get(), [this, on](BtNode& n) { n.trace = on ? &m_trace : nullptr; });
    }

    std::string BehaviorTree::runningPath() const {
        std::string path;
        const BtNode* node = m_root.get();
        while (node && node->running()) {
            if (!path.empty()) path += '>';
            path += node->name();
            const BtNode* next = nullptr;
            for (std::size_t i = 0; i < node->childCount() && !next; ++i) {
                const BtNode* c = const_cast<BtNode*>(node)->child(i);
                if (c && c->running()) next = c;
            }
            node = next;
        }
        return path;
    }

    const char* btStatusName(BtStatus status) {
        switch (status) {
        case BtStatus::Success: return "Success";
        case BtStatus::Failure: return "Failure";
        case BtStatus::Running: return "Running";
        }
        return "?";
    }

} // namespace mge
