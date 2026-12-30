#include "pch.h"

#include "EditorLink/GizmoTargets.h"

#include <algorithm>
#include <cstring>

#include "EditorLink/GizmoMath.h"
#include "EditorLink/UiPicking.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiWorldCanvas.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // 回転の向きだけを取り出した行列（行を正規化する）。無効な行は、単位の軸にする。
        Matrix4x4 MakeGizmoMatrix(const Float3& position, const Matrix4x4* orientation)
        {
            Matrix4x4 result;
            if (orientation != nullptr)
            {
                for (int32_t row = 0; row < 3; ++row)
                {
                    Float3 axis = Normalize(Row(*orientation, row), {}, NORMALIZE_EPSILON);
                    if (Length(axis) < 0.5f)
                    {
                        axis = {row == 0 ? 1.0f : 0.0f, row == 1 ? 1.0f : 0.0f, row == 2 ? 1.0f : 0.0f};
                    }
                    result.m[row][0] = axis.x;
                    result.m[row][1] = axis.y;
                    result.m[row][2] = axis.z;
                }
            }
            result.m[3][0] = position.x;
            result.m[3][1] = position.y;
            result.m[3][2] = position.z;
            return result;
        }
    }

    Matrix4x4 GizmoTargets::GetWorld(Scene::Scene& scene, const Scene::Entity& entity, int32_t depth)
    {
        if (entity.Has<Scene::LocalToWorld>())
        {
            return FromXm(entity.Read<Scene::LocalToWorld>().matrix);
        }
        Matrix4x4 local;
        if (entity.Has<Scene::Transform>())
        {
            const auto& transform = entity.Read<Scene::Transform>();
            local = FromXm(
                Scene::ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position));
        }
        if (depth < 64 && entity.Has<Scene::Parent>())
        {
            if (const auto parent = scene.FindEntity(entity.Read<Scene::Parent>().parent))
            {
                return Multiply(local, GetWorld(scene, *parent, depth + 1));
            }
        }
        return local;
    }

    Matrix4x4 GizmoTargets::GetUiWorld(Scene::Scene& scene, const Scene::Entity& entity, int32_t depth)
    {
        if (entity.Has<Scene::UiLayoutResult>())
        {
            const Scene::UiLayoutResult& layout = entity.Read<Scene::UiLayoutResult>();
            const float factor = layout.scale_factor;
            const Matrix4x4 on_canvas = Multiply(FromXm(layout.world), MakeScaling({factor, factor, factor}));
            const CanvasToWorld canvas_to_world = FindCanvasToWorld(scene, layout);
            return canvas_to_world ? Multiply(on_canvas, FromXm(*canvas_to_world)) : on_canvas;
        }
        Matrix4x4 local;
        if (entity.Has<Scene::Transform>())
        {
            const auto& transform = entity.Read<Scene::Transform>();
            local = FromXm(
                Scene::ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position));
        }
        if (depth < 64 && entity.Has<Scene::Parent>())
        {
            if (const auto parent = scene.FindEntity(entity.Read<Scene::Parent>().parent))
            {
                return Multiply(local, GetUiWorld(scene, *parent, depth + 1));
            }
        }
        return local;
    }

    bool GizmoTargets::IsWorldRootCanvas(const Scene::Entity& entity)
    {
        return entity.Has<Scene::UiWorldCanvas>() && entity.Has<Scene::UiLayoutResult>() &&
               entity.Read<Scene::UiLayoutResult>().canvas == entity.GetGuid();
    }

    bool GizmoTargets::CollectTargets(Scene::Scene& scene, std::span<const Guid> selection)
    {
        this->targets.clear();
        for (const Guid& guid : selection)
        {
            auto entity = scene.FindEntity(guid);
            if (!entity || !entity->Has<Scene::Transform>())
            {
                continue;
            }
            // ほかの選択の子孫は動かさない（親が動けば、ワールドで一緒に動く）。
            bool has_selected_ancestor = false;
            Scene::Entity current = *entity;
            for (int32_t depth = 0; depth < 64 && current.Has<Scene::Parent>(); ++depth)
            {
                const Guid parent_guid = current.Read<Scene::Parent>().parent;
                if (std::ranges::find(selection, parent_guid) != selection.end())
                {
                    has_selected_ancestor = true;
                    break;
                }
                const auto parent = scene.FindEntity(parent_guid);
                if (!parent)
                {
                    break;
                }
                current = *parent;
            }
            if (has_selected_ancestor)
            {
                continue;
            }
            GizmoTarget target;
            target.guid = guid;
            target.is_ui = entity->Has<Scene::UiLayoutResult>() && !IsWorldRootCanvas(*entity);
            target.is_world_ui =
                target.is_ui && FindCanvasToWorld(scene, entity->Read<Scene::UiLayoutResult>()).has_value();
            target.world = target.is_ui ? GetUiWorld(scene, *entity) : GetWorld(scene, *entity);
            this->targets.push_back(target);
        }
        return !this->targets.empty();
    }

    Matrix4x4 GizmoTargets::ComputeGizmoMatrix(Scene::Scene& scene, std::span<const Guid> selection,
                                               const std::optional<Guid>& primary, GizmoPivot pivot, bool local_axes,
                                               bool& selection_dirty, const MeshBoundsFunction& mesh_bounds)
    {
        // 主の選択（無い、または対象でないときは、最初の対象）。
        const GizmoTarget* main_target = &this->targets.front();
        if (primary)
        {
            for (const GizmoTarget& target : this->targets)
            {
                if (target.guid == *primary)
                {
                    main_target = &target;
                    break;
                }
            }
        }
        Float3 position = Row(main_target->world, 3);
        if (main_target->is_ui)
        {
            // UI は、いつも Pivot の位置に出す。画面の UI は、板の平面（z=0）の上に出す。
            if (!main_target->is_world_ui)
            {
                position.z = 0.0f;
            }
        }
        else if (pivot == GizmoPivot::Center)
        {
            // 選択物の箱の中心。メッシュの頂点を毎フレーム調べないよう、選択と位置が変わるまで使い回す。
            bool valid =
                this->center_valid && !selection_dirty && this->center_cache_worlds.size() == this->targets.size();
            for (size_t index = 0; valid && index < this->targets.size(); ++index)
            {
                valid =
                    std::memcmp(&this->center_cache_worlds[index], &this->targets[index].world, sizeof(Matrix4x4)) == 0;
            }
            if (!valid)
            {
                const Bounds bounds = ComputeSelectionBounds(scene, selection, mesh_bounds);
                this->center_cache = bounds.IsEmpty() ? position
                                                      : Float3{(bounds.min.x + bounds.max.x) * 0.5f,
                                                               (bounds.min.y + bounds.max.y) * 0.5f,
                                                               (bounds.min.z + bounds.max.z) * 0.5f};
                this->center_cache_worlds.clear();
                for (const GizmoTarget& target : this->targets)
                {
                    this->center_cache_worlds.push_back(target.world);
                }
                this->center_valid = true;
                selection_dirty = false;
            }
            position = this->center_cache;
        }
        return MakeGizmoMatrix(position, local_axes ? &main_target->world : nullptr);
    }
}
