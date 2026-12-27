#include <mge/synth/SpeechAnalysis.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>

namespace mge {

    namespace {
        constexpr int kRate = 16000;                    // What is analysed
        constexpr int kHop = 160;                       // 10 ms
        constexpr std::size_t kSize = 512;              // Of the spectrum: 32 ms
        constexpr std::size_t kMostSteps = 200'000'000; // Bytes, while a text is followed
        constexpr float kPi = 3.14159265f;
        constexpr float kHopSeconds = float(kHop) / float(kRate);

        // Mono, at kRate, without what is above its half
        std::vector<float> resample(const std::vector<float>& samples, int channels, int rate) {
            const std::size_t frames = samples.size() / std::size_t(channels);
            std::vector<float> mono(frames, 0.0f);
            for (std::size_t i = 0; i < frames; ++i) {
                for (int c = 0; c < channels; ++c)
                    mono[i] += samples[i * std::size_t(channels) + std::size_t(c)];
                mono[i] /= float(channels);
            }
            if (rate == kRate) return mono;
            const double ratio = double(rate) / kRate;
            const double cut = std::min(1.0, 1.0 / ratio) * 0.95;
            const int reach = static_cast<int>(std::ceil(12.0 / cut));
            std::vector<float> out(std::size_t(double(frames) / ratio));
            for (std::size_t i = 0; i < out.size(); ++i) {
                const double at = double(i) * ratio;
                const auto middle = static_cast<std::ptrdiff_t>(at);
                double sum = 0.0;
                for (std::ptrdiff_t k = middle - reach; k <= middle + reach; ++k) {
                    if (k < 0 || k >= std::ptrdiff_t(frames)) continue;
                    const double x = at - double(k), w = x / (reach + 1);
                    const double s =
                        std::abs(x) < 1e-9 ? cut : std::sin(double(kPi) * x * cut) / (double(kPi) * x);
                    sum += double(mono[std::size_t(k)]) * s * (0.5 + 0.5 * std::cos(double(kPi) * w));
                }
                out[i] = float(sum);
            }
            return out;
        }

        void fft(std::array<std::complex<float>, kSize>& x) {
            for (std::size_t i = 1, j = 0; i < kSize; ++i) {
                std::size_t bit = kSize >> 1;
                for (; j & bit; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j) std::swap(x[i], x[j]);
            }
            for (std::size_t length = 2; length <= kSize; length <<= 1) {
                const std::complex<float> turn = std::polar(1.0f, -2.0f * kPi / float(length));
                for (std::size_t i = 0; i < kSize; i += length) {
                    std::complex<float> w(1.0f);
                    for (std::size_t k = 0; k < length / 2; ++k, w *= turn) {
                        const std::complex<float> a = x[i + k], b = x[i + k + length / 2] * w;
                        x[i + k] = a + b;
                        x[i + k + length / 2] = a - b;
                    }
                }
            }
        }

