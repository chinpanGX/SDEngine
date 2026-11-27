#include "pch.h"
#include "RenderPipeline/SunState.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        float Length(const Float3& v) noexcept
        {
            return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        }
    }

    bool SunState::Update(const Float3& to_light, const Float3& radiance, bool uniform, bool has_sun) noexcept
    {
        this->jump = !this->has_reference || uniform != this->reference_uniform || has_sun != this->reference_has_sun;
        const float length = Length(to_light);
        const Float3 direction =
            length > 0.0f ? Float3{to_light.x / length, to_light.y / length, to_light.z / length} : Float3{0, 1, 0};
        bool moved = this->jump;
        if (!moved)
        {
            // 小さい角度は cos では float の精度が足りないので、外積の長さ（sin）で比べる。
            const Float3& r = this->reference_direction;
            const Float3 cross{r.y * direction.z - r.z * direction.y, r.z * direction.x - r.x * direction.z,
                               r.x * direction.y - r.y * direction.x};
            const float dot = r.x * direction.x + r.y * direction.y + r.z * direction.z;
            const float min_sine = std::sin(MOVED_ANGLE_DEG * 3.14159265358979f / 180.0f);
            const bool turned = dot < 0.0f || Length(cross) >= min_sine;
            const Float3 delta{radiance.x - this->reference_radiance.x, radiance.y - this->reference_radiance.y,
                               radiance.z - this->reference_radiance.z};
            const float scale = std::max({Length(radiance), Length(this->reference_radiance), 1e-6f});
            moved = turned || Length(delta) / scale >= MOVED_RELATIVE_INTENSITY;
        }
        if (moved)
        {
            this->reference_direction = direction;
            this->reference_radiance = radiance;
            this->reference_uniform = uniform;
            this->reference_has_sun = has_sun;
            this->has_reference = true;
        }
        return moved;
    }
}
