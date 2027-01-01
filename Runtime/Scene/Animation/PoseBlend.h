#pragma once

#include <cstdint>
#include <span>

#include "Core/Math.h"

namespace SDEngine::Scene
{
    // ボーン 1 つのローカルの姿勢。体格に合わせたあとの値。
    struct BonePose
    {
        Float4 rotation = {0, 0, 0, 1};
        Float3 position;
    };

    // weight は to の割合（0〜1）。3 つの並びは同じ長さ。out は from と同じ並びでもよい。確保しない。
    // 回転は、近い側の符号にそろえて線形に混ぜ、長さを 1 にする。真逆で長さが出ないときは from を使う。
    void BlendPoses(std::span<const BonePose> from, std::span<const BonePose> to, float weight,
                    std::span<BonePose> out);

    // 3 つ以上の姿勢を、重みを掛けて足す。BeginPoseSum、AddPose を姿勢の数だけ、FinishPoseSum の順に呼ぶ。確保しない。
    // 回転は、それまでの和に近い側の符号で足すので、足す順で結果が変わる。
    void BeginPoseSum(std::span<BonePose> sum);
    void AddPose(std::span<const BonePose> pose, float weight, std::span<BonePose> sum);
    // weight_sum が 1 より小さければ、足りない分を rest で足す。最後に、回転の長さを 1 にする。
    void FinishPoseSum(std::span<const BonePose> rest, float weight_sum, std::span<BonePose> sum);

    // 姿勢の中で、値を持つ成分。
    enum class PoseChannels : uint8_t
    {
        None = 0,
        Rotation = 1,
        Position = 2,
        All = 3,
    };

    [[nodiscard]] constexpr PoseChannels operator|(PoseChannels a, PoseChannels b) noexcept
    {
        return static_cast<PoseChannels>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
    }

    [[nodiscard]] constexpr bool HasChannel(PoseChannels channels, PoseChannels channel) noexcept
    {
        return (static_cast<uint8_t>(channels) & static_cast<uint8_t>(channel)) != 0;
    }

    // 次の 3 つは、どれも確保しない。並びは全部同じ長さ。channels に無い成分は変えない。

    // pose を base に重ねる。strength は 0〜1。混ぜ方は BlendPoses と同じ。
    void ApplyOverrideLayer(std::span<const BonePose> pose, std::span<const PoseChannels> channels, float strength,
                            std::span<BonePose> base);
    // 差を base に足す。delta は MakePoseDelta の結果。strength は 0 以上で、1 を超えてよい。
    // 回転は、半分の角の tan が strength 倍になる（角度は strength 倍にならない。Unity と同じ）。
    void ApplyAdditiveLayer(std::span<const BonePose> delta, std::span<const PoseChannels> channels, float strength,
                            std::span<BonePose> base);
    // reference から pose への差。out は pose と同じ並びでもよい。
    void MakePoseDelta(std::span<const BonePose> reference, std::span<const BonePose> pose, std::span<BonePose> out);
}
