#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge::bench {

    // Prevents the compiler from optimizing away unread variables
    template <typename T> inline void doNotOptimize(const T& val) {
#if defined(__clang__) || defined(__GNUC__)
        asm volatile("" : : "r,m"(val) : "memory");
#else
        volatile const void* p = &val;
        (void)p;
#endif
    }

    template <typename T> inline void doNotOptimize(T& val) {
#if defined(__clang__) || defined(__GNUC__)
        asm volatile("" : "+r,m"(val) : : "memory");
#else
        volatile void* p = &val;
        (void)p;
#endif
    }

    struct Distribution {
        double min = 0.0;
        double median = 0.0;
        double p95 = 0.0;
        double max = 0.0;
    };

    inline Distribution distributionOf(std::vector<double> samples) {
        if (samples.empty()) return {};
        std::sort(samples.begin(), samples.end());
        const std::size_t middle = samples.size() / 2;
        const double median =
            samples.size() % 2 == 1 ? samples[middle] : 0.5 * (samples[middle - 1] + samples[middle]);
        return {samples.front(), median, samples[(samples.size() - 1) * 95 / 100], samples.back()};
    }

    // Between a scene and one of its rows: "frame: 2D level / sprites"
    inline constexpr const char* kRowSeparator = " / ";

    // Rows of whole-frame scenes (FrameScenes.h) only
    struct FrameStats {
        double p95Ns = 0.0;
        double maxNs = 0.0;
        double allocations = -1.0; // Heap allocations per frame, on average (< 0: this build doesn't count)
        int depth = 0;             // 0 = the frame, 1 = its phases, 2 = their systems and scopes...
    };

    struct BenchResult {
        std::string name;
        double medianNs = 0.0;
        double minNs = 0.0;
        std::uint64_t iterations = 0;
        std::string unit;
        bool suspicious = false;
        std::optional<FrameStats> frame;
    };

    class BenchRunner {
    public:
        BenchRunner() = default;

        BenchRunner(int argc, char** argv) { parseCli(argc, argv); }

        void parseCli(int argc, char** argv) {
            for (int i = 1; i < argc; ++i) {
                const std::string_view arg = argv[i];
                if (arg == "--json" && i + 1 < argc) {
                    m_jsonPath = argv[++i];
                } else if (arg == "--filter" && i + 1 < argc) {
                    m_filter = argv[++i];
                } else if (arg == "--quick") {
                    m_quick = true;
                } else if (arg == "--help" || arg == "-h") {
                    printHelp(argv[0]);
                    std::exit(0);
                }
            }
        }

        bool isQuick() const { return m_quick; }
        const std::string& jsonPath() const { return m_jsonPath; }
        const std::string& filter() const { return m_filter; }

        // Whether a benchmark with this name would run (--filter); worth asking before an expensive setup
        bool selects(std::string_view name) const {
            return m_filter.empty() || name.find(m_filter) != std::string_view::npos;
        }

        void add(std::string name, std::string unitLabel, std::uint64_t itemsPerRun,
                 std::function<void()> fn) {
            if (!selects(name)) return;
            m_benchmarks.push_back({std::move(name), std::move(unitLabel), itemsPerRun, std::move(fn), {}});
        }

        // A benchmark that runs once, measures itself and returns its rows (an empty list = it failed)
        void addReport(std::string name, std::function<std::vector<BenchResult>()> report) {
            if (!selects(name)) return;
            m_benchmarks.push_back({std::move(name), {}, 0, {}, std::move(report)});
        }

        // False if a benchmark failed
        bool run(int repeats = 7) {
            m_results.clear();
            bool ok = true;
            for (auto& b : m_benchmarks) {
                if (b.report) {
                    std::vector<BenchResult> rows = b.report();
                    if (rows.empty()) {
                        std::fprintf(stderr, "Error: '%s' measured nothing\n", b.name.c_str());
                        ok = false;
                    }
                    std::move(rows.begin(), rows.end(), std::back_inserter(m_results));
                    continue;
                }
                // Warm-up run
                b.fn();

                std::vector<double> samples;
                samples.reserve(static_cast<std::size_t>(repeats));
                for (int r = 0; r < repeats; ++r) {
                    const auto start = std::chrono::steady_clock::now();
                    b.fn();
                    const auto end = std::chrono::steady_clock::now();
                    const double elapsedNs = std::chrono::duration<double, std::nano>(end - start).count();
                    const double perItemNs =
                        (b.itemsPerRun > 0) ? (elapsedNs / static_cast<double>(b.itemsPerRun)) : elapsedNs;
                    samples.push_back(perItemNs);
                }

                const Distribution times = distributionOf(std::move(samples));
                const bool suspicious = (times.median < 1.0);
                m_results.push_back(
                    {b.name, times.median, times.min, b.itemsPerRun, b.unitLabel, suspicious, std::nullopt});
            }
            return ok;
        }

        void printTable() const {
            if (m_results.empty()) {
                std::printf("No benchmarks were run.\n");
                return;
            }
            const auto isFrame = [](const BenchResult& r) { return r.frame.has_value(); };
            if (!std::all_of(m_results.begin(), m_results.end(), isFrame)) printItemTable();
            if (std::any_of(m_results.begin(), m_results.end(), isFrame)) printFrameTable();
        }

        bool writeJson(const std::string& path) const {
            if (path.empty()) {
                return false;
            }
            std::ofstream out(path);
            if (!out.is_open()) {
                std::fprintf(stderr, "Error: could not open '%s' to write benchmark JSON\n", path.c_str());
                return false;
            }
            out << "{\n  \"benchmarks\": [\n";
            for (std::size_t i = 0; i < m_results.size(); ++i) {
                const auto& r = m_results[i];
                out << "    {\n";
                out << "      \"name\": \"" << escapeJson(r.name) << "\",\n";
                out << "      \"medianNs\": " << std::fixed << std::setprecision(2) << r.medianNs << ",\n";
                out << "      \"minNs\": " << std::fixed << std::setprecision(2) << r.minNs << ",\n";
                out << "      \"iterations\": " << r.iterations << ",\n";
                out << "      \"unit\": \"" << escapeJson(r.unit) << "\",\n";
                if (r.frame) {
                    out << "      \"medianMs\": " << std::setprecision(4) << r.medianNs * 1e-6 << ",\n";
                    out << "      \"p95Ms\": " << r.frame->p95Ns * 1e-6 << ",\n";
                    out << "      \"maxMs\": " << r.frame->maxNs * 1e-6 << ",\n";
                    if (r.frame->allocations >= 0.0)
                        out << "      \"allocationsPerFrame\": " << std::setprecision(1)
                            << r.frame->allocations << ",\n";
                }
                out << "      \"suspicious\": " << (r.suspicious ? "true" : "false") << "\n";
                out << "    }" << (i + 1 < m_results.size() ? "," : "") << "\n";
            }
            out << "  ]\n}\n";
            return true;
        }

        const std::vector<BenchResult>& results() const { return m_results; }

    private:
        struct BenchmarkItem {
            std::string name;
            std::string unitLabel;
            std::uint64_t itemsPerRun;
            std::function<void()> fn;
            std::function<std::vector<BenchResult>()> report; // Instead of fn
        };

        // Nanoseconds per item
        void printItemTable() const {
            std::printf("\n=================================================================================="
                        "===============\n");
            std::printf("%-42s %14s %14s %12s  %-12s\n", "Benchmark", "Median (ns)", "Min (ns)", "Iterations",
                        "Unit");
            std::printf("------------------------------------------------------------------------------------"
                        "-------------\n");
            for (const auto& r : m_results) {
                if (r.frame) continue;
                if (r.suspicious) {
                    std::printf("%-42s %14.2f %14.2f %12llu  %-12s  ⚠️  suspiciously fast\n", r.name.c_str(),
                                r.medianNs, r.minNs, static_cast<unsigned long long>(r.iterations),
                                r.unit.c_str());
                } else {
                    std::printf("%-42s %14.2f %14.2f %12llu  %-12s\n", r.name.c_str(), r.medianNs, r.minNs,
                                static_cast<unsigned long long>(r.iterations), r.unit.c_str());
                }
            }
            std::printf("===================================================================================="
                        "=============\n\n");
        }

        // Milliseconds per frame: each scene, and indented under it its phases and what runs in them
        void printFrameTable() const {
            std::printf("\n%-42s %10s %10s %10s %12s\n", "Frame (ms)", "Median", "p95", "Max", "Allocations");
            for (const auto& r : m_results) {
                if (!r.frame) continue;
                const std::size_t separator =
                    r.frame->depth > 0 ? r.name.rfind(kRowSeparator) : std::string::npos;
                const std::string label =
                    separator == std::string::npos
                        ? r.name
                        : std::string(2 * static_cast<std::size_t>(r.frame->depth), ' ') +
                              r.name.substr(separator + std::string_view(kRowSeparator).size());
                if (r.frame->depth == 0)
                    std::printf(
                        "---------------------------------------------------------------------------------"
                        "-------\n");
                std::printf("%-42s %10.3f %10.3f %10.3f", label.c_str(), r.medianNs * 1e-6,
                            r.frame->p95Ns * 1e-6, r.frame->maxNs * 1e-6);
                if (r.frame->allocations >= 0.0) {
                    std::printf(" %12.1f\n", r.frame->allocations);
                } else {
                    std::printf(" %12s\n", "-");
                }
            }
            std::printf("\n");
        }

        static std::string escapeJson(std::string_view s) {
            std::string res;
            for (char c : s) {
                if (c == '"') {
                    res += "\\\"";
                } else if (c == '\\') {
                    res += "\\\\";
                } else if (c == '\n') {
                    res += "\\n";
                } else {
                    res += c;
                }
            }
            return res;
        }

        static void printHelp(const char* prog) {
            std::printf("Usage: %s [options]\n", prog);
            std::printf("Options:\n");
            std::printf("  --json <path>       Save results in JSON format\n");
            std::printf("  --filter <substr>   Run only benchmarks whose name contains <substr>\n");
            std::printf("  --quick             Quick mode with fewer iterations (for CI smoke)\n");
            std::printf("  --help, -h          Show this help\n");
        }

        std::string m_jsonPath;
        std::string m_filter;
        bool m_quick = false;
        std::vector<BenchmarkItem> m_benchmarks;
        std::vector<BenchResult> m_results;
    };

} // namespace mge::bench
