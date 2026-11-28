#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Guid.h"
#include "Core/Hash64.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/TestComponents.h"
#include "Scene/Transform.h"

using SDEngine::Guid;
using SDEngine::Scene::ComponentFileId;
using SDEngine::Scene::EntityFileId;
using SDEngine::Scene::EntityInfo;
using SDEngine::Scene::LoadSceneYaml;
using SDEngine::Scene::Scene;
using SDEngine::Scene::Transform;
using SDEngine::Scene::WriteSceneYaml;

namespace
{
    // C# の SampleScenes と同じ GUID（Tests/Editor.Tests/Data/SampleScenes.cs）。
    Guid Root()
    {
        return *Guid::Parse("0123456789abcdef0123456789abcdef");
    }

    Guid Child()
    {
        return *Guid::Parse("11111111111111112222222222222222");
    }

    Guid Grandchild()
    {
        return *Guid::Parse("aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb");
    }

    std::string ReadScene(const char* name)
    {
        const std::string text =
            SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Scenes" / name);
        REQUIRE_FALSE(text.empty());
        return text;
    }

    void Replace(std::string& text, const std::string& from, const std::string& to)
    {
        const auto position = text.find(from);
        REQUIRE(position != std::string::npos);
        text.replace(position, from.size(), to);
    }
}

// 受け入れ条件 1 の後半: C# のエディタが書いたファイルを、ランタイムが読んで同じワールドになる
TEST_CASE("the scene file written by the editor builds the same world in the runtime")
{
    const std::string text = ReadScene("ecs06_three_levels.scene");
    Scene scene;
    const auto loaded = LoadSceneYaml(scene, text);
    INFO((loaded.has_value() ? std::string() : loaded.error().message));
    REQUIRE(loaded.has_value());

    CHECK(scene.GetEntityCount() == 3);
    REQUIRE(scene.GetRootGuids().size() == 1);
    CHECK(scene.GetRootGuids()[0] == Root());
    const auto root = scene.FindEntity(Root());
    const auto child = scene.FindEntity(Child());
    const auto grandchild = scene.FindEntity(Grandchild());
    REQUIRE((root && child && grandchild));
    CHECK_FALSE(root->Has<SDEngine::Scene::Parent>());
    CHECK(child->Get<SDEngine::Scene::Parent>().parent == Root());
    CHECK(grandchild->Get<SDEngine::Scene::Parent>().parent == Child());
    REQUIRE(root->Get<SDEngine::Scene::Children>().children.size() == 1);

    CHECK(root->Get<EntityInfo>().name == "Root");
    CHECK(root->Get<EntityInfo>().static_editor_flags);
    CHECK_FALSE(grandchild->Get<EntityInfo>().is_active);
    CHECK(grandchild->Get<EntityInfo>().layer == 5);
    CHECK(grandchild->Get<EntityInfo>().tag_string == "Player");
    CHECK(child->Get<Transform>().local_position.y == 0.0f);
    CHECK(child->Get<Transform>().local_position.z == -1.25f);
    CHECK(child->Get<Transform>().local_scale.x == 2.0f);
    CHECK(child->Get<TestLamp>().intensity == 2.5f);
    CHECK(child->Get<TestLamp>().spot_angle == 45.0f);
    CHECK_FALSE(root->Has<TestLamp>());

    // 「同じワールド」は、ワールドを書き直した YAML
    // が元のファイルと同じこと（エンティティ、親、兄弟の順、全フィールドの値）で比べる
    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

TEST_CASE("a scene document with an old serializedVersion is an error in the runtime")
{
    std::string text = ReadScene("ecs06_three_levels.scene");
    Replace(text, "Transform:\n  serializedVersion: 1", "Transform:\n  serializedVersion: 0");

    Scene scene;
    const auto loaded = LoadSceneYaml(scene, text);

    REQUIRE_FALSE(loaded.has_value());
    CHECK(loaded.error().line > 0);
    CHECK_FALSE(loaded.error().entity.empty());
    CHECK(loaded.error().message.find("serializedVersion") != std::string::npos);
}

// FR-EDT-09 受け入れ条件 6: ランタイムは古い版を移行せず、どの種類のドキュメント（GameObject、Transform、114
// のコンポーネント）でも エラーにする。移行はエディタだけが行う（X-05）。
TEST_CASE(
    "an old serializedVersion is an error for every kind of document, and the editor's migration sample is rejected")
{
    SUBCASE("GameObject")
    {
        std::string text = ReadScene("ecs06_three_levels.scene");
        Replace(text, "GameObject:\n  serializedVersion: 1", "GameObject:\n  serializedVersion: 0");
        Scene scene;
        const auto loaded = LoadSceneYaml(scene, text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error().message.find("serializedVersion") != std::string::npos);
    }
    SUBCASE("a MonoBehaviour component")
    {
        std::string text = ReadScene("ecs06_three_levels.scene");
        Replace(text, "MonoBehaviour:\n  serializedVersion: 1", "MonoBehaviour:\n  serializedVersion: 0");
        Scene scene;
        const auto loaded = LoadSceneYaml(scene, text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error().message.find("serializedVersion") != std::string::npos);
    }
    SUBCASE("the sample the editor's SceneMigratorTests migrates")
    {
        const std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() /
                                                               "Tests/Data/Scene/Migration/lamp_v0.scene");
        REQUIRE_FALSE(text.empty());
        Scene scene;
        const auto loaded = LoadSceneYaml(scene, text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error().message.find("serializedVersion") != std::string::npos);
    }
}

