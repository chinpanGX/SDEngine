#include <doctest/doctest.h>

#include "Asset/ModelData.h"
#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SkinBinding.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/SkinningPoseSystem.h"
#include "Scene/Vrm/VrmSkinBinder.h"
#include "Scene/VrmNodeReference.h"

using SDEngine::Tests::TestGuid;

namespace
{
    using namespace SDEngine::Scene;

    // 2 本のボーンとメッシュのエンティティ。逆バインド行列は単位行列。
    struct PoseFixture
    {
        Scene scene;
        Entity mesh;
        Entity bone_a;
        Entity bone_b;

        PoseFixture()
            : mesh(*scene.CreateEntity(TestGuid(3))), bone_a(*scene.CreateEntity(TestGuid(1))),
              bone_b(*scene.CreateEntity(TestGuid(2)))
        {
            bone_a.Add(LocalToWorld{});
            bone_b.Add(LocalToWorld{});
            mesh.Add(LocalToWorld{});
            SkinnedMeshRenderer renderer;
            renderer.bones = {{TestGuid(1)}, {TestGuid(2)}};
            mesh.Add(renderer);
            SkinBinding binding;
            binding.inverse_bind_matrices.assign(2, LocalToWorld{}.matrix);
            mesh.Add(binding);
        }
    };
}

TEST_CASE("UpdateSkinPose bumps pose_version only when a bone moves")
{
    PoseFixture f;
    CHECK(UpdateSkinPose(f.scene, f.mesh));
    CHECK(f.mesh.Read<SkinBinding>().pose_version == 1);
    // 何も変わらなければ、行列を作り直さない。
    CHECK_FALSE(UpdateSkinPose(f.scene, f.mesh));
    CHECK(f.mesh.Read<SkinBinding>().pose_version == 1);
    // ボーンを動かすと作り直す。
    f.bone_b.Get<LocalToWorld>().matrix._42 = 0.5f;
    CHECK(UpdateSkinPose(f.scene, f.mesh));
    const SkinBinding& binding = f.mesh.Read<SkinBinding>();
    CHECK(binding.pose_version == 2);
    CHECK(binding.bone_matrices[1]._42 == doctest::Approx(0.5f));
    CHECK(binding.bone_matrices[0]._42 == doctest::Approx(0.0f));
}

TEST_CASE("UpdateSkinPose divides out the mesh world matrix")
{
    PoseFixture f;
    f.mesh.Get<LocalToWorld>().matrix._41 = 2.0f;
    f.bone_a.Get<LocalToWorld>().matrix._41 = 2.0f;
    CHECK(UpdateSkinPose(f.scene, f.mesh));
    // ボーンがメッシュと同じだけ動いたなら、メッシュ空間では動いていない。
    CHECK(f.mesh.Read<SkinBinding>().bone_matrices[0]._41 == doctest::Approx(0.0f));
}

TEST_CASE("UpdateSkinPose returns false without SkinBinding")
{
    Scene scene;
    auto entity = *scene.CreateEntity(TestGuid(9));
    CHECK_FALSE(UpdateSkinPose(scene, entity));
}

TEST_CASE("BindVrmSkin binds the skin of the node and rejects a bone count mismatch")
{
    SDEngine::Asset::ModelData model;
    SDEngine::Asset::NodeData node;
    node.mesh = 0;
    node.skin = 0;
    model.nodes.push_back(node);
    SDEngine::Asset::SkinData skin;
    skin.joints = {0, 0};
    SDEngine::Matrix4x4 identity = {};
    for (int i = 0; i < 4; ++i)
    {
        identity.m[i][i] = 1.0f;
    }
    skin.inverse_bind_matrices = {identity, identity};
    model.skins.push_back(skin);

    Scene scene;
    auto ok = *scene.CreateEntity(TestGuid(1));
    SkinnedMeshRenderer renderer;
    renderer.bones = {{TestGuid(2)}, {TestGuid(3)}};
    ok.Add(renderer);
    CHECK(BindVrmSkin(ok, model, 0));
    REQUIRE(ok.Has<SkinBinding>());
    CHECK(ok.Read<SkinBinding>().inverse_bind_matrices.size() == 2);
    CHECK(ok.Read<SkinBinding>().inverse_bind_matrices[1]._22 == doctest::Approx(1.0f));
    // 2 回目は何もしないで true。
    CHECK(BindVrmSkin(ok, model, 0));

    auto bad = *scene.CreateEntity(TestGuid(4));
    SkinnedMeshRenderer short_renderer;
    short_renderer.bones = {{TestGuid(2)}};
    bad.Add(short_renderer);
    CHECK_FALSE(BindVrmSkin(bad, model, 0));
    CHECK_FALSE(bad.Has<SkinBinding>());
}

TEST_CASE("test_skinning_pose.scene loads with bones and a SkinnedMeshRenderer")
{
    using namespace SDEngine::Scene;
    const std::string text =
        SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Scenes/test_skinning_pose.scene");
    REQUIRE_FALSE(text.empty());
    Scene scene;
    const auto loaded = LoadSceneYaml(scene, text);
    INFO((loaded.has_value() ? std::string() : loaded.error().message));
    REQUIRE(loaded.has_value());
    size_t skinned = 0;
    scene.ForEach<SkinnedMeshRenderer>([&](Entity entity) {
        const auto& renderer = entity.Get<SkinnedMeshRenderer>();
        ++skinned;
        CHECK(renderer.bones.size() > 1);
    });
    CHECK(skinned >= 1);
}

TEST_CASE("BindVrmSkin on entities loaded from a scene file adds no entities and keeps the bone order")
{
    using namespace SDEngine::Scene;
    const std::string text =
        SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Scenes/test_skinning_pose.scene");
    REQUIRE_FALSE(text.empty());
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());
    const uint32_t count_before = scene.GetEntityCount();

    SDEngine::Matrix4x4 identity = {};
    for (int i = 0; i < 4; ++i)
    {
        identity.m[i][i] = 1.0f;
    }
    size_t bound = 0;
    scene.ForEach<SkinnedMeshRenderer>([&](Entity entity) {
        const size_t bone_count = entity.Get<SkinnedMeshRenderer>().bones.size();
        const auto bones_before = entity.Get<SkinnedMeshRenderer>().bones;
        SDEngine::Asset::ModelData model;
        SDEngine::Asset::NodeData node;
        node.mesh = 0;
        node.skin = 0;
        model.nodes.push_back(node);
        SDEngine::Asset::SkinData skin;
        skin.joints.assign(bone_count, 0);
        skin.inverse_bind_matrices.assign(bone_count, identity);
        model.skins.push_back(skin);
        CHECK(BindVrmSkin(entity, model, 0));
        REQUIRE(entity.Has<SkinBinding>());
        const auto& bones_after = entity.Get<SkinnedMeshRenderer>().bones;
        REQUIRE(bones_after.size() == bones_before.size());
        for (size_t i = 0; i < bones_before.size(); ++i)
        {
            CHECK(bones_after[i].guid == bones_before[i].guid);
        }
        // 結び直しはボーンの数の分だけ逆バインド行列を持つ。ボーンの並びは SkinnedMeshRenderer が持つまま。
        CHECK(entity.Read<SkinBinding>().inverse_bind_matrices.size() == bone_count);
        ++bound;
    });
    CHECK(bound >= 1);
    CHECK(scene.GetEntityCount() == count_before);
}
