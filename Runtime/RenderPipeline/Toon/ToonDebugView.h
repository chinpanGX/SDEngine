#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "Core/EngineApi.h"

namespace SDEngine::RenderPipeline
{
    // トゥーンのデバッグ表示の種類。値は Shaders/MToonShading.h の MTOON_DEBUG_* と同じ（OutlineOnly は
    // シェーダに渡さず、本体を描かないだけ）。
    enum class ToonDebugViewMode : uint32_t
    {
        Off = 0,
        Shading = 1,
        Shadow = 2,
        GiEqualization = 3,
        Rim = 4,
        Emission = 5,
        OutlineOnly = 6,
    };

    // パネルの Enum の項目。id は --debug-widget と SetWidget の値、label は画面に出す名前。
    struct ToonDebugViewItem
    {
        std::string_view id;
        std::string_view label;
        ToonDebugViewMode mode;
    };

    inline constexpr std::array<ToonDebugViewItem, 7> TOON_DEBUG_VIEW_ITEMS{{
        {"off", "Off", ToonDebugViewMode::Off},
        {"shading", "Shading", ToonDebugViewMode::Shading},
        {"shadow", "Shadow", ToonDebugViewMode::Shadow},
        {"gi_equalization", "GI Equalization", ToonDebugViewMode::GiEqualization},
        {"rim", "Rim", ToonDebugViewMode::Rim},
        {"emission", "Emission", ToonDebugViewMode::Emission},
        {"outline_only", "Outline Only", ToonDebugViewMode::OutlineOnly},
    }};

    // 今のトゥーンのデバッグ表示。Toon パネルが書き、DeferredRenderer が読む。Scene View の DebugViewSettings とは別。
    struct ToonDebugSettings
    {
        ToonDebugViewMode view = ToonDebugViewMode::Off;
    };

    // パネルとレンダラが共有する設定（プロセスに 1 つ）。
    [[nodiscard]] SDENGINE_API inline ToonDebugSettings& GetToonDebugSettings()
    {
        static ToonDebugSettings settings;
        return settings;
    }
}
