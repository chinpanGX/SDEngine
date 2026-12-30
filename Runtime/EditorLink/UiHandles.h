#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "EditorLink/UiPicking.h"
#include "Core/Guid.h"
#include "Core/Math.h"
#include "EditorLink/UiRectDrag.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"

struct ImDrawList;

namespace SDEngine::RenderPipeline
{
    struct Camera;
}

namespace SDEngine::Scene
{
    class Scene;
    struct RectTransform;
    struct UiLayoutResult;
}

// Scene View に出す、UI の枠とつまみ。判定と描画は、同じ点の一覧を使う（見た所でつかめるようにするため）。
// 座標は、ビューの物理ピクセル（左上が原点）。大きさは、距離と表示の拡大率で変えない。
namespace SDEngine::EditorLink
{
    // 角とアンカーの印の当たりの半径、辺からの当たりの距離。
    inline constexpr float UI_HANDLE_HIT_RADIUS = 6.0f;
    // 塗った四角のつまみの 1 辺。
    inline constexpr float UI_HANDLE_SIZE = 8.0f;
    // アンカーの印の円の半径。当たりの半径より、はみ出さない大きさ。
    inline constexpr float UI_ANCHOR_RADIUS = 5.0f;
    // アンカーの 4 つの印を、アンカーの角から対角の外側へずらす量。
    inline constexpr float UI_ANCHOR_OFFSET = 12.0f;

    // 描画と判定に要るもの。ポインタは、呼び出しのあいだだけ有効。
    struct UiHandleView
    {
        // 必ず入れる。
        const Scene::UiLayoutResult* element = nullptr;
        // nullptr ならアンカーの印を出さない。
        const Scene::UiLayoutResult* parent = nullptr;
        // 必ず入れる。
        const Scene::RectTransform* value = nullptr;
        // element と parent の属する根の Canvas の行列。画面の UI では空。
        CanvasToWorld canvas_to_world;
    };

    // guid の UI のつまみに要るものを Scene から集める。配置（UiLayoutResult）か Rect Transform が無ければ空。
    // 親に配置が無いか、親の幅か高さが 0 以下のときは、parent を nullptr にする（割合に直せないため）。
    [[nodiscard]] std::optional<UiHandleView> MakeUiHandleView(Scene::Scene& scene, const Guid& guid);

    // 画素 (x, y) にあるつまみ。上から順に調べる: 角、アンカーの印、辺、内側。
    // 要素がつぶれているとき（IsUiFlat）、角がカメラの後ろにあるときは None。
    [[nodiscard]] UiHandle HitTestUiHandles(const UiHandleView& view, const RenderPipeline::Camera& camera,
                                            uint32_t width, uint32_t height, float x, float y);

    // アンカーの印と 8 つのつまみ。
    void DrawUiHandles(ImDrawList& draw_list, const UiHandleView& view, const RenderPipeline::Camera& camera,
                       uint32_t width, uint32_t height);

    // 四角の枠。カメラの後ろへ回る線は、手前の面で切る。
    void DrawUiOutline(ImDrawList& draw_list, const Scene::UiLayoutResult& result, const CanvasToWorld& canvas_to_world,
                       const RenderPipeline::OverlayColor8& color, float thickness,
                       const RenderPipeline::Camera& camera, uint32_t width, uint32_t height);

    // 全部の根の Canvas の枠、選んだ UI の枠、つまみ（handle_target があるとき）を、この順に描く。
    void DrawUiOverlay(ImDrawList& draw_list, Scene::Scene& scene, std::span<const Guid> selection,
                       const std::optional<Guid>& handle_target, const RenderPipeline::Camera& camera, uint32_t width,
                       uint32_t height);
}