TEST_CASE("file ids are the low 64 bits of the GUID and the hash of the GUID bytes and the type name")
{
    CHECK(EntityFileId(Root()) == 0x0123456789abcdefLL);
    CHECK(EntityFileId(Grandchild()) == static_cast<int64_t>(0xbbbbbbbbbbbbbbbbULL));

    std::vector<std::byte> bytes;
    for (const uint8_t byte : Root().GetBytes())
    {
        bytes.push_back(static_cast<std::byte>(byte));
    }
    for (const char character : std::string("Transform"))
    {
        bytes.push_back(static_cast<std::byte>(character));
    }
    CHECK(ComponentFileId(Root(), "Transform") == static_cast<int64_t>(SDEngine::Hash64(bytes)));
    CHECK(ComponentFileId(Root(), "Transform") != ComponentFileId(Child(), "Transform"));
    CHECK(ComponentFileId(Root(), "Transform") != ComponentFileId(Root(), "TestLamp"));
}

TEST_CASE("sibling order, entity references and components survive a write and a read")
{
    Scene scene;
    const Guid first = *Guid::Parse("00000000000000000000000000000001");
    const Guid second = *Guid::Parse("00000000000000000000000000000002");
    const Guid third = *Guid::Parse("00000000000000000000000000000003");
    const Guid fourth = *Guid::Parse("00000000000000000000000000000004");
    for (const Guid& guid : {first, second, third, fourth})
    {
        const auto entity = scene.CreateEntity(guid);
        REQUIRE(entity.has_value());
        entity->Add(EntityInfo{.name = guid.ToString().substr(31)});
        entity->Add(Transform{});
    }
    // 兄弟の順は third、second（作った順と逆）にする。
    REQUIRE(scene.SetParent(*scene.FindEntity(second), *scene.FindEntity(first), 0).has_value());
    REQUIRE(scene.SetParent(*scene.FindEntity(third), *scene.FindEntity(first), 0).has_value());
    scene.MoveToRoot(*scene.FindEntity(fourth), 0);
    TestPose pose;
    pose.label = "a \"quoted\" label";
    pose.target.guid = second;
    scene.FindEntity(third)->Add(pose);

    const auto text = WriteSceneYaml(scene);
    REQUIRE(text.has_value());

    Scene loaded;
    const auto result = LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    CHECK(loaded.GetRootGuids().size() == 2);
    CHECK(loaded.GetRootGuids()[0] == fourth);
    CHECK(loaded.GetRootGuids()[1] == first);
    const auto& siblings = loaded.FindEntity(first)->Get<SDEngine::Scene::Children>().children;
    REQUIRE(siblings.size() == 2);
    CHECK(siblings[0] == third);
    CHECK(siblings[1] == second);
    const TestPose& loaded_pose = loaded.FindEntity(third)->Get<TestPose>();
    CHECK(loaded_pose.label == "a \"quoted\" label");
    CHECK(loaded_pose.target.guid == second);
    CHECK(*WriteSceneYaml(loaded) == *text);
}

