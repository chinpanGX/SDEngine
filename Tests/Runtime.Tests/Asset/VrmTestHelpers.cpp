#include "Asset/VrmTestHelpers.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <doctest/doctest.h>

#include "Core/Math.h"

namespace SDEngine::Tests
{
    namespace
    {
        using SDEngine::Asset::MToonTextureRef;

        constexpr uint32_t GLB_MAGIC = 0x46546C67;
        constexpr uint32_t GLB_JSON_CHUNK = 0x4E4F534A;

        void AppendUint32(std::vector<std::byte>& bytes, uint32_t value)
        {
            for (uint32_t shift = 0; shift < 32; shift += 8)
            {
                bytes.push_back(static_cast<std::byte>((value >> shift) & 0xFF));
            }
        }

        float Number(const nlohmann::json& object, const char* key, double fallback)
        {
            return static_cast<float>(object.value(key, fallback));
        }

        template <size_t N>
        std::array<float, N> Numbers(const nlohmann::json& object, const char* key,
                                     const std::array<float, N>& fallback)
        {
            std::array<float, N> values = fallback;
            if (object.contains(key))
            {
                for (size_t i = 0; i < N; ++i)
                {
                    values[i] = object[key][i].get<float>();
                }
            }
            return values;
        }

        void CheckFloat3(const SDEngine::Float3& actual, const std::array<float, 3>& expected, const char* name)
        {
            INFO(name);
            CHECK(actual == SDEngine::Float3{expected[0], expected[1], expected[2]});
        }

        // info が null のときは、テクスチャが付いていないこと。
        void CheckTexture(const MToonTextureRef& actual, const nlohmann::json* info, const nlohmann::json& root,
                          const char* name)
        {
            INFO(name);
            if (info == nullptr)
            {
                CHECK(!actual.IsSet());
                CHECK(!actual.has_transform);
                return;
            }
            const int32_t index = (*info)["index"].get<int32_t>();
            CHECK(actual.texture == root["textures"][static_cast<size_t>(index)]["source"].get<int32_t>());
            CHECK(actual.tex_coord == info->value("texCoord", 0u));
            CHECK(actual.scale == Number(*info, "scale", 1.0));
            const nlohmann::json* transform = nullptr;
            if (info->contains("extensions") && (*info)["extensions"].contains("KHR_texture_transform"))
            {
                transform = &(*info)["extensions"]["KHR_texture_transform"];
            }
            CHECK(actual.has_transform == (transform != nullptr));
            if (transform != nullptr)
            {
                const auto offset = Numbers<2>(*transform, "offset", {0, 0});
                const auto scale = Numbers<2>(*transform, "scale", {1, 1});
                CHECK(actual.transform_offset == SDEngine::Float2{offset[0], offset[1]});
                CHECK(actual.transform_scale == SDEngine::Float2{scale[0], scale[1]});
                CHECK(actual.transform_rotation == Number(*transform, "rotation", 0.0));
                CHECK(actual.transform_tex_coord == transform->value("texCoord", -1));
            }
        }

        const nlohmann::json* Find(const nlohmann::json& object, const char* key)
        {
            return object.contains(key) ? &object[key] : nullptr;
        }
    }

