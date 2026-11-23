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
    // --compare-variants の本体（FR-RG-07）。同じシーンを、設定の値 A、B で順に描き、最後のフレームの画像を
    // CompareImages で比べる（golden は使わない）。許容値は tolerances.json の画像テストの行。--pass-timings
    // があれば、設定ごとの GPU フレーム時間と Render Graph の方式と本数も、その JSON
    // に書く。終了コードを返す（ExitCodes.h。D-ENG-57）。 request は、--scene と --resolution
    // などを当てたもの（barrier_mode、pass_timings、barrier_report は、ここで差し替える）。
    [[nodiscard]] int32_t RunVariantComparison(RenderHardwareInterface::Device& device,
                                               const CommandLineOptions& options, RenderTestSceneFunction scene,
                                               const TestSceneRequest& request);
}
