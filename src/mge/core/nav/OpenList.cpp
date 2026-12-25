#include <mge/core/nav/OpenList.h>

#include <functional>

namespace mge::nav_detail {

    namespace {

        // The branches of a sort can't be foreseen by the processor, and are most of its time. Here the
        // comparisons become numbers instead (0 or 1), and masks, which compilers don't turn into branches
        // as they do with ?: and std::max.

        // Sorts four keys, the largest first
        void sortFour(std::uint64_t* keys) {
            const auto order = [keys](int first, int second) {
                std::uint64_t change = keys[first] ^ keys[second];
                change &= 0 - static_cast<std::uint64_t>(keys[first] < keys[second]);
                keys[first] ^= change;
                keys[second] ^= change;
            };
            order(0, 1);
            order(2, 3);
            order(0, 2);
            order(1, 3);
            order(1, 2);
        }

        // Merges a[0, count) and b[0, count): `count` keys from their fronts and as many from their backs,
        // which never gets past the end of either
        void mergeSameSize(const std::uint64_t* a, const std::uint64_t* b, std::size_t count,
                           std::uint64_t* out) {
            std::size_t front = 0; // Keys taken from a, on each side
            std::size_t back = 0;
            for (std::size_t i = 0; i < count; i++) {
                const std::uint64_t firstA = a[front];
                const std::uint64_t firstB = b[i - front];
                const std::uint64_t fromB = static_cast<std::uint64_t>(firstA < firstB);
                out[i] = firstA ^ ((firstA ^ firstB) & (0 - fromB));
                front += 1 - static_cast<std::size_t>(fromB);

                const std::uint64_t lastA = a[count - 1 - back];
                const std::uint64_t lastB = b[count - 1 - (i - back)];
                const std::uint64_t fromA = static_cast<std::uint64_t>(lastA < lastB);
                out[2 * count - 1 - i] = lastB ^ ((lastA ^ lastB) & (0 - fromA));
                back += static_cast<std::size_t>(fromA);
            }
        }

    } // namespace

    void OpenList::reset(float firstF, int positionBits) {
        m_positionBits = positionBits;
        m_positionMask = (std::uint64_t{1} << positionBits) - 1;
        m_fBits = std::min(11, 64 - kHBits - positionBits);
        m_base = bitsOf(firstF);
        m_current = 0;
        if (m_buckets.empty()) m_buckets.resize(kBuckets);
        std::fill_n(m_buckets.begin(), m_bucketsEnd, 0u);
        m_bucketsEnd = 0;
        m_waitingCount = 0;
        m_sortedCount = 0;
        m_heap.clear();
        m_last = kNone;
        m_far.clear();
    }

    bool OpenList::nextBucket() {
        do {
            m_current++;
        } while (m_current < m_bucketsEnd && m_buckets[m_current] == 0);
        if (m_current < m_bucketsEnd) return true;

        // All the buckets are done: start over with new ones for the entries that were too far away
        m_current = 0;
        m_bucketsEnd = 0;
        m_waitingCount = 0;
        if (m_far.empty()) return false;
        m_base = farF();
        while (!m_far.empty() && ((farF() - m_base) >> m_fBits) < kBuckets) {
            const Far entry = popFar();
            push(floatOf(static_cast<std::uint32_t>(entry.order >> 32)),
                 floatOf(static_cast<std::uint32_t>(entry.order)), entry.position);
        }
        return true;
    }

    // A merge sort: two to three times as fast as std::sort for the sizes that the buckets have
    void OpenList::sortDescending() {
        const std::size_t count = m_sortedCount;
        if (count < 2) return;
        // Zeros at the end fill the last group of four, or most of the last run
        std::size_t unit = 4;
        while (unit * 8 < count) unit *= 2;
        const std::size_t padded = (count + unit - 1) / unit * unit;
        if (m_sorted.size() < padded) m_sorted.resize(padded);
        if (m_scratch.size() < m_sorted.size()) m_scratch.resize(m_sorted.size());
        std::fill(m_sorted.begin() + static_cast<std::ptrdiff_t>(count),
                  m_sorted.begin() + static_cast<std::ptrdiff_t>(padded), 0u);
        for (std::size_t i = 0; i < padded; i += 4) sortFour(m_sorted.data() + i);

        for (std::size_t run = 4; run < padded; run *= 2) {
            const std::uint64_t* from = m_sorted.data();
            std::uint64_t* to = m_scratch.data();
            std::size_t i = 0;
            for (; i + 2 * run <= padded; i += 2 * run) mergeSameSize(from + i, from + i + run, run, to + i);
            const std::size_t middle = std::min(i + run, padded);
            std::merge(from + i, from + middle, from + middle, from + padded, to + i, std::greater<>());
            m_sorted.swap(m_scratch);
        }
        if (m_scratch.size() != m_sorted.size()) m_scratch.resize(m_sorted.size());
    }

    void OpenList::pushHeap(std::vector<std::uint64_t>& heap, std::uint64_t key) {
        std::size_t i = heap.size();
        heap.push_back(key);
        while (i > 0) {
            const std::size_t parent = (i - 1) / 4;
            if (key >= heap[parent]) break;
            heap[i] = heap[parent];
            i = parent;
        }
        heap[i] = key;
    }

    void OpenList::popHeap(std::vector<std::uint64_t>& heap) {
        const std::uint64_t key = heap.back();
        heap.pop_back();
        const std::size_t count = heap.size();
        if (count == 0) return;
        std::size_t i = 0;
        for (;;) {
            const std::size_t child = 4 * i + 1;
            if (child >= count) break;
            std::size_t best = child;
            for (std::size_t c = child + 1; c < std::min(child + 4, count); c++) {
                best = heap[c] < heap[best] ? c : best;
            }
            if (heap[best] >= key) break;
            heap[i] = heap[best];
            i = best;
        }
        heap[i] = key;
    }

    void OpenList::pushFar(Far entry) {
        m_far.push_back(entry);
        std::push_heap(m_far.begin(), m_far.end(), [](const Far& a, const Far& b) {
            return a.order != b.order ? a.order > b.order : a.position > b.position;
        });
    }

    OpenList::Far OpenList::popFar() {
        std::pop_heap(m_far.begin(), m_far.end(), [](const Far& a, const Far& b) {
            return a.order != b.order ? a.order > b.order : a.position > b.position;
        });
        const Far entry = m_far.back();
        m_far.pop_back();
        return entry;
    }

} // namespace mge::nav_detail
