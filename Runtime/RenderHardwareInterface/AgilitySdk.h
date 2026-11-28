#pragma once

#include <cstdint>
#include <string>

#include "Core/Result.h"

namespace SDEngine::RenderHardwareInterface
{
    struct AgilitySdkVersion
    {
        uint32_t major = 0;
        uint32_t minor = 0;
        uint32_t build = 0;
        uint32_t revision = 0;
        // 読み込まれた D3D12Core.dll の場所（UTF-8）。
        std::string path;
    };

    // Agility SDK の 620 が exe の隣の D3D12 から読まれたかを確かめるために使う。
    // D3D12Core.dll は最初のデバイスを作ったときに読まれるので、デバイスを作ってから呼ぶ。
    // 読まれていなければ HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND) を返す。
    [[nodiscard]] Result<AgilitySdkVersion> GetLoadedAgilitySdkVersion();
}
