#include "pch.h"
#include "Scene/Audio/AudioVelocity.h"

#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        // これより速ければ、動いたのではなく、瞬間に移したとみなす。音速と同じ値だが、別の決まり。
        constexpr double MAX_CONTINUOUS_SPEED = 343.0;
    }

    void AudioVelocityTracker::Update(const Vector3& position, float delta_seconds)
    {
        const std::optional<Vector3> previous = this->previous_position;
        this->Reset();
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
        {
            return;
        }
        // 時間が 0 でも覚える。Time Scale 0 のあいだの移動を、戻したフレームの速さにしないため。
        this->previous_position = position;
        if (!previous.has_value() || !(delta_seconds > 0.0f))
        {
            return;
        }
        const double seconds = static_cast<double>(delta_seconds);
        const double x = (static_cast<double>(position.x) - static_cast<double>(previous->x)) / seconds;
        const double y = (static_cast<double>(position.y) - static_cast<double>(previous->y)) / seconds;
        const double z = (static_cast<double>(position.z) - static_cast<double>(previous->z)) / seconds;
        this->velocity = Vector3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        this->has_jumped = std::hypot(x, y, z) > MAX_CONTINUOUS_SPEED;
    }

    void AudioVelocityTracker::Reset() noexcept
    {
        this->previous_position.reset();
        this->velocity = Vector3{};
        this->has_jumped = false;
    }

    void UpdateSourceVelocity(Scene& /*scene*/, Entity /*source*/, const Vector3& position, float delta_seconds,
                              AudioVelocityTracker& velocity)
    {
        velocity.Update(position, delta_seconds);
    }
}
