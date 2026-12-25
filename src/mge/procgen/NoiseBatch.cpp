// Noise for many points at once (#501). The same operations in the same order as the functions for one point
// in Noise.cpp, so the results are the same too, bit by bit: change both together. CMakeLists.txt keeps the
// compiler from fusing multiplications and additions in these two files, which would round differently.
#include <mge/procgen/Noise.h>

#include <mge/procgen/detail/Simd.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace mge {

    namespace {
        // What a fractal adds up for each octave
        enum class Octaves {
            Fbm,
            Ridged,
            Billow
        };
    }

#if MGE_SIMD_LANES > 1
    namespace {
        using simd::Floats;
        using simd::kLanes;
        using simd::Mask;

        using Lanes = std::int32_t[kLanes];

        // The directions of Noise.cpp for each of the 256 hashes, to look them up at once
        struct Directions {
            float rows[256][4];
        };
        template <std::size_t N> constexpr Directions repeat(const float (&directions)[N][3]) {
            Directions result{};
            for (std::size_t hash = 0; hash < 256; ++hash)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    result.rows[hash][axis] = directions[hash % N][axis];
            return result;
        }
        constexpr Directions kDirections2 = repeat<8>({{1, 0, 0},
                                                       {-1, 0, 0},
                                                       {0, 1, 0},
                                                       {0, -1, 0},
                                                       {0.70710678f, 0.70710678f, 0},
                                                       {-0.70710678f, 0.70710678f, 0},
                                                       {0.70710678f, -0.70710678f, 0},
                                                       {-0.70710678f, -0.70710678f, 0}});
        constexpr Directions kDirections3 = repeat<12>({{1, 1, 0},
                                                        {-1, 1, 0},
                                                        {1, -1, 0},
                                                        {-1, -1, 0},
                                                        {1, 0, 1},
                                                        {-1, 0, 1},
                                                        {1, 0, -1},
                                                        {-1, 0, -1},
                                                        {0, 1, 1},
                                                        {0, -1, 1},
                                                        {0, 1, -1},
                                                        {0, -1, -1}});

        Floats fade(Floats t) {
            return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
        }
        Floats lerp(Floats a, Floats b, Floats t) {
            return a + (b - a) * t;
        }
        Floats clamp1(Floats v) {
            return min(max(v, -1.0f), 1.0f);
        }
        Floats lattice(const Lanes& hash) {
            return simd::fromInts(hash) / 127.5f - 1.0f;
        }

        class Batch {
        public:
            // The table twice in a row: a cell (0..255) plus a hash plus 1 is still inside
            explicit Batch(const std::array<std::uint8_t, 256>& permutation) {
                std::copy(permutation.begin(), permutation.end(), m_perm.begin());
                std::copy(permutation.begin(), permutation.end(), m_perm.begin() + 256);
            }

            Floats sample(NoiseType type, Floats x, Floats y) const {
                switch (type) {
                case NoiseType::Value: return value(x, y);
                case NoiseType::Perlin: return perlin(x, y);
                case NoiseType::Simplex: return simplex(x, y);
                }
                return 0.0f;
            }
            Floats sample(NoiseType type, Floats x, Floats y, Floats z) const {
                switch (type) {
                case NoiseType::Value: return value(x, y, z);
                case NoiseType::Perlin: return perlin(x, y, z);
                case NoiseType::Simplex: return simplex(x, y, z);
                }
                return 0.0f;
            }

        private:
            std::int32_t hash(std::int32_t x) const { return m_perm[static_cast<std::size_t>(x)]; }

            // The corners of the cell of each point, x first: hashes[corner][lane]
            void hashSquare(Floats cellX, Floats cellY, Lanes (&hashes)[4]) const {
                Lanes x, y;
                simd::storeCells(cellX, x);
                simd::storeCells(cellY, y);
                for (int lane = 0; lane < kLanes; ++lane) {
                    const std::int32_t low = hash(y[lane]), high = hash(y[lane] + 1);
                    hashes[0][lane] = hash(x[lane] + low);
                    hashes[1][lane] = hash(x[lane] + 1 + low);
                    hashes[2][lane] = hash(x[lane] + high);
                    hashes[3][lane] = hash(x[lane] + 1 + high);
                }
            }
            void hashCube(Floats cellX, Floats cellY, Floats cellZ, Lanes (&hashes)[8]) const {
                Lanes x, y, z;
                simd::storeCells(cellX, x);
                simd::storeCells(cellY, y);
                simd::storeCells(cellZ, z);
                for (int lane = 0; lane < kLanes; ++lane) {
                    for (int back = 0; back < 2; ++back) {
                        const std::int32_t depth = hash(z[lane] + back);
                        const std::int32_t low = hash(y[lane] + depth), high = hash(y[lane] + 1 + depth);
                        hashes[back * 4 + 0][lane] = hash(x[lane] + low);
                        hashes[back * 4 + 1][lane] = hash(x[lane] + 1 + low);
                        hashes[back * 4 + 2][lane] = hash(x[lane] + high);
                        hashes[back * 4 + 3][lane] = hash(x[lane] + 1 + high);
                    }
                }
            }

            static Floats alongDirection(const Lanes& hash, Floats x, Floats y) {
                Floats gx = 0.0f, gy = 0.0f, unused = 0.0f;
                simd::loadRows(kDirections2.rows, hash, gx, gy, unused);
                return gx * x + gy * y;
            }
            static Floats alongDirection(const Lanes& hash, Floats x, Floats y, Floats z) {
                Floats gx = 0.0f, gy = 0.0f, gz = 0.0f;
                simd::loadRows(kDirections3.rows, hash, gx, gy, gz);
                return gx * x + gy * y + gz * z;
            }

            Floats value(Floats x, Floats y) const {
                const Floats x0 = floor(x), y0 = floor(y);
                const Floats tx = fade(x - x0), ty = fade(y - y0);
                Lanes h[4];
                hashSquare(x0, y0, h);
                return lerp(lerp(lattice(h[0]), lattice(h[1]), tx), lerp(lattice(h[2]), lattice(h[3]), tx),
                            ty);
            }

            Floats value(Floats x, Floats y, Floats z) const {
                const Floats x0 = floor(x), y0 = floor(y), z0 = floor(z);
                const Floats tx = fade(x - x0), ty = fade(y - y0), tz = fade(z - z0);
                Lanes h[8];
                hashCube(x0, y0, z0, h);
                const Floats front =
                    lerp(lerp(lattice(h[0]), lattice(h[1]), tx), lerp(lattice(h[2]), lattice(h[3]), tx), ty);
                const Floats back =
                    lerp(lerp(lattice(h[4]), lattice(h[5]), tx), lerp(lattice(h[6]), lattice(h[7]), tx), ty);
                return lerp(front, back, tz);
            }

            Floats perlin(Floats x, Floats y) const {
                const Floats x0 = floor(x), y0 = floor(y);
                const Floats fx = x - x0, fy = y - y0;
                Lanes h[4];
                hashSquare(x0, y0, h);
                const Floats u = fade(fx), v = fade(fy);
                const Floats bottom =
                    lerp(alongDirection(h[0], fx, fy), alongDirection(h[1], fx - 1.0f, fy), u);
                const Floats top =
                    lerp(alongDirection(h[2], fx, fy - 1.0f), alongDirection(h[3], fx - 1.0f, fy - 1.0f), u);
                return clamp1(lerp(bottom, top, v) * 1.41421356f);
            }

            Floats perlin(Floats x, Floats y, Floats z) const {
                const Floats x0 = floor(x), y0 = floor(y), z0 = floor(z);
                const Floats fx = x - x0, fy = y - y0, fz = z - z0;
                Lanes h[8];
                hashCube(x0, y0, z0, h);
                const Floats u = fade(fx), v = fade(fy), w = fade(fz);
                const auto face = [&](int first, Floats dz) {
                    return lerp(lerp(alongDirection(h[first], fx, fy, dz),
                                     alongDirection(h[first + 1], fx - 1.0f, fy, dz), u),
                                lerp(alongDirection(h[first + 2], fx, fy - 1.0f, dz),
                                     alongDirection(h[first + 3], fx - 1.0f, fy - 1.0f, dz), u),
                                v);
                };
                return clamp1(lerp(face(0, fz), face(4, fz - 1.0f), w));
            }

            Floats simplex(Floats x, Floats y) const {
                constexpr float kF2 = 0.36602540378f;
                constexpr float kG2 = 0.21132486540f;
                const Floats s = (x + y) * kF2;
                const Floats cellX = floor(x + s), cellY = floor(y + s);
                const Floats t = (cellX + cellY) * kG2;
                const Floats x0 = x - (cellX - t), y0 = y - (cellY - t);
                const Mask right = x0 > y0;
                const Floats stepX = keep(right, 1.0f), stepY = keep(~right, 1.0f);

                Lanes i, j, di, dj, h[3];
                simd::storeCells(cellX, i);
                simd::storeCells(cellY, j);
                simd::storeInts(stepX, di);
                simd::storeInts(stepY, dj);
                for (int lane = 0; lane < kLanes; ++lane) {
                    h[0][lane] = hash(i[lane] + hash(j[lane]));
                    h[1][lane] = hash(i[lane] + di[lane] + hash(j[lane] + dj[lane]));
                    h[2][lane] = hash(i[lane] + 1 + hash(j[lane] + 1));
                }
                const auto contribution = [](Floats dx, Floats dy, const Lanes& hashes) {
                    Floats falloff = Floats(0.5f) - dx * dx - dy * dy;
                    const Mask inside = falloff >= 0.0f;
                    falloff = falloff * falloff;
                    return keep(inside, falloff * falloff * alongDirection(hashes, dx, dy));
                };
                const Floats n = contribution(x0, y0, h[0]) +
                                 contribution(x0 - stepX + kG2, y0 - stepY + kG2, h[1]) +
                                 contribution(x0 - 1.0f + 2.0f * kG2, y0 - 1.0f + 2.0f * kG2, h[2]);
                return clamp1(Floats(70.0f) * n);
            }

            Floats simplex(Floats x, Floats y, Floats z) const {
                constexpr float kF3 = 1.0f / 3.0f;
                constexpr float kG3 = 1.0f / 6.0f;
                const Floats s = (x + y + z) * kF3;
                const Floats cellX = floor(x + s), cellY = floor(y + s), cellZ = floor(z + s);
                const Floats t = (cellX + cellY + cellZ) * kG3;
                const Floats x0 = x - (cellX - t), y0 = y - (cellY - t), z0 = z - (cellZ - t);
                // From one corner to the next: first along the largest of the three, last along the smallest
                const Mask xy = x0 >= y0, yz = y0 >= z0, xz = x0 >= z0;
                const Floats x1 = keep(xy & xz, 1.0f), y1 = keep(~xy & yz, 1.0f), z1 = keep(~(yz | xz), 1.0f);
                const Floats x2 = keep(xy | xz, 1.0f), y2 = keep(~xy | yz, 1.0f), z2 = keep(~(yz & xz), 1.0f);

                Lanes i, j, k, i1, j1, k1, i2, j2, k2, h[4];
                simd::storeCells(cellX, i);
                simd::storeCells(cellY, j);
                simd::storeCells(cellZ, k);
                simd::storeInts(x1, i1);
                simd::storeInts(y1, j1);
                simd::storeInts(z1, k1);
                simd::storeInts(x2, i2);
                simd::storeInts(y2, j2);
                simd::storeInts(z2, k2);
                for (int lane = 0; lane < kLanes; ++lane) {
                    const std::int32_t a = i[lane], b = j[lane], c = k[lane];
                    h[0][lane] = hash(a + hash(b + hash(c)));
                    h[1][lane] = hash(a + i1[lane] + hash(b + j1[lane] + hash(c + k1[lane])));
                    h[2][lane] = hash(a + i2[lane] + hash(b + j2[lane] + hash(c + k2[lane])));
                    h[3][lane] = hash(a + 1 + hash(b + 1 + hash(c + 1)));
                }
                const auto contribution = [](Floats dx, Floats dy, Floats dz, const Lanes& hashes) {
                    Floats falloff = Floats(0.6f) - (dx * dx + dy * dy + dz * dz);
                    const Mask inside = falloff >= 0.0f;
                    falloff = falloff * falloff;
                    return keep(inside, falloff * falloff * alongDirection(hashes, dx, dy, dz));
                };
                const Floats n =
                    contribution(x0, y0, z0, h[0]) +
                    contribution(x0 - x1 + kG3, y0 - y1 + kG3, z0 - z1 + kG3, h[1]) +
                    contribution(x0 - x2 + 2.0f * kG3, y0 - y2 + 2.0f * kG3, z0 - z2 + 2.0f * kG3, h[2]) +
                    contribution(x0 - 1.0f + 3.0f * kG3, y0 - 1.0f + 3.0f * kG3, z0 - 1.0f + 3.0f * kG3,
                                 h[3]);
                return clamp1(Floats(32.0f) * n);
            }

            std::array<std::uint8_t, 512> m_perm;
        };

        // fn(x, y, z) for each group of points; zs may be null. The last group is filled up with its last
        // point
        template <typename Fn>
        void eachGroup(const float* xs, const float* ys, const float* zs, float* out, std::size_t count,
                       Fn&& fn) {
            constexpr auto kGroup = static_cast<std::size_t>(kLanes);
            std::size_t i = 0;
            for (; i + kGroup <= count; i += kGroup) {
                fn(Floats::load(xs + i), Floats::load(ys + i), zs ? Floats::load(zs + i) : Floats(0.0f))
                    .store(out + i);
            }
            if (i == count) return;
            float x[kGroup], y[kGroup], z[kGroup] = {}, results[kGroup];
            for (std::size_t lane = 0; lane < kGroup; ++lane) {
                const std::size_t point = std::min(i + lane, count - 1);
                x[lane] = xs[point];
                y[lane] = ys[point];
                if (zs) z[lane] = zs[point];
            }
            fn(Floats::load(x), Floats::load(y), Floats::load(z)).store(results);
            for (std::size_t lane = 0; i + lane < count; ++lane) out[i + lane] = results[lane];
        }

        void fractalBatch(const Noise& noise, Octaves octaves, NoiseType type, const float* xs,
                          const float* ys, const float* zs, float* out, std::size_t count,
                          const FractalSettings& settings) {
            const Batch batch(noise.permutationTable());
            eachGroup(xs, ys, zs, out, count, [&](Floats x, Floats y, Floats z) {
                Floats sum = 0.0f;
                float amplitude = 1.0f, norm = 0.0f, frequency = settings.frequency;
                for (int octave = 0; octave < std::max(settings.octaves, 1); octave++) {
                    const Floats at = x * frequency + static_cast<float>(octave) * 17.31f;
                    Floats n = zs ? batch.sample(type, at, y * frequency, z * frequency)
                                  : batch.sample(type, at, y * frequency);
                    if (octaves == Octaves::Ridged) {
                        n = Floats(1.0f) - abs(n);
                        n = n * n;
                    } else if (octaves == Octaves::Billow) {
                        n = abs(n) * 2.0f - 1.0f;
                    }
                    sum = sum + n * amplitude;
                    norm += amplitude;
                    amplitude *= settings.gain;
                    frequency *= settings.lacunarity;
                }
                return norm > 0.0f ? sum / norm : Floats(0.0f);
            });
        }
    }

    void Noise::sample(NoiseType type, const float* xs, const float* ys, float* out,
                       std::size_t count) const {
        const Batch batch(m_perm);
        eachGroup(xs, ys, nullptr, out, count,
                  [&](Floats x, Floats y, Floats) { return batch.sample(type, x, y); });
    }

    void Noise::sample(NoiseType type, const float* xs, const float* ys, const float* zs, float* out,
                       std::size_t count) const {
        const Batch batch(m_perm);
        eachGroup(xs, ys, zs, out, count,
                  [&](Floats x, Floats y, Floats z) { return batch.sample(type, x, y, z); });
    }
