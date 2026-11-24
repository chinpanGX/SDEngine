#include <algorithm>
#include <cmath>
#include <cstring>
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
#include "Scene/SkinBinding.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/SkinningPoseSystem.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/VrmNodeReference.h"
#include "RenderPipeline/Skinning/SkinningPass.h"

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

TEST_CASE("AnimatorSystem: 停止中（Animator を無効にしたとき）はボーンが動かず保存した姿勢が残る")
{
    AnimatorFixture f;
    std::vector<Transform> before;
    for (const Guid& guid : f.nodes)
    {
        before.push_back(f.scene.FindEntity(guid)->Read<Transform>());
    }
    f.root.Get<Animator>().enabled = false;
    f.Step(0.5f);
    f.Step(0.5f);
    for (size_t i = 0; i < f.nodes.size(); ++i)
    {
        const Transform after = f.scene.FindEntity(f.nodes[i])->Read<Transform>();
        CHECK(after.local_rotation == before[i].local_rotation);
        CHECK(after.local_position == before[i].local_position);
    }
    CHECK(f.root.Read<AnimatorPlaybackState>().position == doctest::Approx(0.0));
}

TEST_CASE("AnimatorSystem: pose_version advances every frame while playing and not while stopped")
{
    AnimatorFixture f;
    Entity mesh = *f.scene.CreateEntity(TestGuid(5000));
    mesh.Add(LocalToWorld{});
    SkinnedMeshRenderer renderer;
    renderer.bones = {{f.Bone("hips").GetGuid()}};
    mesh.Add(renderer);
    SkinBinding binding;
    binding.inverse_bind_matrices.assign(1, LocalToWorld{}.matrix);
    mesh.Add(binding);

    uint32_t last = mesh.Read<SkinBinding>().pose_version;
    for (int frame = 0; frame < 3; ++frame)
    {
        f.Step(0.25f);
        UpdateTransforms(f.scene);
        CHECK(UpdateSkinPose(f.scene, mesh));
        CHECK(mesh.Read<SkinBinding>().pose_version == last + 1);
        last = mesh.Read<SkinBinding>().pose_version;
    }
    f.root.Get<Animator>().enabled = false;
    for (int frame = 0; frame < 2; ++frame)
    {
        f.Step(0.25f);
        UpdateTransforms(f.scene);
        CHECK_FALSE(UpdateSkinPose(f.scene, mesh));
        CHECK(mesh.Read<SkinBinding>().pose_version == last);
    }
}

TEST_CASE("AnimatorSystem: a clip that cannot be bound is not retried every frame")
{
    AnimatorFixture f;
    f.root.Get<Animator>().clips = {AssetRef{TestGuid(777), 0}};
    f.Step(0.016f);
    const auto& state = f.root.Read<AnimatorPlaybackState>();
    CHECK_FALSE(state.bound);
    CHECK(state.bind_failed);
    f.Step(0.016f);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int i = 0; i < 10; ++i)
    {
        f.Step(0.016f);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

TEST_CASE("AnimatorSystem: ApplyAnimatorPoses puts the bones at the given time and logs the lowest skinned vertex")
{
    AnimatorFixture f;
    ApplyAnimatorPoses(f.scene, 0.5);
    CHECK(f.root.Read<AnimatorPlaybackState>().position == doctest::Approx(0.5));
    UpdateTransforms(f.scene);

    // 計画の測り方: SkinVerticesOnCpu で変形した頂点のワールドの最小 y（判定しない。FR-ANIM-02 の記録）。
    const auto& model = f.provider.model.model;
    float lowest_vertex = 1e9f;
    size_t vertices = 0;
    for (size_t node_index = 0; node_index < model.nodes.size(); ++node_index)
    {
        const SDEngine::Asset::NodeData& node = model.nodes[node_index];
        if (node.mesh < 0 || node.skin < 0)
        {
            continue;
        }
        const SDEngine::Asset::SkinData& skin = model.skins[static_cast<size_t>(node.skin)];
        const auto world_of = [&](int32_t index) {
            const Entity entity = *f.scene.FindEntity(f.nodes[static_cast<size_t>(index)]);
            const DirectX::XMFLOAT4X4& m = entity.Read<LocalToWorld>().matrix;
            SDEngine::Matrix4x4 result;
            std::memcpy(result.m, &m, sizeof(result.m));
            return result;
        };
        const SDEngine::Matrix4x4 mesh_world = world_of(static_cast<int32_t>(node_index));
        DirectX::XMFLOAT4X4 mesh_world_dx;
        std::memcpy(&mesh_world_dx, mesh_world.m, sizeof(mesh_world.m));
        DirectX::XMFLOAT4X4 mesh_inverse_dx;
        DirectX::XMStoreFloat4x4(&mesh_inverse_dx,
                                 DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&mesh_world_dx)));
        SDEngine::Matrix4x4 mesh_inverse;
        std::memcpy(mesh_inverse.m, &mesh_inverse_dx, sizeof(mesh_inverse.m));

        // ボーンの行列 = 逆バインド行列 × ボーンのワールド行列 × メッシュのワールド行列の逆（GPU に渡す行列と同じ）。
        std::vector<SDEngine::Matrix4x4> bones;
        for (size_t j = 0; j < skin.joints.size(); ++j)
        {
            bones.push_back(SDEngine::Multiply(
                SDEngine::Multiply(skin.inverse_bind_matrices[j], world_of(skin.joints[j])), mesh_inverse));
        }
        for (const SDEngine::Asset::MeshPrimitive& primitive : model.meshes[static_cast<size_t>(node.mesh)].primitives)
        {
            const auto skinned =
                SDEngine::RenderPipeline::SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, bones);
            for (const SDEngine::Float3& point : skinned)
            {
                lowest_vertex = std::min(lowest_vertex, SDEngine::TransformPoint(point, mesh_world).y);
            }
            vertices += skinned.size();
        }
    }
    REQUIRE(vertices > 0);
    MESSAGE("lowest skinned vertex height at t=0.5: " << lowest_vertex);
    CHECK(lowest_vertex < 1e9f);

    // 補助の出力: 足のボーンの原点のワールドの高さ（頂点ではなくボーンの原点。参考値）。
    float lowest_bone_origin = 1e9f;
    for (const char* name : {"leftFoot", "rightFoot", "leftToes", "rightToes"})
    {
        if (f.provider.rest.Find(name) != nullptr)
        {
            lowest_bone_origin = std::min(lowest_bone_origin, f.Bone(name).Read<LocalToWorld>().matrix._42);
        }
    }
    MESSAGE("auxiliary: lowest foot bone origin height at t=0.5: " << lowest_bone_origin);
    CHECK(lowest_bone_origin < 1e9f);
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
