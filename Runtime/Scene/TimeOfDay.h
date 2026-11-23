#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Time Of Day（FR-TOD-01。データだけ。D-ECS-05）。time は 0.0 が 0 時、1.0 が 24 時（D-TOD-01）。
    // day_length は 1 日の長さ（秒）。sun_source は Time Of Day が回す Directional Light（D-TOD-04）。
    // orbit_tilt は太陽の軌道の傾き（度）。
    struct TimeOfDay
    {
        // day_length の下限（秒）。0 での割り算を防ぐため、型情報の min とシステムの両方がこの値を使う。
        static constexpr float MIN_DAY_LENGTH = 1.0f;

        float time = 0.5f;
        float day_length = 120.0f;
        EntityRef sun_source;
        float orbit_tilt = 35.0f;
    };
}
