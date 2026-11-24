#pragma once

#include <cstdint>
#include <initializer_list>
#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::RenderPipeline
{
    // キー 1 つ。Core の CurveKey（time、value、in_slope、out_slope）をそのまま使う（二重の型にしない）。
    using Keyframe = CurveKey;

    // キーの外側の扱い（Unity の WrapMode のうち、カーブに効く 3 つ）。
    enum class CurveWrapMode : int32_t
    {
        Clamp,
        Loop,
        PingPong,
    };

    // ファイルの m_PreInfinity、m_PostInfinity の整数と CurveWrapMode の対応は、この 2 つの関数だけに置く。
    // shortcut: Unity 側の整数の対応（2 = Clamp、4 = Loop、8 = PingPong）は Unity
    // のファイルで未確認。確認したらここだけ直す。
    [[nodiscard]] CurveWrapMode WrapModeFromInfinity(int32_t infinity);
    [[nodiscard]] int32_t InfinityFromWrapMode(CurveWrapMode mode);

    // Unity の AnimationCurve と同じ評価をする Curve パラメータの値（D-VOL-02）。キーの間はエルミート補間。
    // 持つのは Core の Curve（Volume のファイルと同じ形）。評価はヒープを確保しない。
    class AnimationCurve
    {
      public:
        AnimationCurve() = default;
        explicit AnimationCurve(Curve curve) : curve_(std::move(curve))
        {
        }
        AnimationCurve(std::initializer_list<Keyframe> keys, CurveWrapMode pre_wrap_mode = CurveWrapMode::Clamp,
                       CurveWrapMode post_wrap_mode = CurveWrapMode::Clamp);

        [[nodiscard]] const Curve& GetCurve() const
        {
            return curve_;
        }

        // キーが無ければ 0（Unity と同じ）。
        [[nodiscard]] float Evaluate(float time) const;
        [[nodiscard]] static float Evaluate(const Curve& curve, float time);

      private:
        Curve curve_;
    };
}
