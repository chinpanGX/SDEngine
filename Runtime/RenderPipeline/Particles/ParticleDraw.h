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

    // 番号は、Scene の ParticleRenderMode と同じ。
    enum class ParticleRenderMode : int32_t
    {
        Billboard,
        Stretch,
        HorizontalBillboard,
        VerticalBillboard,
        Mesh,
    };

    // 番号は、Scene の ParticleRenderAlignment と同じ。
    enum class ParticleRenderAlignment : int32_t
    {
        View,
        World,
        Local,
        Facing,
        Velocity,
    };

    // 点の計算の種類。ParticleGeometry.hlsli と同じ番号。
    enum class ParticleGeometry : uint32_t
    {
        // 部品の向き（basis）の四角。
        Quad,
        // 世界の軸の四角。拡大を、世界の軸ごとに掛ける。
        WorldQuad,
        // 水平か垂直の四角。大きさが 1/√2。
        FlatQuad,
        FacingQuad,
        VelocityQuad,
        Stretched,
        // 部品の向き（basis）のメッシュ。
        Mesh,
        FacingMesh,
        VelocityMesh,
    };

    // 粒 1 つ。世界の座標。ParticleGeometry.hlsli と同じ並び。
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
        // 世界の速度。Velocity over Lifetime と Noise を含む。
        Vector3 velocity;
        // 拡大を掛ける前の、粒の大きさ。
        float size = 1.0f;
        // Mesh を回す軸。長さ 1。
        Vector3 rotation_axis{0.0f, 1.0f, 0.0f};
        float padding = 0.0f;
    };
    static_assert(sizeof(ParticleDrawData) == 80);

    // Particle System 1 つ。1 回の描画（Mesh は、メッシュの部分ごとに 1 回）でまとめて描く。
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
        ParticleRenderMode render_mode = ParticleRenderMode::Billboard;
        ParticleRenderAlignment render_alignment = ParticleRenderAlignment::View;
        float speed_scale = 0.0f;
        float length_scale = 2.0f;
        // Render Alignment が Local のときの向き。部品の位置と回転だけの行列。
        Matrix4x4 world;
        // 粒の大きさに掛ける、軸ごとの拡大。
        Vector3 size_scale{1.0f, 1.0f, 1.0f};
        // Mesh のときだけ使う。RenderMeshItem の model と mesh と同じ番号。
        uint32_t model = 0;
        uint32_t mesh = 0;
    };

    // 描画の項目ごとにリングへ 1 つ書く。ParticleGeometry.hlsli と同じ並び。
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
        // 不透明の物との境目のぼかし。深度の差（m）が near_fade 以下で消える。
        float soft_near_fade = 0.0f;
        // 1 ÷ (far - near)。0 なら、ぼかさない。
        float soft_inverse_range = 0.0f;
        // 部品ごとに決まる向き。使わない種類では、単位の行列。
        Float3 basis_right;
        float speed_scale = 0.0f;
        Float3 basis_up;
        float length_scale = 2.0f;
        Float3 basis_forward;
        uint32_t geometry = 0;
        Float3 size_scale{1.0f, 1.0f, 1.0f};
        // 粒 1 つの頂点の数。四角は 6、メッシュはインデックスの数。
        uint32_t vertices_per_particle = 6;
        // ここから下は、光を受ける材質だけが使う。
        float metallic = 0.0f;
        float smoothness = 0.5f;
        float normal_scale = 1.0f;
        // 法線の画像の SRV の番号。0xFFFFFFFF なら無し。
        uint32_t normal_texture = 0xFFFFFFFFu;
    };
    static_assert(sizeof(ParticleBatchConstants) == 176);
}
