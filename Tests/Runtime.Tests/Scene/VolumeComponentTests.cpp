#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestGuid.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Scene.h"
#include "Scene/Volume.h"

using SDEngine::Tests::TestGuid;

// 受け入れ条件（Volume コンポーネントの既定値。D-VOL-05、D-VOL-12）
TEST_CASE("Volume has the defaults of D-VOL-12 and a Global mode")
{
    const SDEngine::Scene::Volume volume;
    CHECK(volume.enabled);
    CHECK(volume.mode == SDEngine::Scene::VolumeMode::Global);
    CHECK(volume.size == SDEngine::Vector3{1.0f, 1.0f, 1.0f});
    CHECK(volume.center == SDEngine::Vector3{});
    CHECK(volume.radius == 0.5f);
    CHECK(volume.weight == 1.0f);
    CHECK(volume.priority == 0.0f);
    CHECK(volume.blend_distance == 0.0f);
    CHECK(volume.profile.empty());
}

TEST_CASE("Volume is a registered component with the fields of D-VOL-05, and Local-only fields are conditional")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("Volume");
    REQUIRE(info.has_value());
    CHECK(info->get().class_id == 114);
    for (const char* name :
         {"enabled", "mode", "shape", "blendDistance", "weight", "priority", "profile", "center", "size", "radius"})
    {
        CHECK_MESSAGE(info->get().FindField(name).has_value(), name);
    }
    CHECK(info->get().FindField("mode")->get().enum_name == "VolumeMode");
    CHECK_FALSE(info->get().FindField("mode")->get().visible_if.has_value());
    CHECK(info->get().FindField("blendDistance")->get().visible_if.has_value());
    CHECK(info->get().FindField("size")->get().default_value() == nlohmann::json::array({1.0, 1.0, 1.0}));
    CHECK(info->get().FindField("radius")->get().default_value() == 0.5);
    // コンポーネントなので components に出て、volumeOverrides には出ない。
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    bool in_components = false;
    for (const nlohmann::json& component : schema["components"])
    {
        in_components = in_components || component["type"] == "Volume";
    }
    CHECK(in_components);
    for (const nlohmann::json& override_info : schema["volumeOverrides"])
    {
        CHECK(override_info["type"] != "Volume");
    }
}

TEST_CASE("a Volume survives the JSON round trip of the component registry")
{
    SDEngine::Scene::Scene scene;
    auto entity = *scene.CreateEntity(TestGuid(1));
    const auto ops = SDEngine::Scene::ComponentRegistry::Get().Find("Volume");
    REQUIRE(ops.has_value());
    REQUIRE(ops->get()
                .AddFromJson(entity, nlohmann::json{{"mode", "Local"},
                                                    {"shape", "Sphere"},
                                                    {"blendDistance", 2.5},
                                                    {"priority", 3.0},
                                                    {"profile", "Assets/Sky.volumeprofile"},
                                                    {"radius", 4.0}})
                .has_value());
    const auto& volume = entity.Get<SDEngine::Scene::Volume>();
    CHECK(volume.mode == SDEngine::Scene::VolumeMode::Local);
    CHECK(volume.shape == SDEngine::Scene::VolumeShape::Sphere);
    CHECK(volume.blend_distance == 2.5f);
    CHECK(volume.profile == "Assets/Sky.volumeprofile");
    CHECK(volume.radius == 4.0f);
}

TEST_CASE("Camera has a Volume Mask that includes every Layer by default")
{
    const SDEngine::Scene::Camera camera;
    CHECK(camera.volume_mask.bits == 0xFFFFFFFFu);
}

TEST_CASE("Scene::ForEach visits the entities that have the component, in the order they were added")
{
    SDEngine::Scene::Scene scene;
    auto first = *scene.CreateEntity(TestGuid(1));
    auto skipped = *scene.CreateEntity(TestGuid(2));
    auto second = *scene.CreateEntity(TestGuid(3));
    first.Add(SDEngine::Scene::Volume{});
    second.Add(SDEngine::Scene::Volume{});
    (void)skipped;

    std::vector<SDEngine::Guid> visited;
    scene.ForEach<SDEngine::Scene::Volume>(
        [&visited](SDEngine::Scene::Entity entity) { visited.push_back(entity.GetGuid()); });
    REQUIRE(visited.size() == 2);
    CHECK(visited[0] == TestGuid(1));
    CHECK(visited[1] == TestGuid(3));
}