        // The first two resonances of the mouth, from a linear prediction of the frame
        bool formants(const std::vector<float>& frame, float& f1, float& f2) {
            constexpr std::size_t kOrder = 14;
            std::array<double, kOrder + 1> r{}, a{}, old{};
            for (std::size_t lag = 0; lag <= kOrder; ++lag)
                for (std::size_t i = lag; i < frame.size(); ++i)
                    r[lag] += double(frame[i]) * double(frame[i - lag]);
            if (r[0] <= 1e-9) return false;
            r[0] *= 1.0001;
            double error = r[0];
            a[0] = 1.0;
            for (std::size_t i = 1; i <= kOrder; ++i) {
                double sum = r[i];
                for (std::size_t j = 1; j < i; ++j) sum += a[j] * r[i - j];
                const double k = -sum / error;
                old = a;
                for (std::size_t j = 1; j < i; ++j) a[j] = old[j] + k * old[i - j];
                a[i] = k;
                error *= 1.0 - k * k;
                if (error <= 0.0) return false;
            }
            constexpr int kSteps = 176; // Every 20 Hz, up to 3.5 kHz
            std::array<double, kSteps> level{};
            for (int s = 0; s < kSteps; ++s) {
                std::complex<double> sum(0.0);
                const double w = 2.0 * double(kPi) * (20.0 * s) / kRate;
                for (std::size_t i = 0; i <= kOrder; ++i) sum += a[i] * std::polar(1.0, -w * double(i));
                level[std::size_t(s)] = 1.0 / std::max(std::norm(sum), 1e-12);
            }
            f1 = f2 = 0.0f;
            for (int s = 10; s + 1 < kSteps; ++s) { // From 200 Hz
                const auto i = std::size_t(s);
                if (level[i] <= level[i - 1] || level[i] < level[i + 1]) continue;
                if (f1 == 0.0f) {
                    f1 = 20.0f * float(s);
                } else {
                    f2 = 20.0f * float(s);
                    return true;
                }
            }
            // Those of a round vowel can be one
            if (f1 <= 0.0f) return false;
            f2 = f1 < 700.0f ? f1 * 1.9f : f1 * 1.5f;
            return true;
        }

        struct Frame {
            float level = -100.0f; // dB below the loud parts
            float voice = 0.0f;    // How periodic it is
            float pitch = 0.0f;
            float low = 0.0f;           // Part of the energy below 500 Hz
            float high = 0.0f;          // Above 3.4 kHz
            float hiss = 0.0f;          // Hz: the middle of what is above 1.5 kHz
            float f1 = 0.0f, f2 = 0.0f; // Resonances; 0: none
        };

        std::vector<Frame> measure(const std::vector<float>& mono) {
            std::vector<Frame> frames(mono.size() / kHop + 1);
            std::array<std::complex<float>, kSize> spectrum;
            std::vector<float> window(kSize), emphasized;
            for (std::size_t f = 0; f < frames.size(); ++f) {
                Frame& out = frames[f];
                const auto from = std::ptrdiff_t(f) * kHop - std::ptrdiff_t(kSize) / 2;
                const auto at = [&](std::ptrdiff_t i) {
                    return i >= 0 && i < std::ptrdiff_t(mono.size()) ? mono[std::size_t(i)] : 0.0f;
                };
                double energy = 0.0;
                emphasized.assign(kSize, 0.0f);
                for (std::size_t i = 0; i < kSize; ++i) {
                    const float hann = 0.5f - 0.5f * std::cos(2.0f * kPi * float(i) / float(kSize - 1));
                    const float x = at(from + std::ptrdiff_t(i));
                    window[i] = x * hann;
                    emphasized[i] = (x - 0.95f * at(from + std::ptrdiff_t(i) - 1)) * hann;
                    energy += double(window[i]) * double(window[i]);
                    spectrum[i] = window[i];
                }
                out.level = float(10.0 * std::log10(energy / double(kSize) + 1e-12));
                if (out.level < -90.0f) continue;

                fft(spectrum);
                double all = 1e-12, low = 0.0, high = 0.0, above = 1e-12, middle = 0.0;
                for (std::size_t i = 2; i < kSize / 2; ++i) {
                    const float hz = float(i) * float(kRate) / float(kSize);
                    const double power = double(std::norm(spectrum[i]));
                    all += power;
                    if (hz < 500.0f) low += power;
                    if (hz > 3400.0f) high += power;
                    if (hz > 1500.0f) {
                        above += power;
                        middle += power * double(hz);
                    }
                }
                out.low = float(low / all);
                out.high = float(high / all);
                out.hiss = float(middle / above);

                float best = 0.0f;
                int lagAt = 0;
                for (int lag = kRate / 400; lag <= kRate / 70; ++lag) {
                    double sum = 0.0, a = 1e-9, b = 1e-9;
                    for (std::size_t i = 0; i + std::size_t(lag) < kSize; i += 2) {
                        const double x = double(at(from + std::ptrdiff_t(i))),
                                     y = double(at(from + std::ptrdiff_t(i) + lag));
                        sum += x * y;
                        a += x * x;
                        b += y * y;
                    }
                    const float c = float(sum / std::sqrt(a * b));
                    if (c > best + 0.02f) { // Not twice the period
                        best = c;
                        lagAt = lag;
                    }
                }
                out.voice = std::clamp(best, 0.0f, 1.0f);
                out.pitch = lagAt > 0 ? float(kRate) / float(lagAt) : 0.0f;
                if (out.voice > 0.45f && !formants(emphasized, out.f1, out.f2)) out.f1 = out.f2 = 0.0f;
            }
            // Levels from the loud parts
            std::vector<float> levels;
            for (const Frame& frame : frames) levels.push_back(frame.level);
            const auto loud = levels.begin() + std::ptrdiff_t(levels.size() * 95 / 100);
            std::nth_element(levels.begin(), loud, levels.end());
            const float reference = std::max(*loud, -60.0f); // Quieter than that is noise
            for (Frame& frame : frames) frame.level -= reference;
            return frames;
        }

