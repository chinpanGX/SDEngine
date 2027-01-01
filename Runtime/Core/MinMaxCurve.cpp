#include "pch.h"

#include "Core/MinMaxCurve.h"

#include "Core/AnimationCurve.h"
#include "Core/Gradient.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/FieldJsonCollections.h"
#include "Core/Reflection/Reflect.h"

namespace SDEngine
{
    SDENGINE_SHARED_ENUM(MinMaxCurveMode, Constant, Curve, TwoCurves, TwoConstants)
    SDENGINE_SHARED_ENUM(MinMaxGradientMode, Color, Gradient, TwoColors, TwoGradients, RandomColor)
    SDENGINE_SHARED_STRUCT(MinMaxCurve, SDENGINE_FIELD(min_max_state), SDENGINE_FIELD(scalar),
                           SDENGINE_FIELD(min_scalar), SDENGINE_FIELD(max_curve), SDENGINE_FIELD(min_curve))
    SDENGINE_SHARED_STRUCT(MinMaxGradient, SDENGINE_FIELD(min_max_state), SDENGINE_FIELD(max_color, .show_alpha = true),
                           SDENGINE_FIELD(min_color, .show_alpha = true), SDENGINE_FIELD(max_gradient),
                           SDENGINE_FIELD(min_gradient))

    float EvaluateMinMaxCurve(const MinMaxCurve& value, float time, float ratio)
    {
        return EvaluateMinMaxCurve(value, value.min_max_state, time, ratio);
    }

    float EvaluateMinMaxCurve(const MinMaxCurve& value, MinMaxCurveMode mode, float time, float ratio)
    {
        switch (mode)
        {
        case MinMaxCurveMode::Constant:
            return value.scalar;
        case MinMaxCurveMode::Curve:
            return AnimationCurve::Evaluate(value.max_curve, time) * value.scalar;
        case MinMaxCurveMode::TwoCurves: {
            const float min = AnimationCurve::Evaluate(value.min_curve, time) * value.scalar;
            const float max = AnimationCurve::Evaluate(value.max_curve, time) * value.scalar;
            return min + (max - min) * ratio;
        }
        case MinMaxCurveMode::TwoConstants:
            return value.min_scalar + (value.scalar - value.min_scalar) * ratio;
        }
        return value.scalar;
    }

    Color EvaluateMinMaxGradient(const MinMaxGradient& value, float time, float ratio)
    {
        switch (value.min_max_state)
        {
        case MinMaxGradientMode::Color:
            return value.max_color;
        case MinMaxGradientMode::Gradient:
            return EvaluateGradient(value.max_gradient, time);
        case MinMaxGradientMode::TwoColors:
            return MixColorInSrgb(value.min_color, value.max_color, ratio);
        case MinMaxGradientMode::TwoGradients:
            return MixColorInSrgb(EvaluateGradient(value.min_gradient, time),
                                  EvaluateGradient(value.max_gradient, time), ratio);
        case MinMaxGradientMode::RandomColor:
            return EvaluateGradient(value.max_gradient, ratio);
        }
        return value.max_color;
    }
}
