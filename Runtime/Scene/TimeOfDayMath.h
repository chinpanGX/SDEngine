#pragma once

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 時刻（0.0 が 0 時、1.0 が 24 時）と Orbit Tilt（度）から、地面から太陽へ向かう単位ベクトルを返す（D-TOD-02）。
    // 左手系、Y-up で、+X が東、+Z が北。時刻 0.25 で東の地平、0.5 で南中。
    [[nodiscard]] Float3 ComputeSunDirection(float time, float orbit_tilt_degrees) noexcept;

    // 1 フレーム進めた時刻を返す。delta_seconds は Time Scale を掛けたあとの経過時間。
    // 結果は 0.0 以上 1.0 未満（1.0 を超えたぶんは 0.0 側に戻す）。day_length は下限を TimeOfDay::MIN_DAY_LENGTH
    // にする。
    [[nodiscard]] float AdvanceTimeOfDay(float time, float delta_seconds, float day_length) noexcept;

    // ライトの +Z（前方、光の進む向き）を -sun_direction に向ける回転。Quaternion.LookRotation(-s, +Y) と同じ。
    // -s と +Y がほぼ平行なときは、上の基準を +Z にする。
    [[nodiscard]] Quaternion ComputeSunLightRotation(const Float3& sun_direction) noexcept;
}
