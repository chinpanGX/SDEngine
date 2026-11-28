#include <algorithm>
#include <cmath>
#include <numbers>

#include <doctest/doctest.h>

#include "Core/Input.h"
#include "Core/Math.h"
#include "EditorLink/SceneCameraController.h"

// Scene View のカメラ操作。期待値は、テストの中に別に書いた式（三角関数での直接の計算）で出し、controller
// の関数は呼ばない。
namespace
{
    using SDEngine::Float3;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::EditorLink::SceneCameraController;
    using SDEngine::EditorLink::SceneCameraSettings;

    constexpr float TOLERANCE = 1e-4f;
    constexpr float DEG = std::numbers::pi_v<float> / 180.0f;

    InputEvent KeyDown(int32_t key)
    {
        return {.type = InputEventType::KeyDown, .key = key};
    }

    InputEvent KeyUp(int32_t key)
    {
        return {.type = InputEventType::KeyUp, .key = key};
    }

    InputEvent MouseDown(MouseButton button, float x, float y, bool alt = false)
    {
        return {.type = InputEventType::MouseDown, .button = button, .x = x, .y = y, .alt = alt};
    }

    InputEvent MouseUp(MouseButton button)
    {
        return {.type = InputEventType::MouseUp, .button = button};
    }

    InputEvent MouseMove(float x, float y)
    {
        return {.type = InputEventType::MouseMove, .x = x, .y = y};
    }

    InputEvent Wheel(float notches)
    {
        return {.type = InputEventType::MouseWheel, .wheel = notches};
    }

    InputEvent Advance(float seconds)
    {
        return {.type = InputEventType::Advance, .seconds = seconds};
    }

    // 原点を、-Z の 10 m 手前から見る（ヨー 0、ピッチ 0）。
    SceneCameraController LookingAtOriginFrom10Meters()
    {
        SceneCameraController camera;
        camera.SetPose({0, 0, 0}, 0.0f, 0.0f, 10.0f);
        return camera;
    }

    float Distance(const Float3& a, const Float3& b)
    {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }

    float AngleBetween(const Float3& a, const Float3& b)
    {
        const float dot = a.x * b.x + a.y * b.y + a.z * b.z;
        const float length = std::sqrt((a.x * a.x + a.y * a.y + a.z * a.z) * (b.x * b.x + b.y * b.y + b.z * b.z));
        return std::acos(std::clamp(dot / length, -1.0f, 1.0f));
    }

    // 参照の式: ヨーとピッチ（度）から前方。
    Float3 ReferenceForward(float yaw_degrees, float pitch_degrees)
    {
        const float yaw = yaw_degrees * DEG;
        const float pitch = pitch_degrees * DEG;
        return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
    }

    // 前方 1 m だけ W を押して進んだ量を、速度 speed で測る。
    float MoveForwardFor(float seconds, float speed)
    {
        SceneCameraController camera = LookingAtOriginFrom10Meters();
        camera.SetSpeed(speed);
        const Float3 before = camera.GetPosition();
        camera.HandleInput(MouseDown(MouseButton::Right, 100, 100));
        camera.HandleInput(KeyDown('W'));
        camera.HandleInput(Advance(seconds));
        camera.HandleInput(KeyUp('W'));
        camera.HandleInput(MouseUp(MouseButton::Right));
        return Distance(camera.GetPosition(), before);
    }
}

TEST_CASE("Alt + left drag orbits around the pivot")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const SceneCameraSettings& settings = camera.GetSettings();

    camera.HandleInput(MouseDown(MouseButton::Left, 100, 100, true));
    camera.HandleInput(MouseMove(140, 120));

    // 右へ 40 画素: ヨーが 40 * 度/画素 増える。下へ 20 画素: ピッチが 20 * 度/画素 下がる。
    const float yaw = 40.0f * settings.degrees_per_pixel;
    const float pitch = -20.0f * settings.degrees_per_pixel;
    const Float3 forward = ReferenceForward(yaw, pitch);
    const Float3 expected_position = {-forward.x * 10.0f, -forward.y * 10.0f, -forward.z * 10.0f};
    CHECK(Distance(camera.GetPosition(), expected_position) <= TOLERANCE);
    CHECK(AngleBetween(camera.GetForward(), forward) <= TOLERANCE);
    // 注視点は動かない。
    CHECK(Distance(camera.GetPivot(), {0, 0, 0}) <= TOLERANCE);
}

TEST_CASE("left drag without Alt does not move the camera")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const Float3 before = camera.GetPosition();

    camera.HandleInput(MouseDown(MouseButton::Left, 100, 100, false));
    camera.HandleInput(MouseMove(200, 150));

    CHECK(Distance(camera.GetPosition(), before) <= TOLERANCE);
    CHECK(camera.GetYawDegrees() == doctest::Approx(0.0f).epsilon(TOLERANCE));
}

