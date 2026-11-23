#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "Asset/Vrm/VrmModel.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    struct VrmImportError
    {
        HRESULT code = E_FAIL;
        // 失敗の理由（VRM 0.x のときは、読まない理由を含む）。
        std::string reason;
    };

    // VRM 1.0（glTF 2.0 のバイナリ ＋ VRMC_vrm ＋ VRMC_materials_mtoon）を読み、CPU のデータだけを返す。パスは UTF-8。
    // VRM 0.x は読まない（Q-TOON-02）。spring bone、constraint、表情は読み飛ばし、名前をログに書く（D-TOON-07）。
    // nlohmann/json の例外は、この関数の中で捕まえて失敗にする（D-ENG-24）。
    [[nodiscard]] Result<VrmModel, VrmImportError> ImportVrm(std::string_view path);

    // ImportVrm の、バイト列から読む入口（外部のファイルを参照する glTF は読めない）。テストでも使う。
    [[nodiscard]] Result<VrmModel, VrmImportError> ImportVrmFromMemory(std::span<const std::byte> bytes);
}
