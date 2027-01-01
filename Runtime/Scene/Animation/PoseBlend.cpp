#include "pch.h"
#include "Scene/Animation/PoseBlend.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace SDEngine::Scene
{
    namespace
    {
        constexpr float MIN_ROTATION_LENGTH = 1e-6f;
        // 重みの和の丸めの誤差を、足りない分として扱わない。
        constexpr float MIN_REST_WEIGHT = 1e-5f;

        void CopyPoses(std::span<const BonePose> source, std::span<BonePose> out)
        {
            // 同じ並びへの std::copy は、範囲が重なるので使えない。
            if (source.data() != out.data())
            {
                std::ranges::copy(source, out.begin());
            }
        }
    }

    void BlendPoses(std::span<const BonePose> from, std::span<const BonePose> to, float weight, std::span<BonePose> out)
    {
        if (weight <= 0.0f)
        {
            CopyPoses(from, out);
            return;
        }
        if (weight >= 1.0f)
        {
            CopyPoses(to, out);
            return;
        }
        const float keep = 1.0f - weight;
        for (size_t i = 0; i < out.size(); ++i)
        {
            const Float4 a = from[i].rotation;
            const Float4 b = to[i].rotation;
            const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
            // q と -q は同じ回転。遠い側のまま混ぜると、遠回りになる。
            const float toward = dot < 0.0f ? -weight : weight;
            const Float4 mixed = {keep * a.x + toward * b.x, keep * a.y + toward * b.y, keep * a.z + toward * b.z,
                                  keep * a.w + toward * b.w};
            const float length =
                std::sqrt(mixed.x * mixed.x + mixed.y * mixed.y + mixed.z * mixed.z + mixed.w * mixed.w);
            const Float3 p = from[i].position;
            const Float3 q = to[i].position;
            out[i].rotation = length < MIN_ROTATION_LENGTH
                                  ? a
                                  : Float4{mixed.x / length, mixed.y / length, mixed.z / length, mixed.w / length};
            out[i].position = {keep * p.x + weight * q.x, keep * p.y + weight * q.y, keep * p.z + weight * q.z};
        }
    }

    void BeginPoseSum(std::span<BonePose> sum)
    {
        // BonePose の初めの回転は w が 1 なので、足し算の始めには使えない。
        std::ranges::fill(sum, BonePose{.rotation = {0, 0, 0, 0}});
    }

    void AddPose(std::span<const BonePose> pose, float weight, std::span<BonePose> sum)
    {
        for (size_t i = 0; i < sum.size(); ++i)
        {
            const Float4 q = pose[i].rotation;
            Float4& r = sum[i].rotation;
            const float toward = r.x * q.x + r.y * q.y + r.z * q.z + r.w * q.w < 0.0f ? -weight : weight;
            r = {r.x + toward * q.x, r.y + toward * q.y, r.z + toward * q.z, r.w + toward * q.w};
            const Float3 p = pose[i].position;
            Float3& t = sum[i].position;
            t = {t.x + weight * p.x, t.y + weight * p.y, t.z + weight * p.z};
        }
    }

    void FinishPoseSum(std::span<const BonePose> rest, float weight_sum, std::span<BonePose> sum)
    {
        if (1.0f - weight_sum > MIN_REST_WEIGHT)
        {
            AddPose(rest, 1.0f - weight_sum, sum);
        }
        for (size_t i = 0; i < sum.size(); ++i)
        {
            const Float4 r = sum[i].rotation;
            const float length = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
            sum[i].rotation = length < MIN_ROTATION_LENGTH
                                  ? rest[i].rotation
                                  : Float4{r.x / length, r.y / length, r.z / length, r.w / length};
        }
    }
}
