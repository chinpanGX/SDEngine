#include "pch.h"
#include "Scene/UI/UiLayoutSystem.h"

#include <algorithm>
#include <cstring>
#include <format>

#include "Core/Log.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiDrivenAnchors.h"
#include "Scene/UI/UiLayoutMath.h"

namespace SDEngine::Scene
{
    // 保存と digest の対象外。
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiLayoutResult, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiDrivenAnchors, ClassId::Script)

    namespace
    {
        // 値が前と同じかを、ビットで比べる。NaN が入っていても「同じ」になり、layout_id が毎フレーム変わらない。
        template <typename T> bool HasSameBits(const T& a, const T& b) noexcept
        {
            return std::memcmp(&a, &b, sizeof(T)) == 0;
        }

        Entity FindExisting(Scene& scene, const Guid& guid)
        {
            const std::optional<Entity> found = scene.FindEntity(guid);
            Check(found.has_value(), "親子の表に、存在しないエンティティがある");
            return *found;
        }

        // EntityInfo の無いエンティティは、アクティブとみなす。
        bool IsSelfActive(Entity entity)
        {
            return !entity.Has<EntityInfo>() || entity.Read<EntityInfo>().is_active;
        }

        template <typename Node, typename Make> void PushChildren(Entity entity, std::vector<Node>& stack, Make&& make)
        {
            if (!entity.Has<Children>())
            {
                return;
            }
            // 1 番目の子から取り出すために、後ろから積む。
            const std::vector<Guid>& children = entity.Read<Children>().children;
            for (auto it = children.rbegin(); it != children.rend(); ++it)
            {
                stack.push_back(make(*it));
            }
        }
    }

    void UiLayoutSystem::Update(SystemContext& context)
    {
        this->Update(context.scene);
    }

    void UiLayoutSystem::Update(Scene& scene)
    {
        // UI の無いシーンでは、階層を回らない。古い結果が残っているときは、消すために進む。
        bool has_ui = false;
        scene.ForEach<Canvas>([&has_ui](Entity) { has_ui = true; });
        if (!has_ui)
        {
            scene.ForEach<UiLayoutResult>([&has_ui](Entity) { has_ui = true; });
        }
        if (!has_ui)
        {
            return;
        }

        // どの入れ物も、積む数は多くてもエンティティの数なので、これで以後は確保しない。
        const uint32_t entity_count = scene.GetEntityCount();
        this->walk_stack.clear();
        this->walk_stack.reserve(entity_count);
        this->root_canvases.clear();
        this->root_canvases.reserve(entity_count);
        this->layout_stack.clear();
        this->layout_stack.reserve(entity_count);
        this->stale.clear();
        this->stale.reserve(entity_count);

        this->CollectRootCanvases(scene);
        // stable_sort はヒープを確保する。Hierarchy の番号が重ならないので、sort でも順番は決まる。
        std::ranges::sort(this->root_canvases, [](const RootCanvas& a, const RootCanvas& b) {
            return a.sorting_order != b.sorting_order ? a.sorting_order < b.sorting_order
                                                      : a.hierarchy_index < b.hierarchy_index;
        });

        this->next_draw_order = 0;
        for (const RootCanvas& root : this->root_canvases)
        {
            this->LayoutCanvas(scene, root);
        }
        this->RemoveStaleResults(scene);
    }

    void UiLayoutSystem::CollectRootCanvases(Scene& scene)
    {
        const std::span<const Guid> roots = scene.GetRootGuids();
        for (auto it = roots.rbegin(); it != roots.rend(); ++it)
        {
            this->walk_stack.push_back(WalkNode{*it, true});
        }

        uint32_t hierarchy_index = 0;
        while (!this->walk_stack.empty())
        {
            const WalkNode node = this->walk_stack.back();
            this->walk_stack.pop_back();
            const Entity entity = FindExisting(scene, node.guid);
            if (entity.Has<Canvas>())
            {
                // この下の Canvas は、この Canvas の一部として LayoutCanvas が回る。
                this->root_canvases.push_back(
                    RootCanvas{node.guid, entity.Read<Canvas>().sorting_order, hierarchy_index++, node.parents_active});
                continue;
            }
            const bool is_active = node.parents_active && IsSelfActive(entity);
            PushChildren(entity, this->walk_stack,
                         [is_active](const Guid& child) { return WalkNode{child, is_active}; });
        }
    }

    void UiLayoutSystem::LayoutCanvas(Scene& scene, const RootCanvas& root)
    {
        const Entity canvas_entity = FindExisting(scene, root.guid);
        const bool is_canvas_enabled = canvas_entity.Read<Canvas>().enabled;
        const UiScreenSize screen = scene.GetUiScreenSize();
        const float scale = ComputeCanvasScale(
            canvas_entity.Has<CanvasScaler>() ? &canvas_entity.Read<CanvasScaler>() : nullptr, screen);

        // 根の Canvas は画面全体。自分の Transform と Rect Transform は使わない（Unity の Overlay と同じ）。
        const Vector2 size{static_cast<float>(screen.width) / scale, static_cast<float>(screen.height) / scale};
        const UiRect canvas_rect{{-size.x * 0.5f, -size.y * 0.5f}, size};
        const DirectX::XMFLOAT4X4 canvas_world =
            ComposeLocalMatrix(Vector3{1.0f, 1.0f, 1.0f}, Quaternion{}, Vector3{size.x * 0.5f, size.y * 0.5f, 0.0f});
        const bool is_canvas_active = root.parents_active && IsSelfActive(canvas_entity);

        this->current_canvas = root.guid;
        this->WriteResult(canvas_entity,
                          LayoutValues{canvas_rect, canvas_world, scale, is_canvas_active && is_canvas_enabled});
        PushChildren(canvas_entity, this->layout_stack,
                     [&](const Guid& child) { return LayoutNode{child, canvas_rect, canvas_world, is_canvas_active}; });

        while (!this->layout_stack.empty())
        {
            const LayoutNode node = this->layout_stack.back();
            this->layout_stack.pop_back();
            const Entity entity = FindExisting(scene, node.guid);
            const bool is_active = node.parents_active && IsSelfActive(entity);
            // Transform の無いエンティティは、位置 0、回転なし、拡大 1 として計算する。Transform は足さない。
            const Transform transform = entity.Has<Transform>() ? entity.Read<Transform>() : Transform{};

            if (entity.Has<Canvas>() && this->warned_canvases.insert(node.guid).second)
            {
                LogWarning("UI", std::format("Canvas の子孫の Canvas は、外側の Canvas の一部として扱う: {}",
                                             entity.Has<EntityInfo>() ? entity.Read<EntityInfo>().name : ""));
            }

            // Rect Transform の無い途中のエンティティは、大きさ 0 の四角として、Transform をそのまま子に伝える。
            UiRect rect;
            Vector3 position = transform.local_position;
            const bool has_rect = entity.Has<RectTransform>();
            if (has_rect)
            {
                RectTransform rect_transform = entity.Read<RectTransform>();
                if (entity.Has<UiDrivenAnchors>())
                {
                    rect_transform.anchor_min = entity.Read<UiDrivenAnchors>().anchor_min;
                    rect_transform.anchor_max = entity.Read<UiDrivenAnchors>().anchor_max;
                }
                const UiRectPlacement placement = ComputeUiRect(node.parent_rect, rect_transform);
                rect = placement.rect;
                // X と Y は Rect Transform が決める。Transform からは Z だけを使う。
                position = Vector3{placement.position.x, placement.position.y, transform.local_position.z};
            }
            const DirectX::XMFLOAT4X4 world = MultiplyMatrices(
                ComposeLocalMatrix(transform.local_scale, transform.local_rotation, position), node.parent_world);
            if (has_rect)
            {
                // 偽でも配置は書く（Scene View と Inspector が四角を使うため）。
                this->WriteResult(entity, LayoutValues{rect, world, scale, is_active && is_canvas_enabled});
            }
            PushChildren(entity, this->layout_stack,
                         [&](const Guid& child) { return LayoutNode{child, rect, world, is_active}; });
        }
    }

    void UiLayoutSystem::WriteResult(Entity entity, const LayoutValues& values)
    {
        const uint32_t draw_order = this->next_draw_order++;
        if (!entity.Has<UiLayoutResult>())
        {
            entity.Add(UiLayoutResult{.rect = values.rect,
                                      .world = values.world,
                                      .canvas = this->current_canvas,
                                      .scale_factor = values.scale_factor,
                                      .draw_order = draw_order,
                                      .visible = values.visible,
                                      .layout_id = this->next_layout_id++,
                                      .visited = true});
            return;
        }

        UiLayoutResult& result = entity.Get<UiLayoutResult>();
        result.visited = true;
        const bool is_same = HasSameBits(result.rect, values.rect) && HasSameBits(result.world, values.world) &&
                             result.canvas == this->current_canvas &&
                             HasSameBits(result.scale_factor, values.scale_factor) && result.draw_order == draw_order &&
                             result.visible == values.visible;
        if (is_same)
        {
            return;
        }
        result.rect = values.rect;
        result.world = values.world;
        result.canvas = this->current_canvas;
        result.scale_factor = values.scale_factor;
        result.draw_order = draw_order;
        result.visible = values.visible;
        result.layout_id = this->next_layout_id++;
    }

    void UiLayoutSystem::RemoveStaleResults(Scene& scene)
    {
        // ForEach の中では消せないので、集めてから消す。
        scene.ForEach<UiLayoutResult>([this](Entity entity) {
            UiLayoutResult& result = entity.Get<UiLayoutResult>();
            if (result.visited)
            {
                result.visited = false;
            }
            else
            {
                this->stale.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->stale)
        {
            FindExisting(scene, guid).Remove<UiLayoutResult>();
        }
    }

    // 停止中の編集も画面に出すので、Always。スクリプトと TransformSystem（Simulation）のあとに動く。
    SDENGINE_SYSTEM(UiLayoutSystem, FrameTiming::Presentation, .run_mode = SystemRunMode::Always)
}
