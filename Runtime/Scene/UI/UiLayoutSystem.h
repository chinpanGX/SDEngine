#pragma once

#include <cstdint>
#include <unordered_set>
#include <vector>

#include <DirectXMath.h>

#include "Core/Guid.h"
#include "Scene/Entity.h"
#include "Scene/System.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    class Scene;

    // Canvas、Canvas Scaler、Rect Transform から、UI の四角とワールド行列を求めて UiLayoutResult に書く。
    // Transform は変えない。画面の大きさは Scene::GetUiScreenSize を読む。
    // 走査用の入れ物はメンバに持って使い回し、定常状態ではヒープを確保しない。
    class UiLayoutSystem final : public ISystem
    {
      public:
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
        };

        struct LayoutNode
        {
            Guid guid;
            UiRect parent_rect;
            DirectX::XMFLOAT4X4 parent_world;
            bool parents_active = true;
        };

        struct LayoutValues
        {
            UiRect rect;
            DirectX::XMFLOAT4X4 world;
            float scale_factor = 1.0f;
            bool visible = true;
        };

        void CollectRootCanvases(Scene& scene);
        void LayoutCanvas(Scene& scene, const RootCanvas& root);
        void WriteResult(Entity entity, const LayoutValues& values);
        void RemoveStaleResults(Scene& scene);

        std::vector<WalkNode> walk_stack;
        std::vector<RootCanvas> root_canvases;
        std::vector<LayoutNode> layout_stack;
        std::vector<Guid> stale;
        // 子孫の Canvas の警告を、エンティティごとに 1 回にするため。
        std::unordered_set<Guid, GuidHash> warned_canvases;
        Guid current_canvas;
        uint32_t next_draw_order = 0;
        uint64_t next_layout_id = 1;
    };
}
