#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "../Scripts/WalkInput.h"
#include "DemoTestHelpers.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/KeyCode.h"
#include "Scene/ScriptTest.h"
#include "Scene/Transform.h"
#include "Scene/VrmNodeReference.h"

using SDEngine::Quaternion;
using SDEngine::Scene::AnimatorControl;
using SDEngine::Scene::AnimatorId;
using SDEngine::Scene::Entity;
using SDEngine::Scene::KeyCode;
using SDEngine::Scene::Scene;
using SDEngine::Scene::Transform;
using SDEngine::Scene::VrmNodeReference;
using SDEngine::Scene::WalkInput;

namespace
{
    // VrmNodeReference を持つエンティティの回転。並びは、シーンの構成が変わらなければ同じ。
    std::vector<Quaternion> CaptureRotations(Scene& scene)
    {
        std::vector<Quaternion> rotations;
        scene.ForEach<VrmNodeReference>(
            [&rotations](Entity entity) { rotations.push_back(entity.Read<Transform>().local_rotation); });
        return rotations;
    }

    float AngleDegrees(const Quaternion& a, const Quaternion& b)
    {
        const float dot = std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
        return 2.0f * std::acos(std::min(dot, 1.0f)) * 180.0f / std::numbers::pi_v<float>;
    }
}

SDENGINE_PLAY_TEST(WalkSceneMovesFromIdleToWalk, "Assets/Scenes/Walk.scene")
{
    const auto character = FindFirst<WalkInput>(ctx.GetScene());
    SDENGINE_CHECK(character.has_value());
    if (!character.has_value())
    {
        return;
    }
    AnimatorControl control(ctx.GetScene(), *character);
    ctx.Step(10);
    const auto first = control.GetCurrentState();
    SDENGINE_CHECK(first.has_value() && first->name == AnimatorId("Idle"));
    if (!first.has_value())
    {
        return;
    }
    // 比べる相手: W を押さずに、同じ回数だけ進めた待機の姿勢。
    const auto start = static_cast<float>(first->progress);
    ctx.Step(18);
    SDENGINE_CHECK(control.GetCurrentState()->name == AnimatorId("Idle"));
    const auto idle_pose = CaptureRotations(ctx.GetScene());
    // 同じ待機の位置に戻す。Play の更新では、時間が進まない。
    control.Play(AnimatorId("Idle"), start);
    ctx.Step(1);
    SDENGINE_CHECK_NEAR(control.GetCurrentState()->progress, start, 0.0001);
    ctx.PressKey(KeyCode::W);
    ctx.Step(8);
    SDENGINE_CHECK(control.IsInTransition());
    ctx.Step(10);
    SDENGINE_CHECK(control.GetCurrentState()->name == AnimatorId("Walk"));
    SDENGINE_CHECK(!control.IsInTransition());
    const auto walk_pose = CaptureRotations(ctx.GetScene());
    SDENGINE_CHECK_EQ(walk_pose.size(), idle_pose.size());
    if (walk_pose.size() != idle_pose.size())
    {
        return;
    }
    // 状態だけが歩きに変わり、姿勢が待機のままなら、違いは 0 個になる。
    // 2 つの .vrma をこの時刻で比べると、両方が持つ 21 個のうち 19 個以上が 5 度以上違う。VRM の制約で動く骨も
    // 数えるので、測った値は 33 個。待機どうしでは、制約の骨を入れても 0 個なので、間の 10 個で分ける。
    int32_t changed = 0;
    for (size_t i = 0; i < walk_pose.size(); ++i)
    {
        if (AngleDegrees(walk_pose[i], idle_pose[i]) >= 5.0f)
        {
            ++changed;
        }
    }
    SDENGINE_CHECK(changed >= 10);
}
