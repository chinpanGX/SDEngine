#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
}

namespace SDEngine
{
    struct TestSceneImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        // 上の行から詰めた RGBA8。
        std::vector<uint8_t> pixels;
    };

    // frame_count 回描き、最後のフレームを読み戻して返す。失敗の理由はログに書いてから返す。
    using RenderTestSceneFunction = Result<TestSceneImage> (*)(RenderHardwareInterface::Device& device,
                                                               uint32_t frame_count);

    struct TestScene
    {
        std::string_view name;
        RenderTestSceneFunction render = nullptr;
    };

    // C++ で組み立てたテストシーンの表（D-TST-09）。シーンのファイル（FR-ECS-06、FR-EDT-09）ができたら、
    // Tests/Scenes/<名前>.scene を読む形に置き換える。
    [[nodiscard]] std::optional<TestScene> FindTestScene(std::string_view name);
}