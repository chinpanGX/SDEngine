#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ModelData.h"
#include "Asset/Vrm/VrmImporter.h"
#include "Asset/VrmTestHelpers.h"
#include "Common/TestData.h"
#include "Core/Log.h"

namespace
{
    using SDEngine::Float2;
    using SDEngine::Float3;
    using SDEngine::Float4;
    using SDEngine::Asset::AlphaMode;
    using SDEngine::Asset::OutlineWidthMode;
    using SDEngine::Tests::AssetsPath;
    using SDEngine::Tests::BuildGlb;
    using SDEngine::Tests::BuildMinimalVrm;

    constexpr const char* SAMPLE_VRM = "Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm";

    // 読んでいるあいだに書かれたログを集める。
    class LogCapture
    {
      public:
        LogCapture()
            : handle(SDEngine::AddLogSink(
                  [this](const SDEngine::LogEntry& entry) { this->messages.push_back(entry.message); }))
        {
        }
        LogCapture(const LogCapture&) = delete;
        LogCapture& operator=(const LogCapture&) = delete;
        ~LogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        [[nodiscard]] bool Contains(std::string_view text) const
        {
            return std::ranges::any_of(
                this->messages, [&](const std::string& message) { return message.find(text) != std::string::npos; });
        }

      private:
        SDEngine::LogSinkHandle handle;
        std::vector<std::string> messages;
    };
}

TEST_CASE("every MToon field of the bundled model matches the values read directly from its JSON")
{
    const std::string path = AssetsPath(SAMPLE_VRM);
    const auto vrm = SDEngine::Asset::ImportVrm(path);
    REQUIRE(vrm.has_value());
    const nlohmann::json json = SDEngine::Tests::ReadGlbJsonChunk(path);
    REQUIRE(vrm->materials.size() == json["materials"].size());
    CHECK(vrm->materials.size() == 13);
    CHECK(vrm->model.materials.size() == vrm->materials.size());
    for (uint32_t index = 0; index < vrm->materials.size(); ++index)
    {
        SDEngine::Tests::CheckMToonEqualsJson(vrm->materials[index], json, index);
    }
    CHECK(vrm->spec_version == json["extensions"]["VRMC_vrm"]["specVersion"].get<std::string>());
    const auto& human_bones = json["extensions"]["VRMC_vrm"]["humanoid"]["humanBones"];
    REQUIRE(vrm->humanoid_bones.size() == human_bones.size());
    for (const auto& bone : vrm->humanoid_bones)
    {
        REQUIRE(human_bones.contains(bone.name));
        CHECK(bone.node == human_bones[bone.name]["node"].get<uint32_t>());
    }
    CHECK(vrm->model.nodes.size() == json["nodes"].size());
}

TEST_CASE("fields missing from VRMC_materials_mtoon take the defaults of the VRM specification table")
{
    const auto bytes = BuildMinimalVrm(R"({"specVersion":"1.0"})");
    const auto vrm = SDEngine::Asset::ImportVrmFromMemory(bytes);
    REQUIRE(vrm.has_value());
    REQUIRE(vrm->materials.size() == 1);
    const auto& material = vrm->materials.at(0);

    CHECK(material.alpha_mode == AlphaMode::Opaque);
    CHECK(material.alpha_cutoff == 0.5f);
    CHECK(material.double_sided == false);
    CHECK(material.transparent_with_z_write == false);
    CHECK(material.render_queue_offset_number == 0);
    CHECK(material.base_color_factor == Float4{1, 1, 1, 1});
    CHECK(material.shade_color_factor == Float3{0.0f, 0.0f, 0.0f});
    CHECK(material.shading_shift_factor == 0.0f);
    CHECK(material.shading_toony_factor == 0.9f);
    CHECK(material.gi_equalization_factor == 0.9f);
    CHECK(material.emissive_factor == Float3{0, 0, 0});
    CHECK(material.matcap_factor == Float3{1.0f, 1.0f, 1.0f});
    CHECK(material.parametric_rim_color_factor == Float3{0, 0, 0});
    CHECK(material.parametric_rim_fresnel_power_factor == 5.0f);
    CHECK(material.parametric_rim_lift_factor == 0.0f);
    CHECK(material.rim_lighting_mix_factor == 1.0f);
    CHECK(material.outline_width_mode == OutlineWidthMode::None);
    CHECK(material.outline_width_factor == 0.0f);
    CHECK(material.outline_color_factor == Float3{0, 0, 0});
    CHECK(material.outline_lighting_mix_factor == 1.0f);
    CHECK(material.uv_animation_scroll_x_speed_factor == 0.0f);
    CHECK(material.uv_animation_scroll_y_speed_factor == 0.0f);
    CHECK(material.uv_animation_rotation_speed_factor == 0.0f);

    const std::vector<const SDEngine::Asset::MToonTextureRef*> textures = {
        &material.base_color_texture,        &material.shade_multiply_texture,
        &material.shading_shift_texture,     &material.normal_texture,
        &material.emissive_texture,          &material.matcap_texture,
        &material.rim_multiply_texture,      &material.outline_width_multiply_texture,
        &material.uv_animation_mask_texture,
    };
    for (const auto* texture : textures)
    {
        CHECK(!texture->IsSet());
    }
}

