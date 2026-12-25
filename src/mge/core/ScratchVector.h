#pragma once

#include <utility>
#include <vector>

namespace mge {

    // A temporary std::vector whose memory is reused (#494): it comes from a per-thread list and goes back to
    // it, emptied, at the end of the scope. Code that needs one every frame allocates only while it warms up.
    // Nested uses get different vectors.
    //
    //   ScratchVector<Entity> found;
    //   found->push_back(entity);
    //   for (Entity e : *found) ...
    template <typename T> class ScratchVector {
    public:
        ScratchVector() {
            std::vector<std::vector<T>>& idle = idleVectors();
            if (idle.empty()) return;
            m_vector = std::move(idle.back());
            idle.pop_back();
        }
        ~ScratchVector() {
            m_vector.clear();
            idleVectors().push_back(std::move(m_vector));
        }
        ScratchVector(const ScratchVector&) = delete;
        ScratchVector& operator=(const ScratchVector&) = delete;

        std::vector<T>& operator*() { return m_vector; }
        std::vector<T>* operator->() { return &m_vector; }

    private:
        static std::vector<std::vector<T>>& idleVectors() {
            thread_local std::vector<std::vector<T>> s_idle;
            return s_idle;
        }

        std::vector<T> m_vector;
    };
}
