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

    // 点と線形の 2 つを、アドレスはクランプで、線形の繰り返しを 1 つ、上の番号に作る。
    void CreateDefaultSamplers(Device& device, DescriptorHeap& heap);
}
