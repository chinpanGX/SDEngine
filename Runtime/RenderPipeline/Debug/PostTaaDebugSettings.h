#pragma once

#include <cstdint>

#include "Core/EngineApi.h"

namespace SDEngine::RenderPipeline
{
    class DebugViewSettings;

    // 「Post / TAA」パネルの、ビューの表示の種類（DebugViewMode）以外の設定。
    struct PostTaaDebugSettings
    {
        // 露出のヒストグラムを最終出力の下の帯に重ねる（Scene View とヘッドレスだけ）。
        bool show_exposure_histogram = false;
        // TAA のジッタを 0 に固定する。TAA は掛け続ける。
        bool freeze_jitter = false;
        // パネルに読み取り専用で出す、現在の露出の EV100。描画側が読み戻した値を書く。
        float exposure_ev100 = 0.0f;
    };

    // パネルとレンダラが共有する設定（プロセスに 1 つ）。
    [[nodiscard]] SDENGINE_API inline PostTaaDebugSettings& GetPostTaaDebugSettings()
    {
        static PostTaaDebugSettings settings;
        return settings;
    }

    // パネルの view が読み書きする、ビューのデバッグ表示。nullptr なら view は何もしない。
    void SetPostTaaDebugPanelSource(DebugViewSettings* settings, int32_t view_id);
}
