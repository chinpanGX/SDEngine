#pragma once

#include <cstdint>
#include <span>
#include <unordered_set>

#include "Core/Guid.h"
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutStages.h"

namespace SDEngine::Scene
{
    class Scene;

    struct UiScrollFrame
    {
        UiPlayMode mode = UiPlayMode::Stopped;
        // Time Scale を掛ける前の経過時間（秒）。
        float delta_seconds = 0.0f;
    };

    // 動かしてよい量を調べた、端の超え。無効な軸と Unrestricted では 0。
    [[nodiscard]] float FindScrollOverflow(const ScrollRect& scroll, const UiRect& content_bounds,
                                           const UiRect& view_rect, int32_t axis) noexcept;

    // 大きさと位置が決まったあとの nodes で、Scroll Rect ごとに中身の位置を決め、content の position に足す。
    // nodes は、1 つの Canvas の全部の要素。warned は、警告を書いた Scroll Rect（1 回だけにするため）。
    void UpdateScrollRects(Scene& scene, std::span<UiLayoutNode> nodes, const UiScrollFrame& frame,
                           std::unordered_set<Guid, GuidHash>& warned);
}
