#include "pch.h"

#include "EditorLink/SelectionBounds.h"

#include "Scene/LocalToWorld.h"
#include "Scene/MeshFilter.h"

#include "EditorLink/UiPicking.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        Matrix4x4 ToMatrix(const DirectX::XMFLOAT4X4& source)
        {
            Matrix4x4 result;
            for (int32_t row = 0; row < 4; ++row)
            {
                for (int32_t column = 0; column < 4; ++column)
                {
                    result.m[row][column] = source.m[row][column];
                }
            }
            return result;
        }
    }

    Bounds ComputeMeshLocalBounds(const Asset::MeshData& mesh)
    {
        Bounds bounds;
        for (const Asset::MeshPrimitive& primitive : mesh.primitives)
        {
            for (const Asset::Vertex& vertex : primitive.vertices)
            {
                bounds.Expand(vertex.position);
            }
        }
        return bounds;
    }

    Bounds ComputeSelectionBounds(Scene::Scene& scene, std::span<const Guid> selection,
                                  const MeshBoundsFunction& mesh_bounds)
    {
        constexpr float DEFAULT_HALF_EXTENT = 0.5f;
        Bounds result;
        for (const Guid& guid : selection)
        {
            const auto entity = scene.FindEntity(guid);
            if (!entity)
            {
                continue;
            }
            if (entity->Has<Scene::UiLayoutResult>())
            {
                // UI は、Scene View に出る四角で囲む。画面の UI は板（z=0）の上、World Space の UI は実際の位置。
                // LocalToWorld は、UI の四角の位置を表さないため。
                const Scene::UiLayoutResult& layout = entity->Read<Scene::UiLayoutResult>();
                const CanvasToWorld canvas_to_world = FindCanvasToWorld(scene, layout);
                const Scene::UiRect& rect = layout.rect;
                for (const Float2& corner :
                     {Float2{rect.min.x, rect.min.y}, Float2{rect.min.x + rect.size.x, rect.min.y},
                      Float2{rect.min.x, rect.min.y + rect.size.y},
                      Float2{rect.min.x + rect.size.x, rect.min.y + rect.size.y}})
                {
                    result.Expand(UiLocalToWorld(layout, canvas_to_world, corner));
                }
                continue;
            }
            const Matrix4x4 world =
                ToMatrix(entity->Has<Scene::LocalToWorld>() ? entity->Read<Scene::LocalToWorld>().matrix
                                                            : Scene::LocalToWorld{}.matrix);
            std::optional<Bounds> local;
            if (mesh_bounds && entity->Has<Scene::MeshFilter>())
            {
                local = mesh_bounds(entity->Read<Scene::MeshFilter>().mesh);
            }
            if (local && !local->IsEmpty())
            {
                result.Expand(TransformBounds(*local, world));
                continue;
            }
            const Float3 center = {world.m[3][0], world.m[3][1], world.m[3][2]};
            result.Expand(
                Float3{center.x - DEFAULT_HALF_EXTENT, center.y - DEFAULT_HALF_EXTENT, center.z - DEFAULT_HALF_EXTENT});
            result.Expand(
                Float3{center.x + DEFAULT_HALF_EXTENT, center.y + DEFAULT_HALF_EXTENT, center.z + DEFAULT_HALF_EXTENT});
        }
        return result;
    }
}
