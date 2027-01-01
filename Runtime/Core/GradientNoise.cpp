#include "pch.h"
#include "Core/GradientNoise.h"

#include "Core/Hash64.h"
#include "Core/Math.h"

namespace SDEngine
{
    namespace
    {
        constexpr float MAX_POSITION = 0x1p24f;

        // 立方体の 12 の辺の向き。
        constexpr std::array<Float3, 12> GRADIENTS = {{{1.0f, 1.0f, 0.0f},
                                                       {-1.0f, 1.0f, 0.0f},
                                                       {1.0f, -1.0f, 0.0f},
                                                       {-1.0f, -1.0f, 0.0f},
                                                       {1.0f, 0.0f, 1.0f},
                                                       {-1.0f, 0.0f, 1.0f},
                                                       {1.0f, 0.0f, -1.0f},
                                                       {-1.0f, 0.0f, -1.0f},
                                                       {0.0f, 1.0f, 1.0f},
                                                       {0.0f, -1.0f, 1.0f},
                                                       {0.0f, 1.0f, -1.0f},
                                                       {0.0f, -1.0f, -1.0f}}};

        // 1 つの軸の、格子の番号と、両側の角の重み。
        struct Axis
        {
            explicit Axis(float position) noexcept
            {
                const float floor = std::floor(position);
                const float t = position - floor;
                const float fade = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
                const float slope = 30.0f * t * t * (t - 1.0f) * (t - 1.0f);
                // 負の番号も、つながったまま 32 ビットに収めるため、整数を経て変換する。
                this->cell = static_cast<uint32_t>(static_cast<int64_t>(floor));
                this->offsets = {t, t - 1.0f};
                this->weights = {1.0f - fade, fade};
                this->slopes = {-slope, slope};
            }

            uint32_t cell = 0;
            std::array<float, 2> offsets{};
            std::array<float, 2> weights{};
            std::array<float, 2> slopes{};
        };

        [[nodiscard]] const Float3& GetGradient(uint64_t hash, uint32_t index) noexcept
        {
            constexpr uint64_t MASK = (1ull << 21) - 1;
            return GRADIENTS[(((hash >> (21 * index)) & MASK) * GRADIENTS.size()) >> 21];
        }

        // 3 つの乱数を並べたベクトルの curl。積の微分で求めるので、差分の誤差が無い。
        [[nodiscard]] Float3 EvaluateCurl(const Float3& position, uint32_t seed) noexcept
        {
            const Axis x(position.x);
            const Axis y(position.y);
            const Axis z(position.z);
            Float3 curl;
            for (uint32_t i = 0; i < 2; ++i)
            {
                const uint64_t x_hash = Mix64((static_cast<uint64_t>(seed) << 32) | (x.cell + i));
                for (uint32_t j = 0; j < 2; ++j)
                {
                    for (uint32_t k = 0; k < 2; ++k)
                    {
                        const uint64_t hash =
                            Mix64(x_hash ^ ((static_cast<uint64_t>(y.cell + j) << 32) | (z.cell + k)));
                        const Float3& a = GetGradient(hash, 0);
                        const Float3& b = GetGradient(hash, 1);
                        const Float3& c = GetGradient(hash, 2);
                        const Float3 offset{x.offsets[i], y.offsets[j], z.offsets[k]};
                        const Float3 value{Dot(a, offset), Dot(b, offset), Dot(c, offset)};
                        const float weight = x.weights[i] * y.weights[j] * z.weights[k];
                        const Float3 slope{x.slopes[i] * y.weights[j] * z.weights[k],
                                           x.weights[i] * y.slopes[j] * z.weights[k],
                                           x.weights[i] * y.weights[j] * z.slopes[k]};
                        curl.x += slope.y * value.z - slope.z * value.y + weight * (c.y - b.z);
                        curl.y += slope.z * value.x - slope.x * value.z + weight * (a.z - c.x);
                        curl.z += slope.x * value.y - slope.y * value.x + weight * (b.x - a.y);
                    }
                }
            }
            return curl;
        }

        [[nodiscard]] bool IsInRange(float value) noexcept
        {
            return std::abs(value) < MAX_POSITION;
        }
    }

    Vector3 EvaluateCurlNoise(const Vector3& position, uint32_t seed, int32_t octaves)
    {
        // NaN は比較が偽になるので、ここで落ちる。
        if (!IsInRange(position.x) || !IsInRange(position.y) || !IsInRange(position.z))
        {
            return {};
        }
        Float3 sum;
        Float3 scaled{position.x, position.y, position.z};
        float amplitude = 1.0f;
        float total = 0.0f;
        for (int32_t i = 0; i < octaves; ++i)
        {
            // 幅は半分になるが、位置を 2 倍に縮めた分だけ微分が 2 倍になる。打ち消し合うので、そのまま足す。
            sum = Add(sum, EvaluateCurl(scaled, seed + static_cast<uint32_t>(i)));
            total += amplitude;
            amplitude *= 0.5f;
            scaled = Scale(scaled, 2.0f);
        }
        return ToVector3(Scale(sum, 1.0f / total));
    }
}
