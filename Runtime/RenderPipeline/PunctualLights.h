#pragma once

#include <cstdint>
#include <span>

#include "Core/Math.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    constexpr uint32_t PUNCTUAL_LIGHT_POINT = 0;
    constexpr uint32_t PUNCTUAL_LIGHT_SPOT = 1;

    // Point と Spot の 1 灯分（64 バイト）。アップロードのリングに並べて書き、シェーダが ByteAddressBuffer で読む。
    // Shaders/ClusteredLighting.hlsli の LoadPunctualLight と同じ並び。
    struct PunctualLightGpu
    {
        Float3 position;
        float range = 0.0f;
        // 色 x 光度（cd）。Point と Spot は lm で持つ強さを cd に変えて詰める（LumensToCandela）。
        Float3 radiance;
        // Spot の滑らかな縁。saturate(cos * spot_angle_scale + spot_angle_offset) の 2 乗（SpotAttenuation）。
        float spot_angle_scale = 0.0f;
        // Spot の向き（光源から外へ向かう単位ベクトル）。Point は 0。
        Float3 spot_direction;
        float spot_angle_offset = 0.0f;
        // Spot の外側の角度の半分の cos（クラスタとの交差の判定に使う）。Point は -1。
        float cos_outer_angle = -1.0f;
        uint32_t type = PUNCTUAL_LIGHT_POINT;
        // 影のタイル（ShadowTileGpu の並びの番号。Point は 6 枚の先頭）。影が無いときは 0xFFFFFFFF。
        uint32_t shadow_index = 0xFFFFFFFFu;
        uint32_t padding = 0;
    };
    static_assert(sizeof(PunctualLightGpu) == 64);

    // 光束（lm）から光度（cd）へ。点光源は全方向に同じなので 4π で割る。Spot も、円錐の角度を変えても明るさが変わらない
    // ように、円錐の立体角ではなく、点光源と同じ 4π で割る。
    [[nodiscard]] float LumensToCandela(float lumens) noexcept;

    // 距離による減衰。逆 2 乗に、range で 0 へ落とす窓関数 saturate(1 - (d / range)^4)^2 を掛ける
    // （窓関数は、Karis の Real Shading in Unreal Engine 4（2013）の式）。
    [[nodiscard]] float DistanceAttenuation(float distance, float range) noexcept;

    // Spot の円錐の縁の減衰。内側と外側の角度の cos のあいだを 0〜1 にして、2 乗する（Lagarde と de Rousiers の
    // Moving Frostbite to PBR（2014）の式。glTF の KHR_lights_punctual の仕様も同じ式）。
    // cos_angle は、光源から面へ向かう向きと Spot の向きの内積。
    [[nodiscard]] float SpotAttenuation(float cos_angle, float spot_angle_scale, float spot_angle_offset) noexcept;

    // scene の Point と Spot を out に詰めて、詰めた数を返す（out の大きさを超えた分は無視する）。
    [[nodiscard]] uint32_t PackPunctualLights(const RenderScene& scene, std::span<PunctualLightGpu> out);

    // ライトを囲む球（ビュー空間）。Point は range の球、Spot は円錐（軸の長さ range）を囲む球。
    struct LightSphere
    {
        Float3 center;
        float radius = 0.0f;
    };
    [[nodiscard]] LightSphere ComputeLightBoundingSphere(const PunctualLightGpu& light, const Matrix4x4& view) noexcept;

    // 球と、軸に平行な箱が重なるか（接するときも重なる）。
    [[nodiscard]] bool SphereIntersectsBounds(const LightSphere& sphere, const Float3& min, const Float3& max) noexcept;
}
