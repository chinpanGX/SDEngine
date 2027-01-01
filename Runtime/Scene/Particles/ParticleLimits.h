#pragma once

#include <cstdint>
#include <limits>

namespace SDEngine::Scene
{
    // 項目 1 つの、有限でないときに替える値と、下限と上限。
    struct ParticleLimit
    {
        float default_value = 0.0f;
        float min = std::numeric_limits<float>::lowest();
        float max = std::numeric_limits<float>::max();
    };

    // MinMaxCurve の項目は、求めた後の値を止める。scalar や曲線の点を先に止めると、2 つの値の間の結果が変わるため。
    // 範囲の無い項目も定数を持つ。有限でない値が、粒の位置や大きさに入らないようにするため。
    inline constexpr ParticleLimit PARTICLE_DURATION{.default_value = 5.0f, .min = 0.05f, .max = 100000.0f};
    inline constexpr ParticleLimit PARTICLE_START_LIFETIME{.default_value = 5.0f, .min = 0.0001f};
    inline constexpr ParticleLimit PARTICLE_SIMULATION_SPEED{.default_value = 1.0f, .min = 0.0f};
    inline constexpr ParticleLimit PARTICLE_RATE_OVER_TIME{.default_value = 10.0f, .min = 0.0f, .max = 10000000.0f};
    inline constexpr ParticleLimit PARTICLE_SHAPE_RADIUS{.default_value = 1.0f, .min = 0.0001f};
    inline constexpr ParticleLimit PARTICLE_SHAPE_RADIUS_THICKNESS{.default_value = 1.0f, .min = 0.0f, .max = 1.0f};
    inline constexpr ParticleLimit PARTICLE_SHAPE_ANGLE{.default_value = 25.0f, .min = 0.0f, .max = 90.0f};
    inline constexpr ParticleLimit PARTICLE_SHAPE_ARC{.default_value = 360.0f, .min = 0.0f, .max = 360.0f};
    inline constexpr ParticleLimit PARTICLE_BURST_TIME{.default_value = 0.0f, .min = 0.0f};
    // 四捨五入の前の数。
    inline constexpr ParticleLimit PARTICLE_BURST_COUNT{.default_value = 30.0f, .min = 0.0f};
    inline constexpr ParticleLimit PARTICLE_BURST_INTERVAL{.default_value = 0.01f, .min = 0.01f};
    inline constexpr ParticleLimit PARTICLE_BURST_PROBABILITY{.default_value = 1.0f, .min = 0.0f, .max = 1.0f};
    inline constexpr ParticleLimit PARTICLE_START_DELAY{.default_value = 0.0f, .min = 0.0f};
    inline constexpr ParticleLimit PARTICLE_START_SPEED{.default_value = 5.0f};
    inline constexpr ParticleLimit PARTICLE_START_SIZE{.default_value = 1.0f};
    inline constexpr ParticleLimit PARTICLE_START_ROTATION{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_GRAVITY_MODIFIER{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_RATE_OVER_DISTANCE{.default_value = 0.0f};
    // Vector3 の項目は、要素ごとに止める。
    inline constexpr ParticleLimit PARTICLE_SHAPE_POSITION{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_SHAPE_ROTATION{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_SHAPE_SCALE{.default_value = 1.0f};
    inline constexpr ParticleLimit PARTICLE_SIZE_OVER_LIFETIME{.default_value = 1.0f};
    inline constexpr ParticleLimit PARTICLE_ROTATION_OVER_LIFETIME{.default_value = 45.0f};
    // 全部のコマに対する割合。1 は最初のコマへ戻るので、上限は 1 より少し小さい。
    inline constexpr ParticleLimit PARTICLE_TEXTURE_SHEET_FRAME_OVER_TIME{
        .default_value = 0.9999f, .min = 0.0f, .max = 0.9999f};
    inline constexpr ParticleLimit PARTICLE_TEXTURE_SHEET_START_FRAME{
        .default_value = 0.0f, .min = 0.0f, .max = 0.9999f};
    inline constexpr ParticleLimit PARTICLE_VELOCITY_OVER_LIFETIME{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_FORCE_OVER_LIFETIME{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_LIMIT_VELOCITY_SPEED{.default_value = 1.0f, .min = 0.0f};
    inline constexpr ParticleLimit PARTICLE_LIMIT_VELOCITY_DAMPEN{.default_value = 0.0f, .min = 0.0f, .max = 1.0f};
    inline constexpr ParticleLimit PARTICLE_LIMIT_VELOCITY_DRAG{.default_value = 0.0f, .min = 0.0f};
    inline constexpr ParticleLimit PARTICLE_NOISE_STRENGTH{.default_value = 1.0f};
    inline constexpr ParticleLimit PARTICLE_NOISE_FREQUENCY{.default_value = 0.5f, .min = 0.0001f};
    inline constexpr ParticleLimit PARTICLE_COLLISION_DAMPEN{.default_value = 0.0f, .min = 0.0f, .max = 1.0f};
    inline constexpr ParticleLimit PARTICLE_COLLISION_BOUNCE{.default_value = 1.0f, .min = 0.0f, .max = 2.0f};
    inline constexpr ParticleLimit PARTICLE_COLLISION_LIFETIME_LOSS{.default_value = 0.0f, .min = 0.0f, .max = 1.0f};
    inline constexpr ParticleLimit PARTICLE_COLLISION_RADIUS_SCALE{.default_value = 1.0f, .min = 0.0001f};
    inline constexpr ParticleLimit PARTICLE_SUB_EMITTER_PROBABILITY{.default_value = 1.0f, .min = 0.0f, .max = 1.0f};
    inline constexpr ParticleLimit PARTICLE_MIN_SIZE{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_MAX_SIZE{.default_value = 0.5f};
    inline constexpr ParticleLimit PARTICLE_SPEED_SCALE{.default_value = 0.0f};
    inline constexpr ParticleLimit PARTICLE_LENGTH_SCALE{.default_value = 2.0f};

    // value が有限でなければ default_value。有限なら min〜max に収める。
    // 無限大を端に止めないのは、壊れた値を、端の値として使い続けないため。
    [[nodiscard]] float LimitParticleValue(float value, const ParticleLimit& limit) noexcept;
    // Max Particles と Burst の回数。負の値は 0。
    [[nodiscard]] int32_t LimitParticleCount(int32_t value) noexcept;

    inline constexpr int32_t MAX_TEXTURE_SHEET_TILES = 511;
    // Texture Sheet Animation の縦か横の数を、1〜MAX_TEXTURE_SHEET_TILES に収める。
    [[nodiscard]] int32_t LimitTextureSheetTiles(int32_t value) noexcept;

    inline constexpr int32_t MAX_NOISE_OCTAVES = 4;
    // Noise の重ねる数を、1〜MAX_NOISE_OCTAVES に収める。
    [[nodiscard]] int32_t LimitNoiseOctaves(int32_t value) noexcept;
}
