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

        Float4 BlendRotation(const Float4& a, const Float4& b, float weight)
        {
            const float keep = 1.0f - weight;
            const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
            // q と -q は同じ回転。遠い側のまま混ぜると、遠回りになる。
            const float toward = dot < 0.0f ? -weight : weight;
            const Float4 mixed = {keep * a.x + toward * b.x, keep * a.y + toward * b.y, keep * a.z + toward * b.z,
                                  keep * a.w + toward * b.w};
            const float length =
                std::sqrt(mixed.x * mixed.x + mixed.y * mixed.y + mixed.z * mixed.z + mixed.w * mixed.w);
            return length < MIN_ROTATION_LENGTH
                       ? a
                       : Float4{mixed.x / length, mixed.y / length, mixed.z / length, mixed.w / length};
        }

        Float3 BlendPosition(const Float3& p, const Float3& q, float weight)
        {
            const float keep = 1.0f - weight;
            return {keep * p.x + weight * q.x, keep * p.y + weight * q.y, keep * p.z + weight * q.z};
        }

        // b の回転のあとに、a の回転を掛けたもの。
        Float4 Multiply(const Float4& a, const Float4& b)
        {
            return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                    a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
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
        for (size_t i = 0; i < out.size(); ++i)
        {
            out[i].rotation = BlendRotation(from[i].rotation, to[i].rotation, weight);
            out[i].position = BlendPosition(from[i].position, to[i].position, weight);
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

    void ApplyOverrideLayer(std::span<const BonePose> pose, std::span<const PoseChannels> channels, float strength,
                            std::span<BonePose> base)
    {
        if (strength <= 0.0f)
        {
            return;
        }
        for (size_t i = 0; i < base.size(); ++i)
        {
            if (HasChannel(channels[i], PoseChannels::Rotation))
            {
                base[i].rotation =
                    strength >= 1.0f ? pose[i].rotation : BlendRotation(base[i].rotation, pose[i].rotation, strength);
            }
            if (HasChannel(channels[i], PoseChannels::Position))
            {
                base[i].position =
                    strength >= 1.0f ? pose[i].position : BlendPosition(base[i].position, pose[i].position, strength);
            }
        }
    }

    void ApplyAdditiveLayer(std::span<const BonePose> delta, std::span<const PoseChannels> channels, float strength,
                            std::span<BonePose> base)
    {
        for (size_t i = 0; i < base.size(); ++i)
        {
            if (HasChannel(channels[i], PoseChannels::Rotation))
            {
                const Float4& d = delta[i].rotation;
                // 符号をそろえないと、弱めるほど遠回りの回転になる。
                const double scale = d.w < 0.0f ? -static_cast<double>(strength) : strength;
                // 重みの上限が無いので、2 乗が float の範囲を超えることがある。
                const double x = scale * d.x;
                const double y = scale * d.y;
                const double z = scale * d.z;
                const double w = std::abs(d.w);
                const double length = std::sqrt(x * x + y * y + z * z + w * w);
                if (length >= MIN_ROTATION_LENGTH)
                {
                    base[i].rotation =
                        Multiply(base[i].rotation, {static_cast<float>(x / length), static_cast<float>(y / length),
                                                    static_cast<float>(z / length), static_cast<float>(w / length)});
                }
            }
            if (HasChannel(channels[i], PoseChannels::Position))
            {
                const Float3& d = delta[i].position;
                Float3& p = base[i].position;
                p = {p.x + strength * d.x, p.y + strength * d.y, p.z + strength * d.z};
            }
        }
    }

    void MakePoseDelta(std::span<const BonePose> reference, std::span<const BonePose> pose, std::span<BonePose> out)
    {
        for (size_t i = 0; i < out.size(); ++i)
        {
            const Float4& r = reference[i].rotation;
            const Float3& from = reference[i].position;
            const Float3& to = pose[i].position;
            out[i] = {.rotation = Multiply({-r.x, -r.y, -r.z, r.w}, pose[i].rotation),
                      .position = {to.x - from.x, to.y - from.y, to.z - from.z}};
        }
    }
}
