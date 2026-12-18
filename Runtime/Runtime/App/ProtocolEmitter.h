#pragma once

#include <cstdint>
#include <filesystem>

namespace SDEngine::App
{
    int32_t EmitProtocol(const std::filesystem::path& directory);
    // --emit-script-schema: スクリプトの DLL が登録した型だけの schema.json を path に書く。DLL
    // は、呼ぶ前に読んでおく。
    int32_t EmitScriptSchema(const std::filesystem::path& path);
    // --dump-debug-overlay: デバッグパネルの定義と、ゲーム画面のオーバーレイの要素の一覧を 1 つの JSON に書く
    // （GPU を使わない）。
    int32_t DumpDebugOverlay(const std::filesystem::path& path);
} // namespace SDEngine::App
