#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeProfile.h"

namespace SDEngine::RenderPipeline
{
    // Profile のドキュメントの digest（21_通信と同期 3.4 節の digest、N-21-03）。
    // 並び: オーバーライドの数、そのあとオーバーライドごとに、型名 + 0x00、m_Active、型情報の順の各パラメータの
    // （override の 1 バイト + 値のバイト列）。型情報に無い型とパラメータは、読み込みで捨てているので含まれない。
    // 値は HashDocument("VolumeProfile", ...)。C# の VolumeProfileDigest.Compute と同じ手順で、
    // 共有のテスト用データで一致を確かめる（X-17）。
    [[nodiscard]] uint64_t ComputeVolumeProfileDigest(const VolumeProfile& profile);

    inline constexpr const char* VOLUME_PROFILE_KIND = "VolumeProfile";
}
