#include "pch.h"

#include "RenderPipeline/Shadows/CascadedShadowMap.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        Float3 Normalize(const Float3& value)
        {
            const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
            if (length < 1e-8f)
            {
                return {0.0f, 1.0f, 0.0f};
            }
            return {value.x / length, value.y / length, value.z / length};
        }

        // 左手系の Reverse-Z の正射影（行ベクトル）。x、y は [-half, half] を [-1, 1] に、z は near が深度 1、far
        // が深度 0。
        Matrix4x4 MakeOrthographicReverseZ(float half_size, float near_z, float far_z)
        {
            Matrix4x4 result;
            const float range = far_z - near_z;
            result.m[0][0] = 1.0f / half_size;
            result.m[1][1] = 1.0f / half_size;
            result.m[2][2] = -1.0f / range;
            result.m[3][2] = far_z / range;
            return result;
        }
    }

    CascadeSplits ComputeCascadeSplits(const CascadeSplitDesc& desc)
    {
        CascadeSplits splits;
        const uint32_t count = std::clamp(desc.cascade_count, 1u, MAX_SHADOW_CASCADES);
        const float near_plane = std::max(desc.near_plane, 1e-4f);
        const float far_plane = std::max(desc.max_distance, near_plane + 1e-3f);
        splits.fill(far_plane);
        splits[0] = near_plane;
        for (uint32_t index = 1; index < count; ++index)
        {
            const float ratio = static_cast<float>(index) / static_cast<float>(count);
            const float logarithmic = near_plane * std::pow(far_plane / near_plane, ratio);
            const float uniform = near_plane + (far_plane - near_plane) * ratio;
            splits[index] = desc.lambda * logarithmic + (1.0f - desc.lambda) * uniform;
        }
        splits[count] = far_plane;
        return splits;
    }

    CascadeProjection ComputeCascadeProjection(const CascadeProjectionDesc& desc)
    {
        // カメラの向き。回転の行は、カメラの右、上、前のワールドでの向き（行ベクトル: v_world = v_local * R）。
        const Matrix4x4 rotation = MakeRotation(desc.camera_rotation);
        const Float3 forward = {rotation.m[2][0], rotation.m[2][1], rotation.m[2][2]};

        // 分割の視錐台を囲む球。縦と横の画角から求める（奥行き near と far の面の 8 つの角を通る球）。
        const float tan_half_fov = std::tan(desc.fov_y * 0.5f);
        const float k = std::sqrt(1.0f + desc.aspect * desc.aspect) * tan_half_fov;
        const float near_z = desc.slice_near;
        const float far_z = desc.slice_far;
        float center_distance = 0.0f;
        float radius = 0.0f;
        if (k * k >= (far_z - near_z) / (far_z + near_z))
        {
            center_distance = far_z;
            radius = far_z * k;
        }
        else
        {
            center_distance = 0.5f * (far_z + near_z) * (1.0f + k * k);
            radius = 0.5f *
                     std::sqrt((far_z - near_z) * (far_z - near_z) + 2.0f * (far_z * far_z + near_z * near_z) * k * k +
                               (far_z + near_z) * (far_z + near_z) * k * k * k * k);
        }
        // 半径を 1/16 m の単位に切り上げる（カメラが回っても、テクセルの大きさが変わらないように）。
        radius = std::ceil(radius * 16.0f) / 16.0f;
        const Float3 center = {desc.camera_position.x + forward.x * center_distance,
                               desc.camera_position.y + forward.y * center_distance,
                               desc.camera_position.z + forward.z * center_distance};

        // ライトの向き（光が進む向き）のビュー。原点はワールドの原点に置く。
        const Float3 light_forward = Normalize({-desc.to_light.x, -desc.to_light.y, -desc.to_light.z});
        const Float3 up = std::abs(light_forward.y) > 0.99f ? Float3{0.0f, 0.0f, 1.0f} : Float3{0.0f, 1.0f, 0.0f};
        const Matrix4x4 light_rotation = MakeLookAtLH({0.0f, 0.0f, 0.0f}, light_forward, up);
        const Float3 center_in_light = TransformPoint(center, light_rotation);

        CascadeProjection result;
        result.radius = radius;
        result.texel_size = 2.0f * radius / static_cast<float>(desc.resolution);
        // 原点をテクセルの格子へスナップする（カメラが動いても、影のテクセルがワールドで動かない）。
        result.snapped_origin = {std::floor(center_in_light.x / result.texel_size) * result.texel_size,
                                 std::floor(center_in_light.y / result.texel_size) * result.texel_size};
        result.view =
            Multiply(light_rotation, MakeTranslation({-result.snapped_origin.x, -result.snapped_origin.y, 0.0f}));
        const float light_near = center_in_light.z - radius - desc.caster_extension;
        const float light_far = center_in_light.z + radius;
        const Matrix4x4 projection = MakeOrthographicReverseZ(radius, light_near, light_far);
        result.view_projection = Multiply(result.view, projection);
        return result;
    }

    CascadedShadowSetup ComputeCascadedShadowSetup(const Camera& camera, float aspect, const Float3& to_light,
                                                   const ShadowSettings& settings)
    {
        CascadedShadowSetup setup;
        setup.cascade_count = std::clamp(settings.cascade_count, 1u, MAX_SHADOW_CASCADES);
        const float max_distance = std::min(settings.max_distance, camera.far_plane);
        setup.splits = ComputeCascadeSplits({.near_plane = camera.near_plane,
                                             .max_distance = max_distance,
                                             .cascade_count = setup.cascade_count,
                                             .lambda = settings.split_lambda});
        for (uint32_t index = 0; index < setup.cascade_count; ++index)
        {
            CascadeProjectionDesc desc;
            desc.camera_position = camera.position;
            desc.camera_rotation = camera.rotation;
            desc.fov_y = camera.fov_y;
            desc.aspect = aspect;
            desc.slice_near = setup.splits[index];
            desc.slice_far = setup.splits[index + 1];
            desc.to_light = to_light;
            desc.resolution = settings.resolution;
            desc.caster_extension = settings.max_distance;
            setup.cascades[index] = ComputeCascadeProjection(desc);
        }
        return setup;
    }
}