TEST_CASE("KHR_texture_transform on an MToon texture is read into the material")
{
    LogCapture log;
    const auto bytes = BuildMinimalVrm(
        R"({"specVersion":"1.0","shadeMultiplyTexture":{"index":0,"extensions":{"KHR_texture_transform":)"
        R"({"offset":[0.25,0.5],"scale":[2,2],"rotation":0.5,"texCoord":1}}}})");
    const auto vrm = SDEngine::Asset::ImportVrmFromMemory(bytes);
    REQUIRE(vrm.has_value());
    const auto& texture = vrm->materials.at(0).shade_multiply_texture;
    CHECK(texture.IsSet());
    CHECK(texture.texture == 0);
    CHECK(texture.has_transform);
    CHECK(texture.transform_offset == Float2{0.25f, 0.5f});
    CHECK(texture.transform_scale == Float2{2.0f, 2.0f});
    CHECK(texture.transform_rotation == 0.5f);
    CHECK(texture.transform_tex_coord == 1);
    CHECK(log.Contains("Minimal"));
    CHECK(log.Contains("shadeMultiplyTexture"));
    CHECK(log.Contains("KHR_texture_transform"));
}

TEST_CASE("a VRM 0.x file is rejected with a reason")
{
    const auto bytes =
        BuildGlb(R"({"asset":{"version":"2.0"},"extensionsUsed":["VRM"],"extensions":{"VRM":{"specVersion":"0.0"}}})");
    const auto vrm = SDEngine::Asset::ImportVrmFromMemory(bytes);
    REQUIRE(!vrm.has_value());
    CHECK(vrm.error().reason.find("VRM 0.x") != std::string::npos);
    CHECK(FAILED(vrm.error().code));
}

TEST_CASE("a glTF without any VRM extension and a malformed MToon field are rejected")
{
    SUBCASE("no VRMC_vrm")
    {
        const auto vrm = SDEngine::Asset::ImportVrmFromMemory(BuildGlb(R"({"asset":{"version":"2.0"}})"));
        REQUIRE(!vrm.has_value());
        CHECK(vrm.error().reason.find("VRMC_vrm") != std::string::npos);
    }
    SUBCASE("a texture index outside textures")
    {
        const auto vrm = SDEngine::Asset::ImportVrmFromMemory(
            BuildMinimalVrm(R"({"specVersion":"1.0","matcapTexture":{"index":7}})"));
        REQUIRE(!vrm.has_value());
        CHECK(vrm.error().reason.find("matcapTexture") != std::string::npos);
    }
    SUBCASE("a number of the wrong type")
    {
        const auto vrm = SDEngine::Asset::ImportVrmFromMemory(
            BuildMinimalVrm(R"({"specVersion":"1.0","shadingToonyFactor":"high"})"));
        REQUIRE(!vrm.has_value());
        CHECK(vrm.error().reason.find("shadingToonyFactor") != std::string::npos);
    }
    SUBCASE("a file that does not exist")
    {
        const auto vrm = SDEngine::Asset::ImportVrm(AssetsPath("Characters/NoSuchModel.vrm"));
        REQUIRE(!vrm.has_value());
        CHECK(FAILED(vrm.error().code));
    }
}

TEST_CASE("node hierarchy and sub-assets of the VRM include MToon materials")
{
    const std::string path = AssetsPath(SAMPLE_VRM);
    const auto vrm = SDEngine::Asset::ImportVrm(path);
    REQUIRE(vrm.has_value());
    const nlohmann::json json = SDEngine::Tests::ReadGlbJsonChunk(path);

    uint32_t material_count = 0;
    for (const auto& sub_asset : SDEngine::Asset::ListSubAssets(vrm->model))
    {
        if (sub_asset.kind == SDEngine::Asset::SubAssetKind::Material)
        {
            ++material_count;
        }
    }
    CHECK(material_count == 13);

    std::vector<uint32_t> roots;
    for (const auto& entry : SDEngine::Asset::GetNodeHierarchy(vrm->model))
    {
        if (entry.parent < 0)
        {
            roots.push_back(entry.index);
        }
    }
    const uint32_t scene = json.value("scene", 0u);
    std::vector<uint32_t> expected = json["scenes"][scene]["nodes"].get<std::vector<uint32_t>>();
    std::ranges::sort(roots);
    std::ranges::sort(expected);
    CHECK(roots == expected);
}

TEST_CASE("the glTF part of the VRM is read into meshes with a non-empty bounding box")
{
    const auto vrm = SDEngine::Asset::ImportVrm(AssetsPath(SAMPLE_VRM));
    REQUIRE(vrm.has_value());
    CHECK(vrm->model.CountMeshes() > 0);
    CHECK(vrm->model.CountTriangles() > 0);
    CHECK(!vrm->model.ComputeBounds().IsEmpty());
}
