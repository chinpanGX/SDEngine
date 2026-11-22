#pragma once

#include <cstdint>
#include <filesystem>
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

    // テストシーンが、描くのに要るデータ（Sponza など）が無いときに返すエラー。Runtime.exe は理由付きの SKIP
    // の終了コード 5 で終える（D-ENG-57）。
    constexpr HRESULT TEST_SCENE_DATA_MISSING = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x5D01);

    // Tests/Data/ の場所を差し替える（--data-dir）。差し替えなければ、exe の場所から上へたどって SDEngine.slnx を探し、
    // その直下の Tests/Data/ を使う。
    void SetTestDataDirectory(std::filesystem::path directory);

    // frame_count 回描き、最後のフレームを読み戻して返す。失敗の理由はログに書いてから返す。
    using RenderTestSceneFunction = Result<TestSceneImage> (*)(RenderHardwareInterface::Device& device,
                                                               uint32_t frame_count);

    // C++ で組み立てたテストシーンの表（D-TST-09）。シーンのファイル（FR-ECS-06、FR-EDT-09）ができたら、
    // Tests/Scenes/<名前>.scene を読む形に置き換える。
    [[nodiscard]] std::optional<RenderTestSceneFunction> FindTestScene(std::string_view name);
}
