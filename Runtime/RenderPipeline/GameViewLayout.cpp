#include "pch.h"

#include "RenderPipeline/GameViewLayout.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // (w, h) と同じ比 num:den で、(max_w, max_h) に収まる最大の大きさ。
        void FitRatio(uint32_t num, uint32_t den, uint32_t max_w, uint32_t max_h, uint32_t& out_w, uint32_t& out_h)
        {
            if (static_cast<uint64_t>(max_w) * den <= static_cast<uint64_t>(max_h) * num)
            {
                out_w = max_w;
                out_h = static_cast<uint32_t>(static_cast<uint64_t>(max_w) * den / num);
            }
            else
            {
                out_h = max_h;
                out_w = static_cast<uint32_t>(static_cast<uint64_t>(max_h) * num / den);
            }
        }
    }

    GameViewLayout ComputeGameViewLayout(uint32_t panel_width, uint32_t panel_height, GameViewAspect aspect,
                                         GameViewResolution resolution)
    {
        GameViewLayout layout;
        if (panel_width == 0 || panel_height == 0)
        {
            return layout;
        }
        const auto& asp = GAME_VIEW_ASPECTS[static_cast<size_t>(aspect)];
        const auto& res = GAME_VIEW_RESOLUTIONS[static_cast<size_t>(resolution)];

        uint32_t aw = panel_width;
        uint32_t ah = panel_height;
        if (res.width != 0)
        {
            // 固定の Res は、その解像度で描く（Aspect
            // は使わない）。パネルに収まれば等倍、収まらなければ同じ比で縮めて出す。
            layout.render_width = res.width;
            layout.render_height = res.height;
            if (res.width <= panel_width && res.height <= panel_height)
            {
                aw = res.width;
                ah = res.height;
            }
            else
            {
                FitRatio(res.width, res.height, panel_width, panel_height, aw, ah);
            }
        }
        else
        {
            if (asp.num != 0)
            {
                FitRatio(asp.num, asp.den, panel_width, panel_height, aw, ah);
            }
            layout.render_width = aw;
            layout.render_height = ah;
        }
        layout.viewport_width = aw;
        layout.viewport_height = ah;
        layout.viewport_x = (panel_width - aw) / 2;
        layout.viewport_y = (panel_height - ah) / 2;
        return layout;
    }
}
