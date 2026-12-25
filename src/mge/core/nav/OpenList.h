#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// The open list of the grid searches (#498), internal to mge_core. Entries come out exactly as from a
// priority queue sorted by f, then h, then position, so the paths don't depend on it; it is just several
// times faster.
//
// The bits of non-negative floats sort like the numbers. f is split into buckets of 2^n consecutive floats:
// entries of later buckets wait unsorted, and are sorted only when the search gets to their bucket, without
// those that were replaced by a better one in the meantime. What is pushed into the current bucket goes to a
// small heap, or straight back to the search when it is the next one (the usual case in open terrain).
namespace mge::nav_detail {

    class OpenList {
    public:
        // Empties the list. Positions must be below 2^positionBits (1–32); firstF is the f of the first
        // entry.
        void reset(float firstF, int positionBits);

        void push(float f, float h, std::uint32_t position) {
            const std::uint32_t offset = bitsOf(f) - m_base; // Below the base it wraps around: a huge number
            const std::uint32_t bucket = offset >> m_fBits;
            if (bucket == m_current) {
                std::uint64_t key = keyOf(offset, bitsOf(h), position);
                if (key < m_last) std::swap(key, m_last);
                if (key != kNone) pushHeap(m_heap, key);
            } else if (bucket > m_current && bucket < kBuckets) {
                if (m_waitingCount == m_waiting.size()) m_waiting.resize(m_waiting.size() * 2 + 1024);
                m_waiting[m_waitingCount] = {keyOf(offset, bitsOf(h), position), m_buckets[bucket]};
                m_buckets[bucket] = ++m_waitingCount;
                m_bucketsEnd = std::max(m_bucketsEnd, bucket + 1);
            } else {
                pushFar({(static_cast<std::uint64_t>(bitsOf(f)) << 32) | bitsOf(h), position});
            }
        }

        // Takes the first entry out; false when the list is empty. isCurrent(f, h, position) says whether an
        // entry still counts: the search has not found a better way to its cell since. Those that don't may
        // come out or not, so the search has to skip them.
        template <typename IsCurrent> bool pop(std::uint32_t& position, const IsCurrent& isCurrent) {
            for (;;) {
                // Before the current bucket: only when a step costs less than h expects (cell costs below 1)
                if (!m_far.empty() && farF() < currentStart()) {
                    position = popFar().position;
                    return true;
                }
                const std::uint64_t sorted = m_sortedCount == 0 ? kNone : m_sorted[m_sortedCount - 1];
                const std::uint64_t heap = m_heap.empty() ? kNone : m_heap.front();
                const std::uint64_t first = std::min(std::min(sorted, heap), m_last);
                if (first != kNone) {
                    if (first == m_last) {
                        m_last = kNone;
                    } else if (first == sorted) {
                        m_sortedCount--;
                    } else {
                        popHeap(m_heap);
                    }
                    position = static_cast<std::uint32_t>(first & m_positionMask);
                    return true;
                }
                if (!nextBucket()) return false;
                sortCurrent(isCurrent);
            }
        }

        std::size_t memoryBytes() const {
            return m_buckets.capacity() * sizeof(std::uint32_t) + m_waiting.capacity() * sizeof(Waiting) +
                   m_far.capacity() * sizeof(Far) +
                   (m_sorted.capacity() + m_scratch.capacity() + m_heap.capacity()) * sizeof(std::uint64_t);
        }

    private:
        static constexpr std::uint32_t kBuckets = 4096;
        static constexpr int kHBits = 31; // Of a float without its sign
        static constexpr std::uint64_t kNone = ~std::uint64_t{0};

        struct Waiting {
            std::uint64_t key;
            std::uint32_t next; // Next entry of the same bucket: index + 1, 0 at the end
        };
        // Outside the buckets: sorted by the bits of f and h, then the position
        struct Far {
            std::uint64_t order;
            std::uint32_t position;
        };

        static std::uint32_t bitsOf(float value) {
            std::uint32_t bits;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        }
        static float floatOf(std::uint32_t bits) {
            float value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        // f inside its bucket | h | position: sorts the entries of a bucket
        std::uint64_t keyOf(std::uint32_t offset, std::uint32_t h, std::uint32_t position) const {
            const std::uint64_t f = offset & ((1u << m_fBits) - 1u);
            return (f << (kHBits + m_positionBits)) | (static_cast<std::uint64_t>(h) << m_positionBits) |
                   position;
        }
        std::uint32_t currentStart() const { return m_base + (m_current << m_fBits); }
        std::uint32_t farF() const { return static_cast<std::uint32_t>(m_far.front().order >> 32); }

        // Moves on to the next bucket with entries; false when there are none left
        bool nextBucket();
        template <typename IsCurrent> void sortCurrent(const IsCurrent& isCurrent) {
            const std::uint32_t start = currentStart();
            std::size_t count = 0;
            for (std::uint32_t i = m_buckets[m_current]; i != 0; i = m_waiting[i - 1].next) {
                const std::uint64_t key = m_waiting[i - 1].key;
                const float f = floatOf(start + static_cast<std::uint32_t>(key >> (kHBits + m_positionBits)));
                const float h = floatOf(static_cast<std::uint32_t>(key >> m_positionBits) & 0x7fffffffu);
                if (count == m_sorted.size()) m_sorted.resize(count * 2 + 64);
                m_sorted[count] = key; // Without a branch: about half of them don't count any more
                count += isCurrent(f, h, static_cast<std::uint32_t>(key & m_positionMask)) ? 1u : 0u;
            }
            m_buckets[m_current] = 0;
            m_sortedCount = count;
            sortDescending();
        }

        void sortDescending();
        static void pushHeap(std::vector<std::uint64_t>& heap, std::uint64_t key);
        static void popHeap(std::vector<std::uint64_t>& heap);
        void pushFar(Far entry);
        Far popFar();

        int m_positionBits = 1;
        int m_fBits = 1;
        std::uint64_t m_positionMask = 1;
        std::uint32_t m_base = 0;             // Bits of the lowest f in the first bucket
        std::uint32_t m_current = 0;          // The bucket the entries come from
        std::uint32_t m_bucketsEnd = 0;       // After the last bucket in use
        std::uint32_t m_waitingCount = 0;     // Entries of m_waiting in use
        std::vector<std::uint32_t> m_buckets; // Their first waiting entry: index + 1, 0 when empty
        std::vector<Waiting> m_waiting;
        // The current bucket: what waited in it (the first at the back), what was pushed since and, apart
        // from those, the best of the last ones pushed
        std::vector<std::uint64_t> m_sorted;
        std::size_t m_sortedCount = 0;
        std::vector<std::uint64_t> m_heap;
        std::uint64_t m_last = kNone;
        std::vector<std::uint64_t> m_scratch;
        std::vector<Far> m_far; // A heap: before the current bucket or after the last one
    };

} // namespace mge::nav_detail
