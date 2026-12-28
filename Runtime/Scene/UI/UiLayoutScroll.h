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

    // 警告を書いた Scrollbar。1 つの棒に別の種類の警告も出せるように、種類ごとに分ける。
    struct UiScrollbarWarnings
    {
        // 2 か所から指された棒。
        std::unordered_set<Guid, GuidHash> shared;
        // Scroll Rect と違う Canvas の棒。
        std::unordered_set<Guid, GuidHash> other_canvas;
        // つまみが子孫でない棒。
        std::unordered_set<Guid, GuidHash> handle;
    };

    // 大きさと位置が決まったあとの nodes で、Scroll Rect ごとに中身の位置を決め、content の position に足す。
    // nodes は、1 つの Canvas の全部の要素。warned は、警告を書いた Scroll Rect（1 回だけにするため）。
    // つながった Scrollbar の value も位置として使い、決まった位置と長さを Scrollbar に返す。
    void UpdateScrollRects(Scene& scene, std::span<UiLayoutNode> nodes, const UiScrollFrame& frame,
                           std::unordered_set<Guid, GuidHash>& warned, UiScrollbarWarnings& scrollbar_warnings);
    // Scrollbar の値に合わせて、つまみの部分木だけを置き直す。UpdateScrollRects のすぐあとに呼ぶ。
    void LayoutScrollbars(Scene& scene, std::span<UiLayoutNode> nodes, UiLayoutScratch& scratch,
                          UiScrollbarWarnings& scrollbar_warnings);
}
