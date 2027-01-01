#pragma once

#include <cstdint>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::RenderPipeline
{
    // 番号は、Scene の ParticleSortMode と同じ（RenderPipeline は Scene を参照しないので、ここにも置く）。
    enum class ParticleSortMode : int32_t
    {
        None,
        ByDistance,
        OldestInFront,
        YoungestInFront,
    };

    // 粒 1 つ。世界の座標。Particles.hlsl と同じ並び。
    struct ParticleDrawData
    {
        Vector3 position;
        // 四角の幅。負なら、絵を左右に反転する。
        float width = 1.0f;
        // リニア、乗算していない色。
        Color color;
        // ラジアン。正は、カメラから見て時計回り。
        float rotation = 0.0f;
        float age = 0.0f;
        // Texture Sheet Animation のコマ。
        float frame = 0.0f;
        // 四角の高さ。負なら、絵を上下に反転する。
        float height = 1.0f;
    };
    static_assert(sizeof(ParticleDrawData) == 48);

    // Particle System 1 つ。1 回の描画でまとめて描く。
    struct ParticleBatch
    {
        // RenderScene::particles の中の範囲。出た順に並ぶ。
        uint32_t first_particle = 0;
        uint32_t particle_count = 0;
        // 既定の材質は、番号まで見ないと引けないので、参照のまま持つ。
        AssetRef material;
        ParticleSortMode sort_mode = ParticleSortMode::None;
        // 画面での大きさの最小と最大（画面の幅の割合）。
        float min_screen_size = 0.0f;
        float max_screen_size = 0.5f;
        // 半透明の並びで使う、部品の位置。
        Vector3 center;
        // 絵を分ける数（Texture Sheet Animation）。1 と 1 なら、絵の全体を貼る。
        uint32_t sheet_columns = 1;
        uint32_t sheet_rows = 1;
    };

    // 部品ごとにリングへ 1 つ書く。Particles.hlsl と同じ並び。
    struct ParticleBatchConstants
    {
        Float4 base_color;
        Float4 emission_color;
        Float3 camera_right;
        // 投影の行列の m[0][0]。画面の幅の割合を求めるため。
        float projection_x = 1.0f;
        Float3 camera_up;
        float min_screen_size = 0.0f;
        float max_screen_size = 0.5f;
        uint32_t base_texture = 0;
        // ParticleBlendMode の番号。
        uint32_t blend_mode = 0;
        // リングの中の、並べたあとの最初の粒の場所。
        uint32_t particle_offset = 0;
        uint32_t sheet_columns = 1;
        uint32_t sheet_rows = 1;
        uint32_t padding[2] = {};
    };
    static_assert(sizeof(ParticleBatchConstants) == 96);
}
