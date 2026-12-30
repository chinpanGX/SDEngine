#include "pch.h"
#include "Scene/UI/UiRay.h"

#include <cmath>

#include "Core/Math.h"
#include "Scene/Camera.h"
#include "Scene/LocalToWorld.h"
#include "Scene/MainCamera.h"
#include "Scene/Scene.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 面の法線（X の行と Y の行の外積）の長さがこれ以下なら、つぶれているとみなす。
        constexpr float NORMAL_EPSILON = 1e-12f;
        // 法線とレイの向きの、長さで割った内積がこれ以下なら、平行とみなす。
        constexpr float PARALLEL_EPSILON = 1e-6f;

        struct CameraView
        {
            Float3 position;
            // カメラの X、Y、Z の向き。
            Float3 right;
            Float3 up;
            Float3 forward;
            // 奥行き 1 の所での、画面の幅と高さの半分。
            Vector2 half_extent;
            float near_depth = 0.0f;
            float far_depth = 0.0f;
            float width = 0.0f;
            float height = 0.0f;
        };

        // 長さ 0 の行は +Z にする（描画のカメラと同じ扱い）。
        [[nodiscard]] Float3 RowDirection(const DirectX::XMFLOAT4X4& world, int32_t row) noexcept
        {
            return Normalize(Float3{world.m[row][0], world.m[row][1], world.m[row][2]}, {0.0f, 0.0f, 1.0f});
        }

        // 行をそのまま向きに使わず、描画のカメラと同じにクォータニオンを通す。親の拡大が軸ごとに違うと、
        // 行が直交しなくなり、描いた絵とずれるため。
        [[nodiscard]] Matrix4x4 MakeCameraRotation(const DirectX::XMFLOAT4X4& world) noexcept
        {
            const Float3 x = RowDirection(world, 0);
            const Float3 y = RowDirection(world, 1);
            const Float3 z = RowDirection(world, 2);
            DirectX::XMFLOAT4 quaternion;
            DirectX::XMStoreFloat4(&quaternion, DirectX::XMQuaternionRotationMatrix(
                                                    DirectX::XMMatrixSet(x.x, x.y, x.z, 0.0f, y.x, y.y, y.z, 0.0f, z.x,
                                                                         z.y, z.z, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f)));
            return MakeRotation({quaternion.x, quaternion.y, quaternion.z, quaternion.w});
        }

        [[nodiscard]] std::optional<CameraView> FindCameraView(Scene& scene)
        {
            const UiScreenSize screen = scene.GetUiScreenSize();
            if (screen.width == 0 || screen.height == 0)
            {
                return std::nullopt;
            }
            const std::optional<Entity> entity = FindMainCamera(scene);
            if (!entity)
            {
                return std::nullopt;
            }
            const Camera& camera = entity->Read<Camera>();
            const DirectX::XMFLOAT4X4 world =
                entity->Has<LocalToWorld>() ? entity->Read<LocalToWorld>().matrix : LocalToWorld{}.matrix;
            const Matrix4x4 rotation = MakeCameraRotation(world);
            const float width = static_cast<float>(screen.width);
            const float height = static_cast<float>(screen.height);
            const float half_height = std::tan(DirectX::XMConvertToRadians(camera.field_of_view) * 0.5f);
            return CameraView{.position = {world._41, world._42, world._43},
                              .right = {rotation.m[0][0], rotation.m[0][1], rotation.m[0][2]},
                              .up = {rotation.m[1][0], rotation.m[1][1], rotation.m[1][2]},
                              .forward = {rotation.m[2][0], rotation.m[2][1], rotation.m[2][2]},
                              .half_extent = {half_height * width / height, half_height},
                              .near_depth = camera.near_clip_plane,
                              .far_depth = camera.far_clip_plane,
                              .width = width,
                              .height = height};
        }
    }

    std::optional<UiRay> ScreenToRay(Scene& scene, Vector2 screen_point)
    {
        const std::optional<CameraView> view = FindCameraView(scene);
        if (!view)
        {
            return std::nullopt;
        }
        const float x = (2.0f * screen_point.x / view->width - 1.0f) * view->half_extent.x;
        const float y = (1.0f - 2.0f * screen_point.y / view->height) * view->half_extent.y;
        const Float3 direction = Add(Add(Scale(view->right, x), Scale(view->up, y)), view->forward);
        return UiRay{.origin = {view->position.x, view->position.y, view->position.z},
                     .direction = {direction.x, direction.y, direction.z},
                     .near_depth = view->near_depth,
                     .far_depth = view->far_depth};
    }

    std::optional<Vector2> WorldToScreen(Scene& scene, const Vector3& world_point)
    {
        const std::optional<CameraView> view = FindCameraView(scene);
        if (!view)
        {
            return std::nullopt;
        }
        const Float3 offset = Subtract({world_point.x, world_point.y, world_point.z}, view->position);
        const float depth = Dot(offset, view->forward);
        if (!(depth >= view->near_depth && depth <= view->far_depth))
        {
            return std::nullopt;
        }
        const Vector2 screen{(Dot(offset, view->right) / (depth * view->half_extent.x) + 1.0f) * 0.5f * view->width,
                             (1.0f - Dot(offset, view->up) / (depth * view->half_extent.y)) * 0.5f * view->height};
        if (!std::isfinite(screen.x) || !std::isfinite(screen.y))
        {
            return std::nullopt;
        }
        return screen;
    }

    std::optional<UiPlaneHit> IntersectUiPlane(const UiLayoutResult& layout, const DirectX::XMFLOAT4X4& canvas_to_world,
                                               const UiRay& ray) noexcept
    {
        const DirectX::XMFLOAT4X4 matrix = MultiplyMatrices(layout.world, canvas_to_world);
        const Float3 x_axis{matrix._11, matrix._12, matrix._13};
        const Float3 y_axis{matrix._21, matrix._22, matrix._23};
        const Float3 z_axis{matrix._31, matrix._32, matrix._33};
        const Float3 normal{x_axis.y * y_axis.z - x_axis.z * y_axis.y, x_axis.z * y_axis.x - x_axis.x * y_axis.z,
                            x_axis.x * y_axis.y - x_axis.y * y_axis.x};
        const float normal_length = Length(normal);
        if (!std::isfinite(normal_length) || !(normal_length > NORMAL_EPSILON))
        {
            return std::nullopt;
        }
        const Float3 direction{ray.direction.x, ray.direction.y, ray.direction.z};
        const float facing = Dot(normal, direction);
        if (!(std::abs(facing) > PARALLEL_EPSILON * normal_length * Length(direction)))
        {
            return std::nullopt;
        }
        // 面の原点から、レイの始点まで。
        const Float3 start = Subtract({ray.origin.x, ray.origin.y, ray.origin.z}, {matrix._41, matrix._42, matrix._43});
        const float depth = -Dot(normal, start) / facing;
        if (!(depth >= ray.near_depth && depth <= ray.far_depth))
        {
            return std::nullopt;
        }

        // 親の拡大が軸ごとに違うと、X と Y の行は直交しない。そのため、2 本の行の内積の連立で解く。
        const Float3 offset = Add(start, Scale(direction, depth));
        const float xx = Dot(x_axis, x_axis);
        const float xy = Dot(x_axis, y_axis);
        const float yy = Dot(y_axis, y_axis);
        const float along_x = Dot(offset, x_axis);
        const float along_y = Dot(offset, y_axis);
        const float determinant = xx * yy - xy * xy;
        const Vector2 local{(along_x * yy - along_y * xy) / determinant, (along_y * xx - along_x * xy) / determinant};
        if (!std::isfinite(local.x) || !std::isfinite(local.y))
        {
            return std::nullopt;
        }
        // 拡大の Z が 0 だと Z の行では裏と表が分からないので、法線で見る。
        const float front = Length(z_axis) > 0.0f ? Dot(z_axis, direction) : facing;
        return UiPlaneHit{.local = local, .depth = depth, .is_front = front > 0.0f};
    }
}
