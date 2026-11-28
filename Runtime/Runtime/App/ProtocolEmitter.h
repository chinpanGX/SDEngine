#pragma once

#include <cstdint>
#include <filesystem>

namespace SDEngine::App
{
    int32_t EmitProtocol(const std::filesystem::path& directory);
    // --dump-debug-overlay: デバッグパネルの定義と、ゲーム画面のオーバーレイの要素の一覧を 1 つの JSON に書く
    // （FR-DBG-12。GPU を使わない）。
    int32_t DumpDebugOverlay(const std::filesystem::path& path);
} // namespace SDEngine::App
