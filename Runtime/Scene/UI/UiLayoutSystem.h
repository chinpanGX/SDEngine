#pragma once

#include <cstdint>
#include <unordered_set>
#include <vector>

#include <DirectXMath.h>

#include "Core/Guid.h"
#include "Scene/Entity.h"
#include "Scene/System.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutScroll.h"
#include "Scene/UI/UiLayoutStages.h"

namespace SDEngine::Scene
{
    class Scene;

    // Canvas、Canvas Scaler、Rect Transform、Layout Group から、UI の四角とワールド行列を求めて UiLayoutResult に書く。
    // World Space の根の Canvas には、3D 空間への行列（UiWorldCanvas）も書く。LocalToWorld を読むので、
    // TransformSystem のあとに動かす。
    // Layout Group の結果も UiLayoutResult だけに書く。Rect Transform は変えない。
    // Scroll Rect の中身のずれは、ScrollRectState に持つ。
    // Transform は変えない。画面の大きさは Scene::GetUiScreenSize を読む。
    // 走査用の入れ物はメンバに持って使い回し、定常状態ではヒープを確保しない。
    class UiLayoutSystem final : public ISystem
    {
      public:
        // 停止中として計算する。
        void Update(Scene& scene);
        void Update(SystemContext& context) override;

      private:
        struct WalkNode
        {
            Guid guid;
            // シーンの根からここの親までが、全部アクティブか。
            bool parents_active = true;
        };

        struct RootCanvas
        {
            Guid guid;
            int32_t sorting_order = 0;
            uint32_t hierarchy_index = 0;
            bool parents_active = true;
            // World Space の Canvas か。根の Canvas の値だけを見る。
            bool is_world = false;
        };

        struct PendingNode
        {
            Guid guid;
            // nodes の添字。
            uint32_t parent = 0;
        };

        struct LayoutValues
        {
            UiRect rect;
            DirectX::XMFLOAT4X4 world;
            float scale_factor = 1.0f;
            bool visible = true;
            bool has_clip = false;
            UiRect clip;
        };

        void Update(Scene& scene, const UiScrollFrame& frame);
        void CollectRootCanvases(Scene& scene);
        void LayoutCanvas(Scene& scene, const RootCanvas& root, const UiScrollFrame& frame);
        // 根の Canvas の下を前順で nodes に積む。大きさを集める段が要れば（Layout Group か Content Size Fitter
        // があれば）真。
        bool CollectNodes(Scene& scene, Entity canvas_entity);
        void WriteResult(Entity entity, const LayoutValues& values);
        // 根の Canvas の UiWorldCanvas を、World Space なら付けるか書き換え、画面の UI なら消す。
        // pivot_offset は、四角の左下から pivot まで。
        void WriteWorldCanvas(Entity canvas_entity, bool is_world, const Vector2& size, const Vector2& pivot_offset);
        void RemoveStaleResults(Scene& scene);

        std::vector<WalkNode> walk_stack;
        std::vector<RootCanvas> root_canvases;
        std::vector<PendingNode> layout_stack;
        std::vector<UiLayoutNode> nodes;
        UiLayoutScratch scratch;
        std::vector<Guid> stale;
        // 子孫の Canvas の警告を、エンティティごとに 1 回にするため。
        std::unordered_set<Guid, GuidHash> warned_canvases;
        // Scroll Rect の警告を、エンティティごとに 1 回にするため。
        std::unordered_set<Guid, GuidHash> warned_scroll_rects;
        UiScrollbarWarnings scrollbar_warnings;
        Guid current_canvas;
        uint32_t next_draw_order = 0;
        uint64_t next_layout_id = 1;
    };
}