        float square(float x) {
            return x * x;
        }
        float over(float x, float limit, float width) { // Nothing below the limit
            return square(std::max(0.0f, x - limit) / width);
        }

        // How badly a frame fits a viseme
        class Fit {
        public:
            explicit Fit(const std::vector<Frame>& frames) {
                std::vector<float> pitches;
                for (const Frame& frame : frames)
                    if (frame.voice > 0.6f && frame.level > -20.0f) pitches.push_back(frame.pitch);
                if (pitches.empty()) return;
                const auto middle = pitches.begin() + std::ptrdiff_t(pitches.size() / 2);
                std::nth_element(pitches.begin(), middle, pitches.end());
                // Higher voices come from shorter throats
                m_scale = 1.0f + 0.17f * std::clamp((*middle - 120.0f) / 90.0f, 0.0f, 1.7f);
            }

            float cost(const Frame& f, Viseme viseme) const {
                const float quiet = over(-f.level, 24.0f, 7.0f); // For what has to be heard
                // Air heard through the teeth isn't a closed mouth
                const float air = std::clamp((f.level + 40.0f) / 8.0f, 0.0f, 1.0f) * over(f.high, 0.3f, 0.2f);
                const float hoarse = over(-f.voice, -0.6f, 0.25f);
                switch (viseme) {
                case Viseme::Silence: return over(f.level, -38.0f, 9.0f);
                case Viseme::Aa: return vowel(f, 740.0f, 1250.0f) + quiet + hoarse;
                case Viseme::E: return vowel(f, 530.0f, 1840.0f) + quiet + hoarse;
                case Viseme::Ih: return vowel(f, 310.0f, 2250.0f) + quiet + hoarse;
                case Viseme::Oh: return vowel(f, 500.0f, 900.0f) + quiet + hoarse;
                case Viseme::Ou: return vowel(f, 330.0f, 800.0f) + quiet + hoarse + 0.1f;
                case Viseme::Rr: return vowel(f, 420.0f, 1300.0f) + quiet + hoarse + 0.5f;
                case Viseme::Nn: // Through the nose: only the lowest part
                    return over(-f.low, -0.88f, 0.12f) + over(-f.f2, -1200.0f, 400.0f) + quiet + hoarse +
                           0.5f;
                case Viseme::Ss: return hiss(f, 5200.0f, 0.55f);
                case Viseme::Ch: return hiss(f, 3500.0f, 0.3f);
                case Viseme::Ff: return hiss(f, 4400.0f, 0.3f) + over(f.level, -20.0f, 7.0f) + 0.4f;
                case Viseme::Th: return hiss(f, 4400.0f, 0.25f) + over(f.level, -20.0f, 7.0f) + 0.6f;
                case Viseme::Pp: return over(f.level, -22.0f, 8.0f) + 0.5f + air;
                case Viseme::Dd: return over(f.level, -18.0f, 8.0f) + 0.6f + air;
                case Viseme::Kk: return over(f.level, -18.0f, 8.0f) + 0.7f + air;
                case Viseme::Count: break;
                }
                return 100.0f;
            }

