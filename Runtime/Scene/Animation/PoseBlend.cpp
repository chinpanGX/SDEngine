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
}