TEST_CASE("documents the runtime does not know are skipped, and broken files are errors with a line")
{
    const std::string text = ReadScene("ecs06_three_levels.scene");

    // MeshRenderer は FR-INS-05 で型情報に入ったので、知らない型の見本には、まだ無い MeshCollider（クラス ID 64）を使う
    SUBCASE("a MeshCollider document and RenderSettings are skipped")
    {
        const std::string extra = "--- !u!64 &99\nMeshCollider:\n  serializedVersion: 2\n  m_GameObject: {fileID: " +
                                  std::to_string(EntityFileId(Root())) + "}\n  m_Convex: 1\n" +
                                  "--- !u!104 &2\nRenderSettings:\n  serializedVersion: 1\n";
        Scene scene;
        CHECK(LoadSceneYaml(scene, text + extra).has_value());
        CHECK(scene.GetEntityCount() == 3);
    }

    SUBCASE("a component that points to no GameObject")
    {
        Scene scene;
        const auto loaded = LoadSceneYaml(
            scene, text + "--- !u!64 &99\nMeshCollider:\n  serializedVersion: 2\n  m_GameObject: {fileID: 12345}\n");
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error().line > 0);
    }

    SUBCASE("m_Father that does not match m_Children")
    {
        std::string broken = text;
        Replace(broken, "m_Father: {fileID: 0}", "m_Father: {fileID: 777}");
        Scene scene;
        CHECK_FALSE(LoadSceneYaml(scene, broken).has_value());
    }

    SUBCASE("a bad GUID, a bad separator and a bad value")
    {
        std::string bad_guid = text;
        Replace(bad_guid, "m_EntityGuid: 0123456789abcdef0123456789abcdef", "m_EntityGuid: nope");
        Scene scene_a;
        CHECK_FALSE(LoadSceneYaml(scene_a, bad_guid).has_value());

        Scene scene_b;
        CHECK_FALSE(LoadSceneYaml(scene_b, "--- !u!1\nGameObject:\n  serializedVersion: 1\n").has_value());

        std::string bad_value = text;
        Replace(bad_value, "m_Layer: 5", "m_Layer: five");
        Scene scene_c;
        const auto loaded = LoadSceneYaml(scene_c, bad_value);
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error().line > 0);
    }
}

// C# の SceneYaml.Write と同じ並び（Transform の次に、ほかは型名の順）で書く
TEST_CASE("components other than Transform are written in type name order, the same as the editor")
{
    // ファイルは、型名の逆順（TestLamp、TestFragile）で持つエンティティを、C# が書いたもの
    const std::string text = ReadScene("ecs06_component_order.scene");
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());

    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
    CHECK(written->find("m_TypeName: \"TestFragile\"") < written->find("m_TypeName: \"TestLamp\""));
}