        private:
            float vowel(const Frame& f, float f1, float f2) const {
                const float shape = f.f1 > 0.0f
                                        ? std::min(square(std::log2(f.f1 / (f1 * m_scale)) / 0.35f) +
                                                       square(std::log2(f.f2 / (f2 * m_scale)) / 0.3f),
                                                   9.0f)
                                        : 5.0f;
                return shape + over(f.high, 0.35f, 0.15f);
            }
            static float hiss(const Frame& f, float hz, float high) {
                return over(-f.high, -high, 0.15f) +
                       square(std::log2(std::max(f.hiss, 100.0f) / hz) / 0.35f) +
                       over(-f.level, 34.0f, 6.0f) + 0.7f * f.voice;
            }

            float m_scale = 1.0f;
        };

        // The cheapest way through the frames, among all visemes: changing costs too
        std::vector<Viseme> guess(const std::vector<Frame>& frames, const Fit& fit) {
            constexpr float kChange = 5.0f;
            using Costs = std::array<float, kVisemeCount>;
            std::vector<std::array<std::uint8_t, kVisemeCount>> from(frames.size());
            Costs total{};
            for (std::size_t f = 0; f < frames.size(); ++f) {
                const auto cheapest =
                    std::size_t(std::min_element(total.begin(), total.end()) - total.begin());
                Costs next{};
                for (std::size_t v = 0; v < kVisemeCount; ++v) {
                    const bool stays = total[v] <= total[cheapest] + kChange;
                    from[f][v] = static_cast<std::uint8_t>(stays ? v : cheapest);
                    next[v] = (stays ? total[v] : total[cheapest] + kChange) +
                              fit.cost(frames[f], static_cast<Viseme>(v));
                }
                total = next;
            }
            std::vector<Viseme> path(frames.size());
            auto at = std::size_t(std::min_element(total.begin(), total.end()) - total.begin());
            for (std::size_t f = frames.size(); f-- > 0;) {
                path[f] = static_cast<Viseme>(at);
                at = from[f][at];
            }
            return path;
        }

        // The sounds of the text in their order, each for at least 20 ms, with pauses only between them
        std::vector<Viseme> align(const std::vector<Frame>& frames, const Fit& fit, const VisemeTrack& text) {
            struct State {
                Viseme viseme;
                float seconds; // How long it is usually. Of a pause: 0 if the text has none there
                bool optional; // A pause
                bool first;    // Of the frames that a sound takes at least
            };
            // 30 ms for each sound, or less if there are too many for the recording
            const std::size_t sounds =
                std::size_t(std::count_if(text.keys.begin(), text.keys.end(), [](const VisemeKey& key) {
                    return key.viseme != Viseme::Silence;
                }));
            const std::size_t least = sounds > 0 ? std::min<std::size_t>(frames.size() / (sounds * 2), 3) : 0;
            if (least == 0) return {}; // It can't be this text
            std::vector<State> states = {{Viseme::Silence, 0.0f, true, true}};
            for (std::size_t i = 0; i < text.keys.size(); ++i) {
                const float end = i + 1 < text.keys.size() ? text.keys[i + 1].time : text.duration;
                if (text.keys[i].viseme == Viseme::Silence) {
                    states.back().seconds = end - text.keys[i].time;
                    continue;
                }
                for (std::size_t n = 0; n < least; ++n)
                    states.push_back({text.keys[i].viseme, end - text.keys[i].time, false, n == 0});
                states.push_back({Viseme::Silence, 0.0f, true, true});
            }
            const std::size_t count = states.size();
            // Lines, not chapters: this grows with the square of the length
            if (frames.size() * count > kMostSteps) return {};
            constexpr float kNever = std::numeric_limits<float>::max() / 4.0f;
            constexpr float kPause = 6.0f;
            std::vector<float> total(count, kNever), next(count);
            std::vector<std::uint8_t> steps(frames.size() * count); // From how many states before
            total[0] = 0.0f;
            for (std::size_t f = 0; f < frames.size(); ++f) {
                for (std::size_t s = 0; s < count; ++s) {
                    std::uint8_t step = 0;
                    // Staying long in one costs a little, so that they share the time
                    float best =
                        total[s] + (states[s].optional ? 0.0f : 0.004f / std::max(states[s].seconds, 0.02f));
                    const auto enter = [&](std::size_t back) {
                        const float cost = total[s - back] +
                                           (states[s].optional && states[s].seconds <= 0.0f ? kPause : 0.0f);
                        if (cost < best) {
                            best = cost;
                            step = static_cast<std::uint8_t>(back);
                        }
                    };
                    if (s >= 1) enter(1);
                    if (s >= 2 && states[s].first && states[s - 1].optional) enter(2);
                    steps[f * count + s] = step;
                    next[s] = best >= kNever ? kNever : best + fit.cost(frames[f], states[s].viseme);
                }
                total.swap(next);
            }
            std::size_t at = count - 1;
            if (count >= 2 && total[count - 2] < total[at]) at = count - 2;
            if (total[at] >= kNever) return {};
            std::vector<Viseme> path(frames.size());
            for (std::size_t f = frames.size(); f-- > 0;) {
                path[f] = states[at].viseme;
                at -= steps[f * count + at];
            }
            return path;
        }
    } // namespace

