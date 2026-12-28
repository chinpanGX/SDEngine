#pragma once

namespace SDEngine::Scene
{
    // 親の Layout Group に伝える大きさ。負の値は「使わない」で、Text、Image、Layout Group の値が使われる。
    struct LayoutElement
    {
        bool enabled = true;
        // 真なら、親の Layout Group は並べない。自分のアンカーで置く。
        bool ignore_layout = false;
        float min_width = -1.0f;
        float min_height = -1.0f;
        float preferred_width = -1.0f;
        float preferred_height = -1.0f;
        float flexible_width = -1.0f;
        float flexible_height = -1.0f;
    };
}
