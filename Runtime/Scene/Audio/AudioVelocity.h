#pragma once

#include <optional>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // フレームごとの位置の差から、速さを求める。位置の持ち主 1 つにつき、1 つ持つ。
    class AudioVelocityTracker
    {
      public:
        // フレームに 1 回呼ぶ。初めての位置、delta_seconds が 0 以下、位置が有限でないときは、速さ 0。
        // 有限でない位置は覚えず、前の位置も忘れる。ほかは、いつも position を次の前の位置にする。
        // 343 m/s を超えて動いたフレームは、HasJumped が真になる。
        void Update(const Vector3& position, float delta_seconds);
        // 前の位置を忘れる。次の Update は、速さ 0 になる。
        void Reset() noexcept;

        // メートル毎秒。
        [[nodiscard]] const Vector3& GetVelocity() const noexcept
        {
            return this->velocity;
        }

        [[nodiscard]] bool HasJumped() const noexcept
        {
            return this->has_jumped;
        }

      private:
        std::optional<Vector3> previous_position;
        Vector3 velocity;
        bool has_jumped = false;
    };

    // 音の速さを更新する。何から速さを求めるかは、この関数だけが決める。
    void UpdateSourceVelocity(Scene& scene, Entity source, const Vector3& position, float delta_seconds,
                              AudioVelocityTracker& velocity);
}
