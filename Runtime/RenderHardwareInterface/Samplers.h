#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class DescriptorHeap;

    // サンプラのヒープの決まった番号。シェーダには、ルート定数で渡す。
    constexpr uint32_t POINT_SAMPLER_INDEX = 0;
    constexpr uint32_t LINEAR_SAMPLER_INDEX = 1;

    // 点と線形の 2 つを、アドレスはクランプで、上の番号に作る。
    void CreateDefaultSamplers(Device& device, DescriptorHeap& heap);
}
