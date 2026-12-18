#pragma once

#include <cstdint>

#include "Runtime/CommandLine.h"
#include "Runtime/TestScenes.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
}

namespace SDEngine
{
    // --compare-variants の本体。同じシーンを、設定の値 A、B で順に描き、最後のフレームの画像を
    // CompareImages で比べる（golden は使わない）。許容値は tolerances.json の画像テストの行。--pass-timings
    // があれば、設定ごとの GPU フレーム時間と Render Graph の方式と本数も、その JSON
    // に書く。終了コードを返す（ExitCodes.h）。 request は、--scene と --resolution
    // などを当てたもの（barrier_mode、pass_timings、barrier_report は、ここで差し替える）。
    // --pass-timings と --variant-repeat があれば、2 つの設定を交互にその回数ずつ描き、回ごとの時間と重なり、
    // その中央値、中央値どうしの比を書く。画像の比べは、各設定の 1 回目の画像で行う。
    [[nodiscard]] int32_t RunVariantComparison(RenderHardwareInterface::Device& device,
                                               const CommandLineOptions& options, RenderTestSceneFunction scene,
                                               const TestSceneRequest& request);
}