#else
    namespace {
        void fractalBatch(const Noise& noise, Octaves octaves, NoiseType type, const float* xs,
                          const float* ys, const float* zs, float* out, std::size_t count,
                          const FractalSettings& settings) {
            for (std::size_t i = 0; i < count; i++) {
                switch (octaves) {
                case Octaves::Fbm:
                    out[i] = zs ? noise.fbm(type, xs[i], ys[i], zs[i], settings)
                                : noise.fbm(type, xs[i], ys[i], settings);
                    break;
                case Octaves::Ridged: out[i] = noise.ridged(type, xs[i], ys[i], settings); break;
                case Octaves::Billow: out[i] = noise.billow(type, xs[i], ys[i], settings); break;
                }
            }
        }
    }

    void Noise::sample(NoiseType type, const float* xs, const float* ys, float* out,
                       std::size_t count) const {
        for (std::size_t i = 0; i < count; i++) out[i] = sample(type, xs[i], ys[i]);
    }

    void Noise::sample(NoiseType type, const float* xs, const float* ys, const float* zs, float* out,
                       std::size_t count) const {
        for (std::size_t i = 0; i < count; i++) out[i] = sample(type, xs[i], ys[i], zs[i]);
    }
#endif

    void Noise::fbmBatch(NoiseType type, const float* xs, const float* ys, float* out, std::size_t count,
                         const FractalSettings& settings) const {
        fractalBatch(*this, Octaves::Fbm, type, xs, ys, nullptr, out, count, settings);
    }

    void Noise::fbmBatch(NoiseType type, const float* xs, const float* ys, const float* zs, float* out,
                         std::size_t count, const FractalSettings& settings) const {
        fractalBatch(*this, Octaves::Fbm, type, xs, ys, zs, out, count, settings);
    }

    void Noise::ridgedBatch(NoiseType type, const float* xs, const float* ys, float* out, std::size_t count,
                            const FractalSettings& settings) const {
        fractalBatch(*this, Octaves::Ridged, type, xs, ys, nullptr, out, count, settings);
    }

    void Noise::billowBatch(NoiseType type, const float* xs, const float* ys, float* out, std::size_t count,
                            const FractalSettings& settings) const {
        fractalBatch(*this, Octaves::Billow, type, xs, ys, nullptr, out, count, settings);
    }
}