TEST_CASE("mouse moves without a button do nothing, and the drag stops when the button is released")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();

    camera.HandleInput(MouseMove(10, 10));
    camera.HandleInput(MouseMove(300, 300));
    CHECK(camera.GetYawDegrees() == doctest::Approx(0.0f).epsilon(TOLERANCE));

    camera.HandleInput(MouseDown(MouseButton::Right, 300, 300));
    camera.HandleInput(MouseMove(310, 300));
    const float yaw = camera.GetYawDegrees();
    camera.HandleInput(MouseUp(MouseButton::Right));
    camera.HandleInput(MouseMove(400, 300));
    CHECK(camera.GetYawDegrees() == doctest::Approx(yaw).epsilon(TOLERANCE));
}

TEST_CASE("right drag looks around: right raises the yaw, down lowers the pitch, and the eye stays")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const SceneCameraSettings& settings = camera.GetSettings();
    const Float3 eye = camera.GetPosition();

    camera.HandleInput(MouseDown(MouseButton::Right, 100, 100));
    camera.HandleInput(MouseMove(160, 80));

    // 符号: 右へ動かすとヨーが増え（右を向く）、上へ動かすとピッチが増える（上を向く）。
    CHECK(camera.GetYawDegrees() == doctest::Approx(60.0f * settings.degrees_per_pixel).epsilon(TOLERANCE));
    CHECK(camera.GetPitchDegrees() == doctest::Approx(20.0f * settings.degrees_per_pixel).epsilon(TOLERANCE));
    CHECK(Distance(camera.GetPosition(), eye) <= TOLERANCE);
    // 向きは参照の式と同じ。
    CHECK(AngleBetween(camera.GetForward(), ReferenceForward(60.0f * settings.degrees_per_pixel,
                                                             20.0f * settings.degrees_per_pixel)) <= TOLERANCE);
}

TEST_CASE("the pitch stops before looking straight up or down")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();

    camera.HandleInput(MouseDown(MouseButton::Right, 0, 0));
    camera.HandleInput(MouseMove(0, -100000));
    CHECK(camera.GetPitchDegrees() == doctest::Approx(camera.GetSettings().max_pitch_degrees).epsilon(TOLERANCE));
    camera.HandleInput(MouseMove(0, 100000));
    CHECK(camera.GetPitchDegrees() == doctest::Approx(-camera.GetSettings().max_pitch_degrees).epsilon(TOLERANCE));
}

TEST_CASE("W, A, S, D, Q and E move along the camera while the right button is held")
{
    SceneCameraController camera;
    // ヨー 90 度（+X を向く）。前は +X、右は -Z、上は +Y。
    camera.SetPose({0, 0, 0}, 90.0f, 0.0f, 10.0f);
    camera.SetSpeed(2.0f);
    const Float3 start = camera.GetPosition();
    camera.HandleInput(MouseDown(MouseButton::Right, 0, 0));

    camera.HandleInput(KeyDown('W'));
    camera.HandleInput(Advance(1.0f));
    camera.HandleInput(KeyUp('W'));
    CHECK(Distance(camera.GetPosition(), {start.x + 2.0f, start.y, start.z}) <= TOLERANCE);

    camera.HandleInput(KeyDown('D'));
    camera.HandleInput(Advance(0.5f));
    camera.HandleInput(KeyUp('D'));
    CHECK(Distance(camera.GetPosition(), {start.x + 2.0f, start.y, start.z - 1.0f}) <= TOLERANCE);

    camera.HandleInput(KeyDown('E'));
    camera.HandleInput(Advance(0.5f));
    camera.HandleInput(KeyUp('E'));
    CHECK(Distance(camera.GetPosition(), {start.x + 2.0f, start.y + 1.0f, start.z - 1.0f}) <= TOLERANCE);

    camera.HandleInput(KeyDown('S'));
    camera.HandleInput(KeyDown('A'));
    camera.HandleInput(KeyDown('Q'));
    camera.HandleInput(Advance(0.5f));
    CHECK(Distance(camera.GetPosition(), {start.x + 1.0f, start.y, start.z}) <= TOLERANCE);
}

TEST_CASE("keys do not move the camera unless the right button is held")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const Float3 before = camera.GetPosition();

    camera.HandleInput(KeyDown('W'));
    camera.HandleInput(Advance(1.0f));

    CHECK(Distance(camera.GetPosition(), before) <= TOLERANCE);
}

TEST_CASE("movement during a right drag is proportional to the camera speed")
{
    const float moved_1 = MoveForwardFor(1.0f, 1.0f);
    const float moved_2 = MoveForwardFor(1.0f, 2.0f);
    const float moved_4 = MoveForwardFor(1.0f, 4.0f);

    CHECK(moved_1 == doctest::Approx(1.0f).epsilon(TOLERANCE));
    CHECK(std::abs(moved_2 - 2.0f * moved_1) <= TOLERANCE);
    CHECK(std::abs(moved_4 - 4.0f * moved_1) <= TOLERANCE);
}

TEST_CASE("Update moves with the real frame time and Reset releases everything")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    camera.SetSpeed(3.0f);
    const Float3 start = camera.GetPosition();
    camera.HandleInput(MouseDown(MouseButton::Right, 0, 0));
    camera.HandleInput(KeyDown('W'));

    camera.Update(0.5f);
    CHECK(Distance(camera.GetPosition(), {start.x, start.y, start.z + 1.5f}) <= TOLERANCE);

    camera.HandleInput({.type = InputEventType::Reset});
    camera.Update(0.5f);
    CHECK(Distance(camera.GetPosition(), {start.x, start.y, start.z + 1.5f}) <= TOLERANCE);
    CHECK_FALSE(camera.IsFlying());
}

