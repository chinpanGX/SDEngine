#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "Core/Result.h"

#include "Runtime/TestScenes.h"

namespace SDEngine
{
    // 画像テストの許容値（tolerances.json の image_test.*。0〜1 の誤差）。--compare と --compare-variants
    // が同じ値を使う。
    struct ImageTolerance
    {
        double mean_absolute_error = 0.0;
        double max_error = 0.0;
    };

    [[nodiscard]] Result<ImageTolerance, std::string> LoadImageTolerance(const std::filesystem::path& path);

    // --compare の本体（候補の PNG と、描いた画像を比べる）。終了コードを返す（ExitCodes.h）。
    // 候補のフォルダの manifest.json と、その 1 つ上の tolerances.json を読む（FR-TST-01）。
    // debug_message_count は、描いている間の Debug Layer のエラーと警告の数。
    [[nodiscard]] int32_t CompareWithCandidate(const TestSceneImage& image, const std::filesystem::path& candidate,
                                               std::string_view gpu_name, std::string_view driver_version,
                                               uint32_t debug_message_count);
}
