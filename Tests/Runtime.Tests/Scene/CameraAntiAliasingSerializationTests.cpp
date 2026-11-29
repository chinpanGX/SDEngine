#include <cstdint>
#include <format>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ComponentYaml.h"
#include "Common/TestGuid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

// FR-RND-10: Camera の Anti-aliasing（m_Antialiasing）を YAML に書き、読み戻せることを確かめる。

using SDEngine::Asset::ReadComponentYaml;
using SDEngine::Asset::WriteComponentYaml;
using SDEngine::Scene::CameraAntialiasing;
using SDEngine::Tests::TestGuid;

namespace
{
    const SDEngine::ComponentTypeInfo& CameraInfo()
    {
        const auto info = SDEngine::TypeRegistry::Get().FindComponent("Camera");
        REQUIRE(info.has_value());
        return info->get();
    }

    const SDEngine::Scene::ComponentOps& CameraOps()
    {
        const auto ops = SDEngine::Scene::ComponentRegistry::Get().Find("Camera");
        REQUIRE(ops.has_value());
        return ops->get();
    }
}

TEST_CASE("camera anti-aliasing defaults to TAA in YAML and round-trips None, FXAA and TAA")
{
    const auto& ops = CameraOps();
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    entity->Add(SDEngine::Scene::Camera{});

    const auto default_yaml = WriteComponentYaml(CameraInfo(), ops.ToJson(*entity));
    REQUIRE(default_yaml.has_value());
    CHECK(default_yaml->contains("m_Antialiasing: 1\n"));

    const CameraAntialiasing modes[] = {CameraAntialiasing::None, CameraAntialiasing::FastApproximateAntiAliasing,
                                        CameraAntialiasing::TemporalAntiAliasing};
    for (const CameraAntialiasing mode : modes)
    {
        const int32_t value = static_cast<int32_t>(mode);
        CAPTURE(value);
        const auto read = ReadComponentYaml(CameraInfo(), std::format("m_Antialiasing: {}\n", value));
        REQUIRE(read.has_value());
        REQUIRE(ops.SetFromJson(*entity, *read).has_value());
        CHECK(entity->Get<SDEngine::Scene::Camera>().antialiasing == mode);

        const auto written = WriteComponentYaml(CameraInfo(), ops.ToJson(*entity));
        REQUIRE(written.has_value());
        CHECK(written->contains(std::format("m_Antialiasing: {}\n", value)));
    }
}