    nlohmann::json ReadGlbJsonChunk(const std::string& path)
    {
        std::ifstream stream(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
        std::array<char, 20> header{};
        stream.read(header.data(), static_cast<std::streamsize>(header.size()));
        REQUIRE(stream.good());
        uint32_t magic = 0;
        uint32_t length = 0;
        uint32_t type = 0;
        std::memcpy(&magic, header.data(), 4);
        std::memcpy(&length, header.data() + 12, 4);
        std::memcpy(&type, header.data() + 16, 4);
        REQUIRE(magic == GLB_MAGIC);
        REQUIRE(type == GLB_JSON_CHUNK);
        std::string text(length, '\0');
        stream.read(text.data(), static_cast<std::streamsize>(text.size()));
        REQUIRE(stream.good());
        return nlohmann::json::parse(text);
    }

    std::vector<std::byte> BuildGlb(std::string_view json_text)
    {
        std::string padded(json_text);
        while (padded.size() % 4 != 0)
        {
            padded.push_back(' ');
        }
        std::vector<std::byte> bytes;
        AppendUint32(bytes, GLB_MAGIC);
        AppendUint32(bytes, 2);
        AppendUint32(bytes, static_cast<uint32_t>(12 + 8 + padded.size()));
        AppendUint32(bytes, static_cast<uint32_t>(padded.size()));
        AppendUint32(bytes, GLB_JSON_CHUNK);
        for (const char character : padded)
        {
            bytes.push_back(static_cast<std::byte>(character));
        }
        return bytes;
    }

    std::vector<std::byte> BuildMinimalVrm(std::string_view mtoon_json)
    {
        std::string json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Hips"}],)"
            R"("extensionsUsed":["VRMC_vrm","VRMC_materials_mtoon"],)"
            R"("extensions":{"VRMC_vrm":{"specVersion":"1.0","humanoid":{"humanBones":{"hips":{"node":0}}}}},)"
            R"("images":[{"uri":"tex.png"}],"textures":[{"source":0}],)"
            R"("materials":[{"name":"Minimal","extensions":{"VRMC_materials_mtoon":)";
        json += mtoon_json;
        json += "}}]}";
        return BuildGlb(json);
    }

    void CheckMToonEqualsJson(const SDEngine::Asset::MToonMaterialDesc& desc, const nlohmann::json& root,
                              uint32_t material_index)
    {
        using SDEngine::Asset::AlphaMode;
        using SDEngine::Asset::OutlineWidthMode;

        const nlohmann::json& material = root["materials"][material_index];
        const nlohmann::json empty = nlohmann::json::object();
        const nlohmann::json& pbr =
            material.contains("pbrMetallicRoughness") ? material["pbrMetallicRoughness"] : empty;
        const nlohmann::json& mtoon = material["extensions"]["VRMC_materials_mtoon"];
        INFO("material " << material_index);

        CHECK(desc.name == material.value("name", std::string()));
        const std::string alpha_mode = material.value("alphaMode", std::string("OPAQUE"));
        CHECK(desc.alpha_mode == (alpha_mode == "MASK"    ? AlphaMode::Mask
                                  : alpha_mode == "BLEND" ? AlphaMode::Blend
                                                          : AlphaMode::Opaque));
        CHECK(desc.alpha_cutoff == Number(material, "alphaCutoff", 0.5));
        CHECK(desc.double_sided == material.value("doubleSided", false));
        CHECK(desc.transparent_with_z_write == mtoon.value("transparentWithZWrite", false));
        CHECK(desc.render_queue_offset_number == mtoon.value("renderQueueOffsetNumber", 0));

        const auto base_color = Numbers<4>(pbr, "baseColorFactor", {1, 1, 1, 1});
        CHECK(desc.base_color_factor == SDEngine::Float4{base_color[0], base_color[1], base_color[2], base_color[3]});
        CheckTexture(desc.base_color_texture, Find(pbr, "baseColorTexture"), root, "baseColorTexture");
        CheckFloat3(desc.shade_color_factor, Numbers<3>(mtoon, "shadeColorFactor", {0, 0, 0}), "shadeColorFactor");
        CheckTexture(desc.shade_multiply_texture, Find(mtoon, "shadeMultiplyTexture"), root, "shadeMultiplyTexture");
        CHECK(desc.shading_shift_factor == Number(mtoon, "shadingShiftFactor", 0.0));
        CheckTexture(desc.shading_shift_texture, Find(mtoon, "shadingShiftTexture"), root, "shadingShiftTexture");
        CHECK(desc.shading_toony_factor == Number(mtoon, "shadingToonyFactor", 0.9));
        CheckTexture(desc.normal_texture, Find(material, "normalTexture"), root, "normalTexture");
        CHECK(desc.gi_equalization_factor == Number(mtoon, "giEqualizationFactor", 0.9));
        CheckFloat3(desc.emissive_factor, Numbers<3>(material, "emissiveFactor", {0, 0, 0}), "emissiveFactor");
        CheckTexture(desc.emissive_texture, Find(material, "emissiveTexture"), root, "emissiveTexture");

        CheckFloat3(desc.matcap_factor, Numbers<3>(mtoon, "matcapFactor", {1, 1, 1}), "matcapFactor");
        CheckTexture(desc.matcap_texture, Find(mtoon, "matcapTexture"), root, "matcapTexture");
        CheckFloat3(desc.parametric_rim_color_factor, Numbers<3>(mtoon, "parametricRimColorFactor", {0, 0, 0}),
                    "parametricRimColorFactor");
        CHECK(desc.parametric_rim_fresnel_power_factor == Number(mtoon, "parametricRimFresnelPowerFactor", 5.0));
        CHECK(desc.parametric_rim_lift_factor == Number(mtoon, "parametricRimLiftFactor", 0.0));
        CheckTexture(desc.rim_multiply_texture, Find(mtoon, "rimMultiplyTexture"), root, "rimMultiplyTexture");
        CHECK(desc.rim_lighting_mix_factor == Number(mtoon, "rimLightingMixFactor", 1.0));

        const std::string outline_mode = mtoon.value("outlineWidthMode", std::string("none"));
        CHECK(desc.outline_width_mode == (outline_mode == "worldCoordinates"    ? OutlineWidthMode::WorldCoordinates
                                          : outline_mode == "screenCoordinates" ? OutlineWidthMode::ScreenCoordinates
                                                                                : OutlineWidthMode::None));
        CHECK(desc.outline_width_factor == Number(mtoon, "outlineWidthFactor", 0.0));
        CheckTexture(desc.outline_width_multiply_texture, Find(mtoon, "outlineWidthMultiplyTexture"), root,
                     "outlineWidthMultiplyTexture");
        CheckFloat3(desc.outline_color_factor, Numbers<3>(mtoon, "outlineColorFactor", {0, 0, 0}),
                    "outlineColorFactor");
        CHECK(desc.outline_lighting_mix_factor == Number(mtoon, "outlineLightingMixFactor", 1.0));

        CheckTexture(desc.uv_animation_mask_texture, Find(mtoon, "uvAnimationMaskTexture"), root,
                     "uvAnimationMaskTexture");
        CHECK(desc.uv_animation_scroll_x_speed_factor == Number(mtoon, "uvAnimationScrollXSpeedFactor", 0.0));
        CHECK(desc.uv_animation_scroll_y_speed_factor == Number(mtoon, "uvAnimationScrollYSpeedFactor", 0.0));
        CHECK(desc.uv_animation_rotation_speed_factor == Number(mtoon, "uvAnimationRotationSpeedFactor", 0.0));
    }
}
