#pragma once

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Audio/AudioSpatialMath.h"
#include "Scene/Audio/AudioVelocity.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // Audio Listener のワールドの位置と向き。向きは長さ 1。拡大は入らない。
    struct AudioListenerPose
    {
        Vector3 position;
        Vector3 right{1.0f, 0.0f, 0.0f};
        Vector3 up{0.0f, 1.0f, 0.0f};
        Vector3 forward{0.0f, 0.0f, 1.0f};
    };

    // 下の 2 つは、LocalToWorld があればその行列を使う。無ければ、Transform を親へたどって求める。
    // できたばかりのエンティティは、次に Transform が更新されるまで LocalToWorld を持たないため。
    // Transform の無いエンティティは、親と同じ位置と向きになる。
    [[nodiscard]] AudioListenerPose GetAudioListenerPose(Scene& scene, Entity listener);
    [[nodiscard]] Vector3 GetAudioSourcePosition(Scene& scene, Entity source);

    // Audio Listener から見た距離と向きの値。どちらかの位置が有限でなければ、大きさは 0、左右は真ん中、Doppler は無し。
    // どちらかが瞬間に移したフレームも、Doppler は無し。
    [[nodiscard]] AudioSpatialState ComputeAudioSpatialState(const AudioSource& source,
                                                             const AudioListenerPose& listener,
                                                             const Vector3& source_position,
                                                             const AudioVelocityTracker& listener_velocity,
                                                             const AudioVelocityTracker& source_velocity);
}
