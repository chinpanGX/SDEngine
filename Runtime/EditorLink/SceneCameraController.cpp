#include "pch.h"

#include "EditorLink/SceneCameraController.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr float DEGREES_TO_RADIANS = std::numbers::pi_v<float> / 180.0f;
        constexpr float RADIANS_TO_DEGREES = 180.0f / std::numbers::pi_v<float>;

        // W、A、S、D、Q、E の添字。
        int32_t KeyIndex(int32_t key)
        {
            switch (key)
            {
            case 'W':
                return 0;
            case 'A':
                return 1;
            case 'S':
                return 2;
            case 'D':
                return 3;
            case 'Q':
                return 4;
            case 'E':
                return 5;
            default:
                return -1;
            }
        }

        Float3 Add(const Float3& a, const Float3& b)
        {
            return {a.x + b.x, a.y + b.y, a.z + b.z};
        }

        Float3 Scale(const Float3& a, float scale)
        {
            return {a.x * scale, a.y * scale, a.z * scale};
        }
    }

    SceneCameraController::SceneCameraController(const SceneCameraSettings& settings)
        : settings(settings), speed(settings.default_speed)
    {
    }

    Float3 SceneCameraController::GetForward() const noexcept
    {
        const float cos_pitch = std::cos(this->pitch);
        return {cos_pitch * std::sin(this->yaw), std::sin(this->pitch), cos_pitch * std::cos(this->yaw)};
    }

    Float3 SceneCameraController::GetRight() const noexcept
    {
        return {std::cos(this->yaw), 0.0f, -std::sin(this->yaw)};
    }

    Float3 SceneCameraController::GetPosition() const noexcept
    {
        return Add(this->pivot, Scale(this->GetForward(), -this->distance));
    }

    Float4 SceneCameraController::GetRotation() const noexcept
    {
        return MakeLookRotation(this->GetForward(), {0.0f, 1.0f, 0.0f});
    }

    float SceneCameraController::GetYawDegrees() const noexcept
    {
        return this->yaw * RADIANS_TO_DEGREES;
    }

    float SceneCameraController::GetPitchDegrees() const noexcept
    {
        return this->pitch * RADIANS_TO_DEGREES;
    }

    void SceneCameraController::ClampAndTouch()
    {
        const float max_pitch = this->settings.max_pitch_degrees * DEGREES_TO_RADIANS;
        this->pitch = std::clamp(this->pitch, -max_pitch, max_pitch);
        this->distance = std::clamp(this->distance, this->settings.min_distance, this->settings.max_distance);
        ++this->revision;
    }

    void SceneCameraController::SetPose(const Float3& new_pivot, float yaw_degrees, float pitch_degrees,
                                        float new_distance)
    {
        this->pivot = new_pivot;
        this->yaw = yaw_degrees * DEGREES_TO_RADIANS;
        this->pitch = pitch_degrees * DEGREES_TO_RADIANS;
        this->distance = new_distance;
        this->ClampAndTouch();
    }

    void SceneCameraController::SetCamera(const Float3& position, const Float4& rotation, float new_distance,
                                          float new_speed)
    {
        // 向きの +Z は、回転の行列の 3 行目（MakeLookRotation の基底の並び）。
        const Matrix4x4 matrix = MakeRotation(rotation);
        const Float3 forward = {matrix.m[2][0], matrix.m[2][1], matrix.m[2][2]};
        this->yaw = std::atan2(forward.x, forward.z);
        this->pitch = std::asin(std::clamp(forward.y, -1.0f, 1.0f));
        this->distance = new_distance;
        this->speed = std::clamp(new_speed, this->settings.min_speed, this->settings.max_speed);
        this->ClampAndTouch();
        this->pivot = Add(position, Scale(this->GetForward(), this->distance));
    }

    void SceneCameraController::SetSpeed(float new_speed)
    {
        const float clamped = std::clamp(new_speed, this->settings.min_speed, this->settings.max_speed);
        if (clamped == this->speed)
        {
            // 変わらない設定の送り直し（エディタがつなぐたびに送る）では、ViewCamera を出さない。
            return;
        }
        this->speed = clamped;
        ++this->revision;
    }

    void SceneCameraController::Rotate(float delta_x, float delta_y, bool keep_position)
    {
        const Float3 position = this->GetPosition();
        const float step = this->settings.degrees_per_pixel * DEGREES_TO_RADIANS;
        this->yaw += delta_x * step;
        this->pitch -= delta_y * step;
        this->ClampAndTouch();
        if (keep_position)
        {
            // 見回しでは、カメラの位置を変えず、注視点を向きに合わせて動かす。
            this->pivot = Add(position, Scale(this->GetForward(), this->distance));
        }
    }

    void SceneCameraController::HandleInput(const InputEvent& event)
    {
        switch (event.type)
        {
        case InputEventType::KeyDown:
        case InputEventType::KeyUp:
            if (const int32_t index = KeyIndex(event.key); index >= 0)
            {
                this->keys_down[index] = event.type == InputEventType::KeyDown;
            }
            break;
        case InputEventType::MouseDown:
            this->last_x = event.x;
            this->last_y = event.y;
            if (event.button == MouseButton::Right)
            {
                this->flying = true;
            }
            else if (event.button == MouseButton::Left && event.alt)
            {
                this->orbiting = true;
            }
            else if (event.button == MouseButton::Middle)
            {
                this->panning = true;
            }
            break;
        case InputEventType::MouseUp:
            if (event.button == MouseButton::Right)
            {
                this->flying = false;
            }
            else if (event.button == MouseButton::Left)
            {
                this->orbiting = false;
            }
            else
            {
                this->panning = false;
            }
            break;
        case InputEventType::MouseMove: {
            const float delta_x = event.x - this->last_x;
            const float delta_y = event.y - this->last_y;
            this->last_x = event.x;
            this->last_y = event.y;
            if (this->flying)
            {
                this->Rotate(delta_x, delta_y, true);
            }
            else if (this->orbiting)
            {
                this->Rotate(delta_x, delta_y, false);
            }
            else if (this->panning)
            {
                // ドラッグした向きに、景色が動く（カメラは逆へ動く）。
                const Float3 right = this->GetRight();
                const Float3 forward = this->GetForward();
                const Float3 up = {forward.y * right.z - forward.z * right.y, forward.z * right.x - forward.x * right.z,
                                   forward.x * right.y - forward.y * right.x};
                const float scale = this->settings.pan_per_pixel_per_distance * this->distance;
                this->pivot = Add(this->pivot, Add(Scale(right, -delta_x * scale), Scale(up, delta_y * scale)));
                ++this->revision;
            }
            break;
        }
        case InputEventType::MouseWheel:
            if (this->flying)
            {
                this->speed = std::clamp(this->speed * std::pow(this->settings.speed_factor_per_notch, event.wheel),
                                         this->settings.min_speed, this->settings.max_speed);
                ++this->revision;
            }
            else
            {
                this->distance *= std::pow(this->settings.zoom_factor_per_notch, event.wheel);
                this->ClampAndTouch();
            }
            break;
        case InputEventType::Reset:
            this->flying = this->orbiting = this->panning = false;
            std::ranges::fill(this->keys_down, false);
            break;
        case InputEventType::Advance:
            this->Update(event.seconds);
            break;
        }
    }

    void SceneCameraController::Update(float delta_seconds)
    {
        if (!this->flying || delta_seconds <= 0.0f)
        {
            return;
        }
        const float forward_input = (this->keys_down[0] ? 1.0f : 0.0f) - (this->keys_down[2] ? 1.0f : 0.0f);
        const float right_input = (this->keys_down[3] ? 1.0f : 0.0f) - (this->keys_down[1] ? 1.0f : 0.0f);
        const float up_input = (this->keys_down[5] ? 1.0f : 0.0f) - (this->keys_down[4] ? 1.0f : 0.0f);
        if (forward_input == 0.0f && right_input == 0.0f && up_input == 0.0f)
        {
            return;
        }
        const float step = this->speed * delta_seconds;
        Float3 move = Scale(this->GetForward(), forward_input * step);
        move = Add(move, Scale(this->GetRight(), right_input * step));
        move = Add(move, {0.0f, up_input * step, 0.0f});
        this->pivot = Add(this->pivot, move);
        ++this->revision;
    }

    void SceneCameraController::FocusOn(const Bounds& bounds)
    {
        if (bounds.IsEmpty())
        {
            return;
        }
        this->pivot = {(bounds.min.x + bounds.max.x) / 2, (bounds.min.y + bounds.max.y) / 2,
                       (bounds.min.z + bounds.max.z) / 2};
        const float dx = bounds.max.x - bounds.min.x;
        const float dy = bounds.max.y - bounds.min.y;
        const float dz = bounds.max.z - bounds.min.z;
        const float radius = std::sqrt(dx * dx + dy * dy + dz * dz) / 2;
        this->distance = std::max(this->settings.focus_min_distance, radius * this->settings.focus_distance_per_radius);
        this->ClampAndTouch();
    }
}
