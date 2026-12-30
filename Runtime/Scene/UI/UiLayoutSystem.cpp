#include "pch.h"
#include "Scene/UI/UiLayoutSystem.h"

#include <algorithm>
#include <cstring>
#include <format>

#include "Core/Log.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/ContentSizeFitter.h"
#include "Scene/UI/LayoutElement.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiDrivenAnchors.h"
#include "Scene/UI/UiLayoutMath.h"
#include "Scene/UI/UiWorldCanvas.h"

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

        // world で移した、四角の 1 つの角。
        Vector2 MoveCorner(const DirectX::XMFLOAT4X4& world, float x, float y) noexcept
        {
            return {x * world._11 + y * world._21 + world._41, x * world._12 + y * world._22 + world._42};
        }

        // 子孫に渡す切り取る四角を入れる。parent_clip は、node が受けた四角。node.world が入っていること。
        void SetChildClip(UiLayoutNode& node, bool has_parent_clip, const UiRect& parent_clip)
        {
            node.has_child_clip = has_parent_clip;
            node.child_clip = parent_clip;
            // Rect Transform の無い枠は、四角が無いので切り取らない。根の Canvas は、画面全体の四角を持つ。
            if (!node.has_rect || !node.entity.Has<RectMask2D>() || !node.entity.Read<RectMask2D>().enabled)
            {
                return;
            }
            // 左下と右上の 2 つの角だけを使う。最小と最大は入れ替えない。
            // 回転すると幅や高さが縮み、90 度では負になって、子孫が出なくなる（Unity と同じ）。
            Vector2 min = MoveCorner(node.world, node.rect.min.x, node.rect.min.y);
            Vector2 max =
                MoveCorner(node.world, node.rect.min.x + node.rect.size.x, node.rect.min.y + node.rect.size.y);
            if (has_parent_clip)
            {
                min = {std::max(min.x, parent_clip.min.x), std::max(min.y, parent_clip.min.y)};
                max = {std::min(max.x, parent_clip.min.x + parent_clip.size.x),
                       std::min(max.y, parent_clip.min.y + parent_clip.size.y)};
            }
            const Vector2 size{max.x - min.x, max.y - min.y};
            node.has_child_clip = true;
            // 重なりが無いときは、大きさ 0 の四角にする。受けた子孫は 1 つも出ない。
            node.child_clip = size.x > 0.0f && size.y > 0.0f ? UiRect{min, size} : UiRect{};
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

        // Inspector に出す値を書く。値が同じフレームでも毎回書き、layout_id は変えない（描画の入力ではないため）。
        // 根の Canvas は、親の四角に 0 を渡す。
        void WriteDrivenValues(const UiLayoutNode& node, const UiRect& parent_rect)
        {
            Entity entity = node.entity;
            // 保存した値。node.value は、アンカーを差し替えたあとの写しなので使わない。
            const RectTransform saved = entity.Has<RectTransform>() ? entity.Read<RectTransform>() : RectTransform{};
            UiLayoutResult& result = entity.Get<UiLayoutResult>();
            result.driven = node.driven;
            result.driven_anchored_position = saved.anchored_position;
            result.driven_size_delta = saved.size_delta;
            result.parent_size = parent_rect.size;
            result.is_parent_size_driven = node.is_parent_size_driven;
            // 位置が決められる軸は、アンカーを親の左上として測る。Layout Group は、子のアンカーを使わずに置くため。
            if (HasAny(node.driven, UiDrivenFlags::PositionX))
            {
                result.driven_anchored_position.x = node.position.x - parent_rect.min.x;
                result.driven_size_delta.x = node.rect.size.x;
            }
            else if (HasAny(node.driven, UiDrivenFlags::Width))
            {
                result.driven_size_delta.x =
                    node.rect.size.x - parent_rect.size.x * (saved.anchor_max.x - saved.anchor_min.x);
            }
            if (HasAny(node.driven, UiDrivenFlags::PositionY))
            {
                result.driven_anchored_position.y = node.position.y - (parent_rect.min.y + parent_rect.size.y);
                result.driven_size_delta.y = node.rect.size.y;
            }
            else if (HasAny(node.driven, UiDrivenFlags::Height))
            {
                result.driven_size_delta.y =
                    node.rect.size.y - parent_rect.size.y * (saved.anchor_max.y - saved.anchor_min.y);
            }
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
        this->Update(context.scene, UiScrollFrame{GetUiPlayMode(context), context.time.unscaled_delta_seconds});
    }

    void UiLayoutSystem::Update(Scene& scene)
    {
        this->Update(scene, UiScrollFrame{});
    }

    void UiLayoutSystem::Update(Scene& scene, const UiScrollFrame& frame)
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
        this->nodes.clear();
        this->nodes.reserve(entity_count);
        this->scratch.Reserve(entity_count);

        this->CollectRootCanvases(scene);
        // stable_sort はヒープを確保する。Hierarchy の番号が重ならないので、sort でも順番は決まる。
        // World Space の Canvas を先にする。画面の UI は、どの World Space の UI よりも手前に描くため。
        std::ranges::sort(this->root_canvases, [](const RootCanvas& a, const RootCanvas& b) {
            if (a.is_world != b.is_world)
            {
                return a.is_world;
            }
            return a.sorting_order != b.sorting_order ? a.sorting_order < b.sorting_order
                                                      : a.hierarchy_index < b.hierarchy_index;
        });

        this->next_draw_order = 0;
        for (const RootCanvas& root : this->root_canvases)
        {
            this->LayoutCanvas(scene, root, frame);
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
                const Canvas& canvas = entity.Read<Canvas>();
                this->root_canvases.push_back(RootCanvas{node.guid, canvas.sorting_order, hierarchy_index++,
                                                         node.parents_active,
                                                         canvas.render_mode == CanvasRenderMode::WorldSpace});
                continue;
            }
            const bool is_active = node.parents_active && IsSelfActive(entity);
            PushChildren(entity, this->walk_stack,
                         [is_active](const Guid& child) { return WalkNode{child, is_active}; });
        }
    }

    void UiLayoutSystem::LayoutCanvas(Scene& scene, const RootCanvas& root, const UiScrollFrame& frame)
    {
        const Entity canvas_entity = FindExisting(scene, root.guid);
        const bool is_canvas_enabled = canvas_entity.Read<Canvas>().enabled;
        float scale = 1.0f;
        Vector2 size;
        Vector2 pivot{0.5f, 0.5f};
        if (root.is_world)
        {
            // 大きさは Rect Transform の値そのもの。3D 空間での大きさは Transform の拡大が決めるので、
            // Canvas Scaler、画面の大きさ、アンカーは使わない。
            const RectTransform value =
                canvas_entity.Has<RectTransform>() ? canvas_entity.Read<RectTransform>() : RectTransform{};
            size = value.size_delta;
            pivot = value.pivot;
        }
        else
        {
            // 画面の UI の根の Canvas は画面全体。自分の Transform と Rect Transform は使わない
            // （Unity の Overlay と同じ）。
            const UiScreenSize screen = scene.GetUiScreenSize();
            scale = ComputeCanvasScale(
                canvas_entity.Has<CanvasScaler>() ? &canvas_entity.Read<CanvasScaler>() : nullptr, screen);
            size = {static_cast<float>(screen.width) / scale, static_cast<float>(screen.height) / scale};
        }
        // world は、どちらの Canvas でも、左下が原点の Canvas の点への行列にする。子の計算を同じにするため。
        const Vector2 pivot_offset{size.x * pivot.x, size.y * pivot.y};
        const UiRect canvas_rect{{-pivot_offset.x, -pivot_offset.y}, size};
        const DirectX::XMFLOAT4X4 canvas_world =
            ComposeLocalMatrix(Vector3{1.0f, 1.0f, 1.0f}, Quaternion{}, Vector3{pivot_offset.x, pivot_offset.y, 0.0f});
        const bool is_canvas_active = root.parents_active && IsSelfActive(canvas_entity);

        this->current_canvas = root.guid;
        this->nodes.clear();
        UiLayoutNode root_node{.entity = canvas_entity};
        // 根の Canvas は Rect Transform が無くても、決めた四角で子を並べる。
        root_node.has_rect = true;
        root_node.is_self_active = IsSelfActive(canvas_entity);
        root_node.is_active = is_canvas_active;
        root_node.rect = canvas_rect;
        root_node.world = canvas_world;
        this->nodes.push_back(root_node);
        const bool needs_aggregate = this->CollectNodes(scene, canvas_entity);

        const UiNodeRange range{0, static_cast<uint32_t>(this->nodes.size())};
        for (int32_t axis = 0; axis < 2; ++axis)
        {
            // アンカーだけの Canvas は、集める段を飛ばす。
            if (needs_aggregate)
            {
                AggregateAxis(this->nodes, range, axis, this->scratch);
            }
            AssignAxis(this->nodes, range, axis, this->scratch);
        }
        // 範囲は、このフレームの大きさで決める。中身の大きさは変わらないので、子の配置はやり直さない。
        UpdateScrollRects(scene, this->nodes, frame, this->warned_scroll_rects, this->scrollbar_warnings);
        // つまみの長さは、中身の大きさと位置が決まったあとでないと求まらない。
        LayoutScrollbars(scene, this->nodes, this->scratch, this->scrollbar_warnings);

        this->WriteResult(canvas_entity,
                          LayoutValues{canvas_rect, canvas_world, scale, is_canvas_active && is_canvas_enabled});
        this->WriteWorldCanvas(canvas_entity, root.is_world, size, pivot_offset);
        // 根の Canvas の値は、部品が決めない。前に子だったときの値を残さない。
        WriteDrivenValues(this->nodes[0], UiRect{});
        SetChildClip(this->nodes[0], false, UiRect{});
        for (uint32_t index = 1; index < range.end; ++index)
        {
            UiLayoutNode& node = this->nodes[index];
            // X と Y は配置が決める。Transform からは Z だけを使う。Rect Transform が無ければ、position は Transform
            // の値。
            const Vector3 position{node.position.x, node.position.y, node.transform.local_position.z};
            node.world = MultiplyMatrices(
                ComposeLocalMatrix(node.transform.local_scale, node.transform.local_rotation, position),
                this->nodes[node.parent].world);
            // nodes は親が先なので、親の四角はもう決まっている。
            const bool has_clip = this->nodes[node.parent].has_child_clip;
            const UiRect clip = this->nodes[node.parent].child_clip;
            SetChildClip(node, has_clip, clip);
            const UiLayoutNode& parent = this->nodes[node.parent];
            node.is_parent_size_driven =
                parent.is_parent_size_driven || HasAny(parent.driven, UiDrivenFlags::Width | UiDrivenFlags::Height);
            if (node.has_rect)
            {
                // 偽でも配置は書く（Scene View と Inspector が四角を使うため）。
                this->WriteResult(node.entity, LayoutValues{node.rect, node.world, scale,
                                                            node.is_active && is_canvas_enabled, has_clip, clip});
                WriteDrivenValues(node, parent.rect);
            }
        }
    }

    bool UiLayoutSystem::CollectNodes(Scene& scene, Entity canvas_entity)
    {
        // 1 つのエンティティに 2 つ以上あれば、有効なもののうち、Horizontal、Vertical、Grid の順で先のものを使う。
        const auto read_parts = [](UiLayoutNode& node) {
            const Entity entity = node.entity;
            if (entity.Has<HorizontalLayoutGroup>() && entity.Read<HorizontalLayoutGroup>().enabled)
            {
                node.group = entity.Read<HorizontalLayoutGroup>();
                node.has_group = node.has_rect;
            }
            else if (entity.Has<VerticalLayoutGroup>() && entity.Read<VerticalLayoutGroup>().enabled)
            {
                node.group = entity.Read<VerticalLayoutGroup>();
                node.has_group = node.has_rect;
                node.is_group_vertical = true;
            }
            else if (entity.Has<GridLayoutGroup>() && entity.Read<GridLayoutGroup>().enabled)
            {
                node.grid = entity.Read<GridLayoutGroup>();
                node.has_group = node.has_rect;
                node.is_group_grid = true;
            }
            if (entity.Has<LayoutElement>())
            {
                node.element = entity.Read<LayoutElement>();
                node.has_element = true;
            }
        };
        const auto push_children = [this](Entity entity, uint32_t index) {
            PushChildren(entity, this->layout_stack, [index](const Guid& child) { return PendingNode{child, index}; });
        };

        read_parts(this->nodes[0]);
        bool needs_aggregate = this->nodes[0].has_group;
        push_children(canvas_entity, 0);
        while (!this->layout_stack.empty())
        {
            const PendingNode pending = this->layout_stack.back();
            this->layout_stack.pop_back();
            const Entity entity = FindExisting(scene, pending.guid);
            if (entity.Has<Canvas>() && this->warned_canvases.insert(pending.guid).second)
            {
                LogWarning("UI", std::format("Canvas の子孫の Canvas は、外側の Canvas の一部として扱う: {}",
                                             entity.Has<EntityInfo>() ? entity.Read<EntityInfo>().name : ""));
            }

            UiLayoutNode node{.entity = entity};
            node.parent = pending.parent;
            node.is_self_active = IsSelfActive(entity);
            node.is_active = this->nodes[pending.parent].is_active && node.is_self_active;
            // Transform の無いエンティティは、位置 0、回転なし、拡大 1 として計算する。Transform は足さない。
            node.transform = entity.Has<Transform>() ? entity.Read<Transform>() : Transform{};
            node.has_rect = entity.Has<RectTransform>();
            if (node.has_rect)
            {
                node.value = entity.Read<RectTransform>();
                if (entity.Has<UiDrivenAnchors>())
                {
                    node.value.anchor_min = entity.Read<UiDrivenAnchors>().anchor_min;
                    node.value.anchor_max = entity.Read<UiDrivenAnchors>().anchor_max;
                    node.driven |= UiDrivenFlags::Anchors;
                }
            }
            read_parts(node);
            if (node.has_rect && entity.Has<ContentSizeFitter>() && entity.Read<ContentSizeFitter>().enabled)
            {
                const ContentSizeFitter& fitter = entity.Read<ContentSizeFitter>();
                node.fit = {fitter.horizontal_fit, fitter.vertical_fit};
                needs_aggregate = true;
            }
            needs_aggregate = needs_aggregate || node.has_group;
            // 親が非アクティブでも、自分がアクティブなら並べる（配置は、非アクティブな親の下でも計算するため）。
            const bool is_ignored = node.has_element && node.element.enabled && node.element.ignore_layout;
            node.is_layout_child =
                this->nodes[pending.parent].has_group && node.has_rect && node.is_self_active && !is_ignored;
            if (node.is_layout_child && this->nodes[pending.parent].is_group_grid)
            {
                // Grid の子の幅は Cell Size になる。幅を合わせると、孫の配置と折り返しの高さが、別の幅で計算される。
                node.fit[0] = ContentFitMode::Unconstrained;
            }

            const uint32_t index = static_cast<uint32_t>(this->nodes.size());
            this->nodes.push_back(node);
            push_children(entity, index);
        }

        // 前順なので、後ろから回ると、子の終わりが先に決まる。
        for (uint32_t index = static_cast<uint32_t>(this->nodes.size()); index-- > 0;)
        {
            UiLayoutNode& node = this->nodes[index];
            node.subtree_end = std::max(node.subtree_end, index + 1);
            if (index > 0)
            {
                UiLayoutNode& parent = this->nodes[node.parent];
                parent.subtree_end = std::max(parent.subtree_end, node.subtree_end);
            }
        }
        return needs_aggregate;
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
                                      .has_clip = values.has_clip,
                                      .clip = values.clip,
                                      .layout_id = this->next_layout_id++,
                                      .visited = true});
            return;
        }

        UiLayoutResult& result = entity.Get<UiLayoutResult>();
        result.visited = true;
        const bool is_same = HasSameBits(result.rect, values.rect) && HasSameBits(result.world, values.world) &&
                             result.canvas == this->current_canvas &&
                             HasSameBits(result.scale_factor, values.scale_factor) && result.draw_order == draw_order &&
                             result.visible == values.visible && result.has_clip == values.has_clip &&
                             HasSameBits(result.clip, values.clip);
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
        result.has_clip = values.has_clip;
        result.clip = values.clip;
        result.layout_id = this->next_layout_id++;
    }

    void UiLayoutSystem::WriteWorldCanvas(Entity canvas_entity, bool is_world, const Vector2& size,
                                          const Vector2& pivot_offset)
    {
        if (!is_world)
        {
            if (canvas_entity.Has<UiWorldCanvas>())
            {
                canvas_entity.Remove<UiWorldCanvas>();
            }
            return;
        }
        // Transform の無いエンティティは、原点に置く。LocalToWorld が無いので、親の行列も入らない。
        const DirectX::XMFLOAT4X4 local_to_world =
            canvas_entity.Has<LocalToWorld>() ? canvas_entity.Read<LocalToWorld>().matrix : LocalToWorld{}.matrix;
        UiWorldCanvas value;
        // Transform の位置に pivot が来るように、Canvas の点を pivot の分だけ戻してから移す。
        value.canvas_to_world = MultiplyMatrices(ComposeLocalMatrix(Vector3{1.0f, 1.0f, 1.0f}, Quaternion{},
                                                                    Vector3{-pivot_offset.x, -pivot_offset.y, 0.0f}),
                                                 local_to_world);
        value.size = size;
        const DirectX::XMFLOAT4X4& matrix = value.canvas_to_world;
        const Vector2 middle{size.x * 0.5f, size.y * 0.5f};
        value.center = {middle.x * matrix._11 + middle.y * matrix._21 + matrix._41,
                        middle.x * matrix._12 + middle.y * matrix._22 + matrix._42,
                        middle.x * matrix._13 + middle.y * matrix._23 + matrix._43};
        if (!canvas_entity.Has<UiWorldCanvas>())
        {
            canvas_entity.Add(value);
            return;
        }
        // 止まっている Canvas では書かない。
        if (!HasSameBits(canvas_entity.Read<UiWorldCanvas>(), value))
        {
            canvas_entity.Get<UiWorldCanvas>() = value;
        }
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

        // Canvas を消したエンティティと、ほかの Canvas の子になった Canvas は、LayoutCanvas が根として回らない。
        // 残すと、その下の要素が World Space の UI として扱われ続ける。
        this->stale.clear();
        scene.ForEach<UiWorldCanvas>([this](Entity entity) {
            const bool is_world_root =
                entity.Has<Canvas>() && entity.Read<Canvas>().render_mode == CanvasRenderMode::WorldSpace &&
                entity.Has<UiLayoutResult>() && entity.Read<UiLayoutResult>().canvas == entity.GetGuid();
            if (!is_world_root)
            {
                this->stale.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->stale)
        {
            FindExisting(scene, guid).Remove<UiWorldCanvas>();
        }
    }

    // 停止中の編集も画面に出すので、Always。スクリプトと TransformSystem（Simulation）のあとに動く。
    SDENGINE_SYSTEM(UiLayoutSystem, FrameTiming::Presentation, .run_mode = SystemRunMode::Always)
}
