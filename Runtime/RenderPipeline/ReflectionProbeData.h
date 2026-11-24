#pragma once

#include <cstddef>
#include <optional>
#include <span>

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // RenderScene に入れる Reflection Probe の描画用データ（FR-RND-05）。RenderPipeline は Scene
    // を参照しない（D-ENG-52）。 箱はワールドの軸に沿った箱（中心と全体の大きさ）。回転と拡大縮小は RenderExtractSystem
    // が捨てて、大きさに掛ける。
    struct ReflectionProbeData
    {
        // 箱の中心（プローブの位置 + box_offset）。
        Float3 box_center = {0, 0, 0};
        // 箱の全体の大きさ（box_size × ワールドの拡大縮小の絶対値）。
        Float3 box_size = {10, 10, 10};
        // Box Projection を使うか。
        bool box_projection = false;
        // キャプチャする位置（プローブの位置）。
        Float3 capture_position = {0, 0, 0};
    };

    // 太陽（シーンで最も明るい Directional Light。FR-RND-05 の決めたこと 5）。
    struct RenderSun
    {
        // 面から光源への向き（正規化済み）。
        Float3 to_light = {0, 1, 0};
        Float3 color = {1, 1, 1};
        // 照度（lux）。
        float intensity = 0.0f;
    };

    // 画素に使う Reflection Probe の選択結果（番号と重み。今は重み 1 の 1 つ。2 つのブレンドを足すときは数を増やす）。
    struct ReflectionProbeSelection
    {
        size_t index = 0;
        float weight = 1.0f;
    };

    // position を含む箱のうち、体積が最も小さい Reflection Probe を選ぶ。体積が同じなら先（Hierarchy の順）のもの。
    // どの箱にも入らなければ空（環境キューブを使う）。
    [[nodiscard]] inline std::optional<ReflectionProbeSelection> SelectReflectionProbe(
        std::span<const ReflectionProbeData> probes, const Float3& position) noexcept
    {
        std::optional<ReflectionProbeSelection> best;
        float best_volume = 0.0f;
        for (size_t index = 0; index < probes.size(); ++index)
        {
            const ReflectionProbeData& probe = probes[index];
            const auto inside = [](float value, float center, float size) {
                return value >= center - 0.5f * size && value <= center + 0.5f * size;
            };
            if (!inside(position.x, probe.box_center.x, probe.box_size.x) ||
                !inside(position.y, probe.box_center.y, probe.box_size.y) ||
                !inside(position.z, probe.box_center.z, probe.box_size.z))
            {
                continue;
            }
            const float volume = probe.box_size.x * probe.box_size.y * probe.box_size.z;
            if (!best || volume < best_volume)
            {
                best = ReflectionProbeSelection{.index = index};
                best_volume = volume;
            }
        }
        return best;
    }
}
