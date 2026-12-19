#include "../Scripts/OrbitCamera.h"
#include "DemoTestHelpers.h"
#include "Scene/ScriptTest.h"
#include "Scene/VirtualCameraOrbit.h"

using SDEngine::Scene::OrbitCamera;
using SDEngine::Scene::VirtualCameraOrbit;

// カメラは中心の −X 側の 4 m にあり、+X を向く。
SDENGINE_PLAY_TEST(OrbitCameraStartsFromCameraPosition, "Assets/Tests/Scenes/OrbitCameraTest.scene")
{
    const auto camera = FindFirst<OrbitCamera>(ctx.GetScene());
    SDENGINE_CHECK(camera.has_value());
    if (!camera.has_value())
    {
        return;
    }
    ctx.Step(1);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().horizontal_axis, 90.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().vertical_axis, 0.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().radius, 4.0f, 1e-3f);
}

SDENGINE_PLAY_TEST(OrbitCameraFollowsRightDragAndWheel, "Assets/Tests/Scenes/OrbitCameraTest.scene")
{
    const auto camera = FindFirst<OrbitCamera>(ctx.GetScene());
    SDENGINE_CHECK(camera.has_value());
    if (!camera.has_value())
    {
        return;
    }
    ctx.Step(1);
    ctx.MoveMouse(40, 0);
    ctx.Step(1);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().horizontal_axis, 90.0f, 1e-3f);
    ctx.PressMouseButton(1);
    ctx.MoveMouse(40, -40);
    ctx.Step(1);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().horizontal_axis, 100.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().vertical_axis, 10.0f, 1e-3f);
    ctx.ReleaseMouseButton(1);
    ctx.ScrollWheel(1.0f);
    ctx.Step(1);
    SDENGINE_CHECK_NEAR(camera->Read<VirtualCameraOrbit>().radius, 3.6f, 1e-3f);
}