TEST_CASE("the middle button pans: the scene follows the drag, so the camera moves the other way")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const SceneCameraSettings& settings = camera.GetSettings();

    camera.HandleInput(MouseDown(MouseButton::Middle, 100, 100));
    camera.HandleInput(MouseMove(150, 120));

    // ヨー 0 のとき、右は +X、上は +Y。右下へドラッグすると、景色が右下へ動くので、カメラは左上（-X、+Y）へ動く。
    const float scale = settings.pan_per_pixel_per_distance * 10.0f;
    CHECK(Distance(camera.GetPivot(), {-50.0f * scale, 20.0f * scale, 0.0f}) <= TOLERANCE);
    CHECK(Distance(camera.GetPosition(), {-50.0f * scale, 20.0f * scale, -10.0f}) <= TOLERANCE);
}

TEST_CASE("the wheel zooms toward the pivot, and during a right drag it changes the speed instead")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const SceneCameraSettings& settings = camera.GetSettings();

    camera.HandleInput(Wheel(2.0f));
    const float expected_distance = 10.0f * settings.zoom_factor_per_notch * settings.zoom_factor_per_notch;
    CHECK(camera.GetDistance() == doctest::Approx(expected_distance).epsilon(TOLERANCE));
    CHECK(Distance(camera.GetPosition(), {0, 0, -expected_distance}) <= TOLERANCE);
    CHECK(camera.GetSpeed() == doctest::Approx(settings.default_speed));

    camera.HandleInput(MouseDown(MouseButton::Right, 0, 0));
    camera.HandleInput(Wheel(1.0f));
    CHECK(camera.GetSpeed() ==
          doctest::Approx(settings.default_speed * settings.speed_factor_per_notch).epsilon(TOLERANCE));
    CHECK(camera.GetDistance() == doctest::Approx(expected_distance).epsilon(TOLERANCE));
}

TEST_CASE("the speed and the distance stay inside their ranges")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const SceneCameraSettings& settings = camera.GetSettings();

    camera.HandleInput(Wheel(-1000.0f));
    CHECK(camera.GetDistance() <= settings.max_distance);
    camera.HandleInput(Wheel(1000.0f));
    CHECK(camera.GetDistance() >= settings.min_distance);
    camera.SetSpeed(1e9f);
    CHECK(camera.GetSpeed() == doctest::Approx(settings.max_speed));
    camera.SetSpeed(0.0f);
    CHECK(camera.GetSpeed() == doctest::Approx(settings.min_speed));
}

TEST_CASE("F moves the pivot to the center of the selection AABB")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    SDEngine::Bounds bounds;
    bounds.Expand(Float3{1, 2, 3});
    bounds.Expand(Float3{3, 4, 5});

    camera.FocusOn(bounds);

    CHECK(Distance(camera.GetPivot(), {2, 3, 4}) <= TOLERANCE);
    // 向きは変えない。
    CHECK(camera.GetYawDegrees() == doctest::Approx(0.0f).epsilon(TOLERANCE));
}

TEST_CASE("FocusOn ignores an empty box")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();

    camera.FocusOn(SDEngine::Bounds{});

    CHECK(Distance(camera.GetPivot(), {0, 0, 0}) <= TOLERANCE);
    CHECK(camera.GetDistance() == doctest::Approx(10.0f));
}

TEST_CASE("SetCamera restores the same pose from a position and a rotation (SetViewCamera)")
{
    SceneCameraController original;
    original.SetPose({1, 2, 3}, 33.0f, -17.0f, 7.5f);
    original.SetSpeed(9.0f);

    SceneCameraController restored;
    restored.SetCamera(original.GetPosition(), original.GetRotation(), original.GetDistance(), original.GetSpeed());

    CHECK(Distance(restored.GetPosition(), original.GetPosition()) <= TOLERANCE);
    CHECK(Distance(restored.GetPivot(), original.GetPivot()) <= TOLERANCE);
    CHECK(restored.GetYawDegrees() == doctest::Approx(33.0f).epsilon(1e-3));
    CHECK(restored.GetPitchDegrees() == doctest::Approx(-17.0f).epsilon(1e-3));
    CHECK(restored.GetDistance() == doctest::Approx(7.5f));
    CHECK(restored.GetSpeed() == doctest::Approx(9.0f));
}

TEST_CASE("the revision grows only when the camera changes")
{
    SceneCameraController camera = LookingAtOriginFrom10Meters();
    const uint64_t revision = camera.GetRevision();

    camera.HandleInput(MouseMove(10, 10));
    camera.HandleInput(KeyDown('W'));
    camera.Update(1.0f);
    CHECK(camera.GetRevision() == revision);

    camera.HandleInput(Wheel(1.0f));
    CHECK(camera.GetRevision() > revision);
}
