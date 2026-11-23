#pragma once

#include <cstdint>

#include "Core/Input.h"
#include "Core/Math.h"

namespace SDEngine::EditorLink
{
    // Scene View のカメラ操作の式と定数（FR-SV-03）。Unity
    // の操作感に近い暫定値で、最後の人の確認（docs/実装計画/99）で決める （D-PH-23）。テストの期待値は、同じ定数から
    // CPU の式で出す。
    struct SceneCameraSettings
    {
        // 1 画素あたりの回転の角度（度）。右ドラッグの見回しと、Alt+左ドラッグの回転の両方。
        float degrees_per_pixel = 0.25f;
        // パンの 1 画素あたりの移動量は、注視点までの距離に、この値を掛ける。
        float pan_per_pixel_per_distance = 0.0015f;
        // ホイール 1 目盛り（奥へ回す向き）で、注視点までの距離に掛ける倍率。
        float zoom_factor_per_notch = 0.85f;
        float min_distance = 0.05f;
        float max_distance = 10000.0f;
        // 右ドラッグ中の WASD、Q / E の移動の速さ（メートル毎秒）の既定値と範囲。
        float default_speed = 5.0f;
        float min_speed = 0.1f;
        float max_speed = 500.0f;
        // 右ドラッグ中のホイール 1 目盛りで、速度に掛ける倍率。
        float speed_factor_per_notch = 1.25f;
        // ピッチの範囲（度）。真上と真下では、右の向きが決まらないため、手前で止める。
        float max_pitch_degrees = 89.0f;
        // F のフォーカス: 注視点までの距離 = 選択物の AABB の半径 * この値（縦の画角 60 度で、箱が収まる値）。
        float focus_distance_per_radius = 2.0f;
        float focus_min_distance = 0.5f;
    };

    // 注視点、向き（ヨーとピッチ）、距離、速度でカメラを表す。左手系、Y が上、メートル（D-CNV-01）。ヨー 0 で +Z
    // を向き、
    // ヨーが増えると右（+X）へ向く。ピッチが増えると上を向く。位置は、注視点から前方の逆へ距離だけ離れたところ。
    // 操作（HandleInput と Update）は、定常状態でヒープを確保しない（D-ENG-37）。メインスレッドだけが使う。
    class SceneCameraController
    {
      public:
        explicit SceneCameraController(const SceneCameraSettings& settings = {});

        // 注視点、ヨーとピッチ（度）、距離を置く。速度は変えない。
        void SetPose(const Float3& pivot, float yaw_degrees, float pitch_degrees, float distance);

        // 位置、向き（クォータニオン）、距離、速度から置く（SetViewCamera。D-EDT-21）。
        void SetCamera(const Float3& position, const Float4& rotation, float distance, float speed);

        void HandleInput(const InputEvent& event);
        // 右ドラッグ中だけ、押している WASD / Q / E の向きに、速度 * 経過時間だけ動く。
        void Update(float delta_seconds);

        // 選択物の AABB の中心を注視点にし、箱が収まる距離にする。空の箱は何もしない。
        void FocusOn(const Bounds& bounds);

        void SetSpeed(float speed);

        [[nodiscard]] const SceneCameraSettings& GetSettings() const noexcept
        {
            return this->settings;
        }
        [[nodiscard]] Float3 GetPivot() const noexcept
        {
            return this->pivot;
        }
        [[nodiscard]] Float3 GetPosition() const noexcept;
        [[nodiscard]] Float3 GetForward() const noexcept;
        // 向きのクォータニオン（Camera::rotation と同じ）。
        [[nodiscard]] Float4 GetRotation() const noexcept;
        [[nodiscard]] float GetDistance() const noexcept
        {
            return this->distance;
        }
        [[nodiscard]] float GetSpeed() const noexcept
        {
            return this->speed;
        }
        // 度。
        [[nodiscard]] float GetYawDegrees() const noexcept;
        [[nodiscard]] float GetPitchDegrees() const noexcept;
        // 右ボタンを押している（見回しと WASD の最中）。
        [[nodiscard]] bool IsFlying() const noexcept
        {
            return this->flying;
        }
        // カメラの値が変わるたびに 1 つ増える。
        [[nodiscard]] uint64_t GetRevision() const noexcept
        {
            return this->revision;
        }

      private:
        [[nodiscard]] Float3 GetRight() const noexcept;
        void Rotate(float delta_x, float delta_y, bool keep_position);
        void ClampAndTouch();

        SceneCameraSettings settings;
        Float3 pivot = {0, 0, 0};
        // ラジアン。
        float yaw = 0.0f;
        float pitch = 0.0f;
        float distance = 10.0f;
        float speed = 5.0f;
        uint64_t revision = 0;

        bool flying = false;
        bool orbiting = false;
        bool panning = false;
        float last_x = 0.0f;
        float last_y = 0.0f;
        // W、A、S、D、Q、E の順。
        bool keys_down[6] = {};
    };
}
