#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "Asset/Vrm/AnimationClip.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    struct VrmaImportError
    {
        HRESULT code = E_FAIL;
        // 失敗の理由（読まない補間があるときは、その名前を含む）。
        std::string reason;
    };

    // .vrma（VRM Animation。glTF 2.0 のバイナリ ＋ VRMC_vrm_animation）を読み、CPU のデータだけを返す。パスは UTF-8。
    // Humanoid のボーンのノードの rotation と translation のチャンネルを読む。座標は左手系にする（D-CNV-01）。
    // 補間が LINEAR 以外（STEP、CUBICSPLINE）のチャンネルがあれば、理由を付けて失敗にする（Q-ANIM-02）。
    // nlohmann/json の例外は、この関数の中で捕まえて失敗にする（D-ENG-24）。
    [[nodiscard]] Result<AnimationClip, VrmaImportError> ImportVrma(std::string_view path);

    // ImportVrma の、バイト列から読む入口。テストでも使う。
    [[nodiscard]] Result<AnimationClip, VrmaImportError> ImportVrmaFromMemory(std::span<const std::byte> bytes);
}
