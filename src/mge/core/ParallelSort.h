#pragma once

#include <mge/core/Jobs.h>
#include <mge/core/ScratchVector.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <vector>

namespace mge {

    namespace detail {
        // How many of the first `count` items of the merge of a and b (each sorted) come from a. Of two equal
        // items, a's goes first
        template <typename T, typename Less>
        std::size_t mergeSplit(const T* a, std::size_t aCount, const T* b, std::size_t bCount,
                               std::size_t count, const Less& less) {
            std::size_t low = count > bCount ? count - bCount : 0;
            std::size_t high = std::min(count, aCount);
            while (low < high) {
                const std::size_t middle = (low + high) / 2;
                if (less(b[count - middle - 1], a[middle])) {
                    high = middle;
                } else {
                    low = middle + 1;
                }
            }
            return low;
        }
    }

    // std::sort shared out among the threads of `jobs` (null = on this one) (#497). As with std::sort, equal
    // items end up in any order, which here also changes with the number of threads: if they can be told
    // apart, compare something else too, such as an index. T needs a default constructor.
    template <typename T, typename Less = std::less<>>
    void parallelSort(JobSystem* jobs, std::vector<T>& items, const Less& less = {}) {
        constexpr std::size_t kSmallestRun = 1024;
        const std::size_t count = items.size();
        const std::size_t threads = jobs ? jobs->threadCount() + 1 : 1;
        std::size_t runs = 1; // A power of two
        while (runs < threads && count / (runs * 2) >= kSmallestRun) runs *= 2;
        if (runs == 1) {
            std::sort(items.begin(), items.end(), less);
            return;
        }

        const auto startOf = [count, runs](std::size_t run) { return count * run / runs; };
        parallelFor(jobs, runs, 1, [&](std::size_t first, std::size_t last) {
            for (std::size_t run = first; run < last; ++run) {
                std::sort(items.data() + startOf(run), items.data() + startOf(run + 1), less);
            }
        });

        ScratchVector<T> merged;
        merged->resize(count);
        for (std::size_t width = 1; width < runs; width *= 2) {
            // Each merge of 2 * width runs is made in as many pieces, so there is always work for all
            const std::size_t pieces = 2 * width;
            parallelFor(jobs, runs, 1, [&](std::size_t first, std::size_t last) {
                for (std::size_t i = first; i < last; ++i) {
                    const std::size_t merge = i / pieces * pieces;
                    const std::size_t start = startOf(merge);
                    const T* const a = items.data() + start;
                    const T* const b = items.data() + startOf(merge + width);
                    const std::size_t aCount = startOf(merge + width) - start;
                    const std::size_t bCount = startOf(merge + pieces) - startOf(merge + width);
                    const std::size_t from = (aCount + bCount) * (i - merge) / pieces;
                    const std::size_t to = (aCount + bCount) * (i - merge + 1) / pieces;
                    const std::size_t aFrom = detail::mergeSplit(a, aCount, b, bCount, from, less);
                    const std::size_t aTo = detail::mergeSplit(a, aCount, b, bCount, to, less);
                    std::merge(a + aFrom, a + aTo, b + (from - aFrom), b + (to - aTo),
                               merged->data() + start + from, less);
                }
            });
            items.swap(*merged);
        }
    }
}
