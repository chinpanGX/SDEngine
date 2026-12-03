#pragma once

#include <cstdio>
#include <optional>
#include <string>

#include <windows.h>

#include <d3d12.h>

#include "RenderHardwareInterface/Device.h"

namespace SDEngine::Tests
{
    // 環境の判定を偽にする試験用の環境変数（NFR-01 の受け入れ 2）。"1" なら、DXR
    // に対応していても対応しないものとして扱う。 RunTests.bat の環境の節も、同じ名前を見る。
    inline constexpr const char* FORCE_NO_RAYTRACING_VARIABLE = "SDENGINE_FORCE_NO_RAYTRACING";

    // RT のテスト（スイート RequiresRaytracing、名前に [rt]）を回せないときの理由。回せるなら nullopt。
    // 理由があれば、テストは「RT-SKIP: <理由>」の行を出して終える。RunTests.bat がその行を見て [SKIP] にする。
    inline std::optional<std::string> GetRaytracingSkipReason(const RenderHardwareInterface::Device& device)
    {
        char value[8] = {};
        if (GetEnvironmentVariableA(FORCE_NO_RAYTRACING_VARIABLE, value, sizeof(value)) > 0 &&
            std::string(value) == "1")
        {
            return std::string(FORCE_NO_RAYTRACING_VARIABLE) + "=1 forces the environment check to fail";
        }
        if (!RenderHardwareInterface::SupportsRayQuery(const_cast<RenderHardwareInterface::Device&>(device)))
        {
            return "the GPU does not support DXR Tier 1.1 (RaytracingTier " +
                   std::to_string(static_cast<uint32_t>(device.GetRaytracingTier())) + ")";
        }
        return std::nullopt;
    }

    // RT を使うテストの先頭で呼ぶ。回せないときは「RT-SKIP: <理由>」の行を出して true を返す（テストはそこで終える）。
    [[nodiscard]] inline bool SkipWithoutRaytracing(const RenderHardwareInterface::Device& device)
    {
        const std::optional<std::string> reason = GetRaytracingSkipReason(device);
        if (reason)
        {
            std::fputs(("RT-SKIP: " + *reason + "\n").c_str(), stdout);
        }
        return reason.has_value();
    }
} // namespace SDEngine::Tests