    VisemeTrack analyseSpeech(const std::vector<float>& samples, int channels, int sampleRate,
                              const SpeechOptions& options) {
        VisemeTrack track;
        if (channels <= 0 || sampleRate <= 0 || samples.size() < std::size_t(channels)) return track;
        track.duration = float(samples.size() / std::size_t(channels)) / float(sampleRate);
        const std::vector<Frame> frames = measure(resample(samples, channels, sampleRate));
        const Fit fit(frames);
        std::vector<Viseme> path;
        const VisemeTrack text = visemesFromText(options.text, 0.0f, options.language);
        if (!text.keys.empty()) path = align(frames, fit, text);
        if (path.empty()) {
            path = guess(frames, fit);
            for (std::size_t f = path.size();
                 f-- > 0;) { // Nobody sees less than 30 ms: the next one takes it
                std::size_t begin = f;
                while (begin > 0 && path[begin - 1] == path[f]) --begin;
                if (f - begin < 2 && f + 1 < path.size())
                    std::fill(path.begin() + std::ptrdiff_t(begin), path.begin() + std::ptrdiff_t(f) + 1,
                              path[f + 1]);
                f = begin;
            }
        }

        // Runs of the same, with their loudness
        for (std::size_t f = 0; f < path.size();) {
            std::size_t end = f;
            float level = -100.0f, quietest = 0.0f;
            for (; end < path.size() && path[end] == path[f]; ++end) {
                level = std::max(level, frames[end].level);
                quietest = std::min(quietest, frames[end].level);
            }
            VisemeKey key{float(f) * kHopSeconds, path[f], 1.0f};
            // A short silence inside a word is a closed mouth. Without the text, p, t and k are the same:
            // lips that close are what is missed most if it isn't there
            const float seconds = float(end - f) * kHopSeconds;
            const bool closed = path[f] == Viseme::Silence || path[f] == Viseme::Dd || path[f] == Viseme::Kk;
            if (closed && quietest < -45.0f && text.keys.empty() && f > 0 && end < path.size() &&
                seconds < 0.12f)
                key.viseme = Viseme::Pp;
            else if (visemeOpening(path[f]) > 0.28f) // Vowels: quiet ones open less
                key.weight = std::round(std::clamp(1.0f + level / 40.0f, 0.4f, 1.0f) * 100.0f) / 100.0f;
            key.time = std::min(key.time, track.duration);
            track.keys.push_back(key);
            f = end;
        }
        return track;
    }

} // namespace mge
