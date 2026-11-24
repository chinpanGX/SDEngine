#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Vrm/VrmImporter.h"
#include "Asset/Vrm/VrmaImporter.h"
#include "Common/AllocationCounter.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/AnimatorSystem.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/VrmNodeReference.h"

using SDEngine::Tests::TestGuid;

namespace
{
    using namespace SDEngine::Scene;
    using SDEngine::AssetRef;
    using SDEngine::Guid;

    // 同梱の VRM と歩行の .vrma を 1 つずつ返すテスト用の提供実装。
    class TestProvider final : public IAnimationProvider
    {
      public:
        TestProvider()
        {
            auto vrm = SDEngine::Asset::ImportVrm(SDEngine::Tests::AssetsPath(
                "Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
            auto clip_result =
                SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Walk/walk_normal_002.vrma"));
            REQUIRE(vrm.has_value());
            REQUIRE(clip_result.has_value());
            this->model = std::move(*vrm);
            this->clip = std::move(*clip_result);
            this->rest = MakeHumanoidRestPose(this->model);
        }

        const HumanoidRestPose* FindRestPose(const AssetRef& ref) override
        {
            return ref == VrmRef() ? &this->rest : nullptr;
        }

        const SDEngine::Asset::AnimationClip* FindClip(const AssetRef& ref) override
        {
            return ref == ClipRef() ? &this->clip : nullptr;
        }

        static AssetRef VrmRef()
        {
            return {TestGuid(900), 0};
        }
        static AssetRef ClipRef()
        {
            return {TestGuid(901), 0};
        }

        SDEngine::Asset::VrmModel model;
        SDEngine::Asset::AnimationClip clip;
        HumanoidRestPose rest;
    };

    // モデルの全ノードをエンティティにし、根に Animator を付ける。ノードの番号は node_index に入れる。
    struct AnimatorFixture
    {
        TestProvider provider;
        Scene scene;
        Entity root;
        std::vector<Guid> nodes;

        AnimatorFixture() : root(*scene.CreateEntity(TestGuid(1)))
        {
            SetAnimationProvider(&this->provider);
            root.Add(Transform{});
            root.Add(LocalToWorld{});
            Animator animator;
            animator.clips = {TestProvider::ClipRef()};
            root.Add(animator);

            const auto& model_nodes = this->provider.model.model.nodes;
            std::vector<Entity> entities;
            for (size_t i = 0; i < model_nodes.size(); ++i)
            {
                Entity e = *scene.CreateEntity(TestGuid(1000 + static_cast<uint32_t>(i)));
                Transform transform;
                const auto& n = model_nodes[i];
                transform.local_position = {n.translation.x, n.translation.y, n.translation.z};
                transform.local_rotation = {n.rotation.x, n.rotation.y, n.rotation.z, n.rotation.w};
                transform.local_scale = {n.scale.x, n.scale.y, n.scale.z};
                e.Add(transform);
                e.Add(LocalToWorld{});
                e.Add(VrmNodeReference{TestProvider::VrmRef(), static_cast<int32_t>(i)});
                entities.push_back(e);
                this->nodes.push_back(e.GetGuid());
            }
            std::vector<uint32_t> counts(model_nodes.size() + 1, 0);
            for (size_t i = 0; i < model_nodes.size(); ++i)
            {
                const int32_t parent = model_nodes[i].parent;
                const size_t slot = parent < 0 ? model_nodes.size() : static_cast<size_t>(parent);
                const Entity& parent_entity = parent < 0 ? root : entities[static_cast<size_t>(parent)];
                REQUIRE(scene.SetParent(entities[i], parent_entity, counts[slot]++).has_value());
            }
        }

        ~AnimatorFixture()
        {
            SetAnimationProvider(nullptr);
        }

        Entity Bone(const char* humanoid_name)
        {
            const auto* bone = this->provider.rest.Find(humanoid_name);
            REQUIRE(bone != nullptr);
            return *scene.FindEntity(this->nodes[bone->node]);
        }

        void Step(float delta)
        {
            AnimatorSystem system;
            SystemContext context{this->scene, FrameTime{delta, 0}};
            system.Update(context);
        }
    };
}

TEST_CASE("AnimatorSystem: registered as PlayingOnly before TransformSystem, and the component is listed")
{
    const auto desc = SystemRegistry::Get().Find("AnimatorSystem");
    REQUIRE(desc.has_value());
    CHECK(desc->get().run_mode == SystemRunMode::PlayingOnly);
    CHECK(std::ranges::find(desc->get().before, "TransformSystem") != desc->get().before.end());
    CHECK(ComponentRegistry::Get().Find("Animator").has_value());
}

TEST_CASE("AnimatorSystem: the hips move after a step and the playback position advances by delta times speed")
{
    AnimatorFixture f;
    const Entity hips = f.Bone("hips");
    const auto before = hips.Read<Transform>();
    f.root.Get<Animator>().speed = 2.0f;
    f.Step(0.25f);
    f.Step(0.25f);
    CHECK(f.root.Read<AnimatorPlaybackState>().position == doctest::Approx(1.0));
    CHECK(f.root.Read<AnimatorPlaybackState>().targets.size() > 10);
    const auto after = hips.Read<Transform>();
    CHECK(!(after.local_rotation == before.local_rotation));
}

TEST_CASE("AnimatorSystem: a disabled Animator leaves the bones alone")
{
    AnimatorFixture f;
    const Entity hips = f.Bone("hips");
    const auto before = hips.Read<Transform>();
    f.root.Get<Animator>().enabled = false;
    f.Step(0.5f);
    CHECK(hips.Read<Transform>().local_rotation == before.local_rotation);
}

TEST_CASE("AnimatorSystem: ApplyAnimatorPoses puts the bones at the given time and logs the lowest foot point")
{
    AnimatorFixture f;
    ApplyAnimatorPoses(f.scene, 0.5);
    CHECK(f.root.Read<AnimatorPlaybackState>().position == doctest::Approx(0.5));
    UpdateTransforms(f.scene);
    // 足のボーンの原点のワールドの高さ（判定しない。FR-ANIM-02 の記録）。
    float lowest = 1e9f;
    for (const char* name : {"leftFoot", "rightFoot", "leftToes", "rightToes"})
    {
        if (f.provider.rest.Find(name) != nullptr)
        {
            lowest = std::min(lowest, f.Bone(name).Read<LocalToWorld>().matrix._42);
        }
    }
    MESSAGE("lowest foot bone height at t=0.5: " << lowest);
    CHECK(lowest < 1e9f);
}

TEST_CASE("AnimatorSystem: no heap allocation per frame after the first frame")
{
    AnimatorFixture f;
    f.Step(0.016f);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int i = 0; i < 10; ++i)
    {
        f.Step(0.016f);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

TEST_CASE("test_animation_pose.scene loads with an Animator and bone references")
{
    using namespace SDEngine::Scene;
    const std::string text =
        SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Scenes/test_animation_pose.scene");
    REQUIRE_FALSE(text.empty());
    Scene scene;
    const auto loaded = LoadSceneYaml(scene, text);
    INFO((loaded.has_value() ? std::string() : loaded.error().message));
    REQUIRE(loaded.has_value());
    size_t animators = 0;
    scene.ForEach<Animator>([&](Entity entity) {
        const auto& animator = entity.Get<Animator>();
        ++animators;
        REQUIRE(animator.clips.size() == 1);
        CHECK(animator.clips[0].guid.ToString() == "05bb7af621cc49039321ec4a90086952");
        CHECK(animator.loop);
    });
    CHECK(animators == 1);
    size_t bones = 0;
    scene.ForEach<VrmNodeReference>([&](Entity) { ++bones; });
    CHECK(bones > 100);
}
