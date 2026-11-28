#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace SDEngine::RenderPipeline
{
    // Game View の Aspect と Res の選択肢（FR-GV-01）。表示名は Editor 側が同じ並びで持つ。
    enum class GameViewAspect : uint8_t
    {
        Free,
        R16x9,
        R16x10,
        R4x3,
    };

    enum class GameViewResolution : uint8_t
    {
        Panel,
        R1920x1080,
        R1280x720,
    };

    struct GameViewAspectInfo
    {
        std::string_view name;
        uint32_t num;
        uint32_t den;
    };

    struct GameViewResolutionInfo
    {
        std::string_view name;
        uint32_t width;
        uint32_t height;
    };

    inline constexpr std::array<GameViewAspectInfo, 4> GAME_VIEW_ASPECTS = {{
        {"Free Aspect", 0, 0},
        {"16:9", 16, 9},
        {"16:10", 16, 10},
        {"4:3", 4, 3},
    }};

    inline constexpr std::array<GameViewResolutionInfo, 3> GAME_VIEW_RESOLUTIONS = {{
        {"Panel", 0, 0},
        {"1920x1080", 1920, 1080},
        {"1280x720", 1280, 720},
    }};

    struct GameViewLayout
    {
        uint32_t render_width = 0;
        uint32_t render_height = 0;
        // パネルの中で、描いた絵を置く左上（余白は黒）。
        uint32_t viewport_x = 0;
        uint32_t viewport_y = 0;
        // 絵をパネルに表示する大きさ。
        uint32_t viewport_width = 0;
        uint32_t viewport_height = 0;
    };

    // パネルの大きさ、Aspect、Res から、描く大きさと、パネルの中での置き場所を決める。
    // Res が Panel なら、Aspect に合わせてパネルに収まる最大の矩形を描く。固定の Res なら、その大きさで描き、
    // パネルに収まれば等倍、収まらなければ同じ比で縮めて出す（Aspect は使わない）。Free Aspect かつ Panel
    // は、パネル全体。
    [[nodiscard]] GameViewLayout ComputeGameViewLayout(uint32_t panel_width, uint32_t panel_height,
                                                       GameViewAspect aspect, GameViewResolution resolution);
}