// D-EDT-39: Camera の Background Type と Background Color を、シーンに保存して読み込める。
TEST_CASE("the camera background type and color are loaded and written back")
{
    std::string text = ReadScene("inspector_basic.scene");
    Replace(text, "m_BackgroundType: 0", "m_BackgroundType: 1");
    Replace(text, "m_BackgroundColor: {r: 0.051269457, g: 0.2158605, b: 0.52099556, a: 1}",
            "m_BackgroundColor: {r: 0.25, g: 0.5, b: 0.75, a: 1}");
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());
    const auto camera = scene.FindEntity(*Guid::Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a102"));
    REQUIRE(camera.has_value());
    CHECK(camera->Get<SDEngine::Scene::Camera>().background_type == SDEngine::Scene::CameraBackgroundType::SolidColor);
    CHECK(camera->Get<SDEngine::Scene::Camera>().background_color == SDEngine::Color{0.25f, 0.5f, 0.75f, 1.0f});

    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

// D-EDT-39: Background の 2 行が無い古いシーンは、既定値（Skybox と、sRGB の (64, 128, 191)）で読める。
TEST_CASE("a camera without the background lines is loaded with the default background")
{
    std::string text = ReadScene("inspector_basic.scene");
    Replace(text, "  m_BackgroundType: 0\n", "");
    Replace(text, "  m_BackgroundColor: {r: 0.051269457, g: 0.2158605, b: 0.52099556, a: 1}\n", "");
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());
    const auto camera = scene.FindEntity(*Guid::Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a102"));
    REQUIRE(camera.has_value());
    CHECK(camera->Get<SDEngine::Scene::Camera>().background_type == SDEngine::Scene::CameraBackgroundType::Skybox);
    CHECK(camera->Get<SDEngine::Scene::Camera>().background_color == SDEngine::Scene::Camera{}.background_color);
}

// FR-INS-05: UI テストが読むシーン。C#
// が書いたファイルを、ランタイムが読んで同じ形で書き戻せる（並びのフィールドを含む）
TEST_CASE("the editor's inspector_basic scene is loaded and written back byte for byte")
{
    const std::string text = ReadScene("inspector_basic.scene");
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());

    const auto light = scene.FindEntity(*Guid::Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a101"));
    const auto camera = scene.FindEntity(*Guid::Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a102"));
    const auto cube = scene.FindEntity(*Guid::Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103"));
    REQUIRE(light.has_value());
    REQUIRE(camera.has_value());
    REQUIRE(cube.has_value());
    CHECK(light->Get<SDEngine::Scene::Light>().type == SDEngine::Scene::LightType::Directional);
    CHECK(light->Get<SDEngine::Scene::Light>().shadow_type == SDEngine::Scene::ShadowType::SoftShadows);
    CHECK(light->Get<SDEngine::Scene::Light>().intensity == 100000.0f);
    CHECK(camera->Get<SDEngine::Scene::Camera>().field_of_view == 60.0f);
    CHECK(camera->Get<SDEngine::Scene::Camera>().volume_mask.bits == 0xFFFFFFFFu);
    CHECK(cube->Get<SDEngine::Scene::MeshFilter>().mesh == SDEngine::AssetRef{});
    CHECK(cube->Get<SDEngine::Scene::MeshRenderer>().materials.size() == 1);

    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

// FR-INS-05: Mesh Renderer の Materials を持つシーンも、読んで同じバイト列で書ける（鍵と同じ位置に "- " を置く）
TEST_CASE("a MeshRenderer with materials is written in the block sequence form the editor writes")
{
    std::string text = ReadScene("inspector_basic.scene");
    Replace(text, "  m_Materials:\n  - {fileID: 10303, guid: 5d3e0000000000000000000000000001, type: 2}\n",
            "  m_Materials:\n  - {fileID: 2100000, guid: 22222222222222222222222222222222, type: 2}\n"
            "  - {fileID: 2100000, guid: 33333333333333333333333333333333, type: 2}\n");

    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());
    const auto cube = scene.FindEntity(*Guid::Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103"));
    REQUIRE(cube.has_value());
    REQUIRE(cube->Get<SDEngine::Scene::MeshRenderer>().materials.size() == 2);

    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

// D-ENG-24、D-ENG-41: ファイルを読む関数の境目で、例外を Result に変える
TEST_CASE("an exception while building the world becomes a SceneLoadError")
{
    const std::string text = ReadScene("ecs06_three_levels.scene") +
                             "--- !u!114 &99\nMonoBehaviour:\n  serializedVersion: 1\n" +
                             "  m_GameObject: {fileID: " + std::to_string(EntityFileId(Root())) + "}\n" +
                             "  m_TypeName: \"TestFragile\"\n  m_Value: 1\n";

    Scene scene;
    TestThrowOnCopy::enabled = true;
    const auto loaded = LoadSceneYaml(scene, text);
    TestThrowOnCopy::enabled = false;

    REQUIRE_FALSE(loaded.has_value());
    CHECK(loaded.error().line == 0);
    CHECK(loaded.error().message.find("TestFragile のコピーで投げた例外") != std::string::npos);

    // スイッチを戻せば、同じファイルが読める
    Scene again;
    CHECK(LoadSceneYaml(again, text).has_value());
}

// FR-LGT-01: RenderSettings（クラス ID 104）を読み、同じ形で書く。C# のエディタが書いたファイルとバイトで一致する。
TEST_CASE("RenderSettings round trips through the runtime byte for byte")
{
    const std::string text = ReadScene("lighting_environment.scene");
    Scene scene;
    const auto loaded = LoadSceneYaml(scene, text);
    INFO((loaded.has_value() ? std::string() : loaded.error().message));
    REQUIRE(loaded.has_value());

    const auto& settings = scene.GetRenderSettings();
    CHECK(settings.sun_file_id == -6799976246779207407);
    CHECK(settings.ambient_intensity == 1.0f);
    CHECK(settings.reflection_intensity == 1.0f);

    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

TEST_CASE("RenderSettings keeps non-default values and an empty sun source")
{
    std::string text = ReadScene("lighting_environment.scene");
    Replace(text, "m_Sun: {fileID: -6799976246779207407}", "m_Sun: {fileID: 0}");
    Replace(text, "m_AmbientIntensity: 1", "m_AmbientIntensity: 2.5");
    Replace(text, "m_ReflectionIntensity: 1", "m_ReflectionIntensity: 0.25");
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());
    CHECK(scene.GetRenderSettings().sun_file_id == 0);
    CHECK(scene.GetRenderSettings().ambient_intensity == 2.5f);
    CHECK(scene.GetRenderSettings().reflection_intensity == 0.25f);
    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

TEST_CASE("a scene without a RenderSettings document gets the defaults and writes none")
{
    const std::string text = ReadScene("ecs06_three_levels.scene");
    Scene scene;
    REQUIRE(LoadSceneYaml(scene, text).has_value());
    CHECK(scene.GetRenderSettings() == SDEngine::Scene::RenderSettings{});
    const auto written = WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}
