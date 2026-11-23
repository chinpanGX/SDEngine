#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class DescriptorHeap;

    // サンプラのヒープの決まった番号。シェーダには、ルート定数で渡す。
    constexpr uint32_t POINT_SAMPLER_INDEX = 0;
    constexpr uint32_t LINEAR_SAMPLER_INDEX = 1;
    // 線形で、アドレスは繰り返す（glTF のテクスチャ。UV が 0 から 1 の外へ出る）。
    constexpr uint32_t LINEAR_WRAP_SAMPLER_INDEX = 2;

    // 影の比較用（線形のフィルタで、深度の比較 GREATER_EQUAL。アドレスはクランプ。Reverse-Z
    // なので、参照の深度が保存の深度以上なら 1）。
    constexpr uint32_t SHADOW_COMPARISON_SAMPLER_INDEX = 3;

    // 点と線形の 2 つを、アドレスはクランプで、線形の繰り返しと影の比較を 1 つずつ、上の番号に作る。
    void CreateDefaultSamplers(Device& device, DescriptorHeap& heap);
}
