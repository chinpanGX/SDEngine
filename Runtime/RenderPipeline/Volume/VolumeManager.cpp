#include "pch.h"
#include "RenderPipeline/Volume/VolumeManager.h"

#include <cmath>
#include <ranges>

#include "Core/Assert.h"
#include "RenderPipeline/Volume/VolumeBlendTrace.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        struct Float3
        {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
        };

        Float3 Subtract(const Float3& a, const Float3& b)
        {
            return {a.x - b.x, a.y - b.y, a.z - b.z};
        }

        float Dot(const Float3& a, const Float3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        float Length(const Float3& a)
        {
            return std::sqrt(Dot(a, a));
        }

        // 行ベクトルの並びなので、ローカルの軸 index が行 index に出る。
        Float3 Axis(const DirectX::XMFLOAT4X4& matrix, uint32_t index)
        {
            return {matrix.m[index][0], matrix.m[index][1], matrix.m[index][2]};
        }

        Float3 TransformPoint(const DirectX::XMFLOAT4X4& matrix, const Vector3& local)
        {
            const Float3 x = Axis(matrix, 0);
            const Float3 y = Axis(matrix, 1);
            const Float3 z = Axis(matrix, 2);
            return {local.x * x.x + local.y * y.x + local.z * z.x + matrix.m[3][0],
                    local.x * x.y + local.y * y.y + local.z * z.y + matrix.m[3][1],
                    local.x * x.z + local.y * y.z + local.z * z.z + matrix.m[3][2]};
        }

        bool LayerIncluded(LayerMask mask, uint32_t layer)
        {
            return layer < 32 && ((mask.bits >> layer) & 1u) != 0;
        }

        // 同じ priority は登録順。登録順が同じ（呼び出し側の誤り）でも、入力の並びで決める。
        bool Earlier(const VolumeInput& a, uint32_t a_index, const VolumeInput& b, uint32_t b_index)
        {
            if (a.priority != b.priority)
            {
                return a.priority < b.priority;
            }
            if (a.registration_order != b.registration_order)
            {
                return a.registration_order < b.registration_order;
            }
            return a_index < b_index;
        }

        void ApplyProfile(VolumeStack& stack, const VolumeProfile& profile, float t)
        {
            for (const auto& component : profile.GetComponents())
            {
                if (!component->active)
                {
                    continue;
                }
                VolumeComponent& target = stack.GetComponent(component->GetInfo());
                for (uint32_t index = 0; index < component->GetParameterCount(); ++index)
                {
                    const VolumeParameterBase& source = component->GetParameter(index);
                    if (source.override_state)
                    {
                        VolumeParameterBase& destination = target.GetParameter(index);
                        destination.Interp(destination, source, t);
                        // スタックの側には「どれかの Profile が上書きした」ことを残す（FR-TOD-04 のパスの判定が読む）。
                        destination.override_state = destination.override_state || t > 0.0f;
                    }
                }
            }
        }
    }

    float DistanceToVolume(const VolumeInput& volume, const Vector3& point)
    {
        const DirectX::XMFLOAT4X4& matrix = volume.local_to_world;
        const Float3 center = TransformPoint(matrix, volume.center);
        const Float3 offset = Subtract({point.x, point.y, point.z}, center);
        if (volume.shape == VolumeShape::Sphere)
        {
            float max_scale = 0.0f;
            for (uint32_t axis = 0; axis < 3; ++axis)
            {
                max_scale = std::max(max_scale, Length(Axis(matrix, axis)));
            }
            return std::max(Length(offset) - std::abs(volume.radius) * max_scale, 0.0f);
        }

        const std::array<float, 3> size{volume.size.x, volume.size.y, volume.size.z};
        float squared = 0.0f;
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            const Float3 world_axis = Axis(matrix, axis);
            const float scale = Length(world_axis);
            const float half = std::abs(size[axis]) * 0.5f * scale;
            // 拡大率が 0 の軸は、つぶれた面。その軸の向きが決まらないので、距離に入れない。
            const float along = scale > 0.0f ? Dot(offset, world_axis) / scale : 0.0f;
            const float excess = std::max(std::abs(along) - half, 0.0f);
            squared += excess * excess;
        }
        return std::sqrt(squared);
    }

    void VolumeManager::SetDefaultProfile(const VolumeProfile* profile)
    {
        this->default_profile = profile;
    }

    void VolumeManager::SetTrace(VolumeBlendTrace* new_trace)
    {
        this->trace = new_trace;
    }

    void VolumeManager::Update(VolumeStack& stack, std::span<const VolumeInput> volumes, const Vector3& camera_position,
                               LayerMask volume_mask)
    {
        stack.Reset();
        if (this->default_profile != nullptr)
        {
            ApplyProfile(stack, *this->default_profile, 1.0f);
        }
        if (this->trace != nullptr)
        {
            this->trace->Clear();
            this->trace->RecordDefaults(stack);
        }

        this->order.clear();
        for (const auto& [index, volume] : std::views::enumerate(volumes))
        {
            if (volume.enabled && volume.profile != nullptr && volume.weight > 0.0f &&
                LayerIncluded(volume_mask, volume.layer))
            {
                this->order.push_back(static_cast<uint32_t>(index));
            }
        }
        // std::ranges::stable_sort は一時のメモリを確保する。並びが全順序なので、確保しない sort で足りる。
        std::ranges::sort(this->order,
                          [volumes](uint32_t a, uint32_t b) { return Earlier(volumes[a], a, volumes[b], b); });

        for (const uint32_t index : this->order)
        {
            const VolumeInput& volume = volumes[index];
            float t = volume.weight;
            if (volume.mode == VolumeMode::Local)
            {
                const float distance = DistanceToVolume(volume, camera_position);
                const float squared_distance = distance * distance;
                const float squared_blend = volume.blend_distance * volume.blend_distance;
                if (squared_distance > squared_blend)
                {
                    continue;
                }
                t = volume.weight * (squared_blend > 0.0f ? 1.0f - squared_distance / squared_blend : 1.0f);
            }
            ApplyProfile(stack, *volume.profile, t);
            if (this->trace != nullptr && t > 0.0f)
            {
                this->trace->RecordStep(index, t);
            }
        }
    }
}
