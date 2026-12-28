#include <array>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/ParticleMaterialDesc.h"
#include "Asset/ParticleMaterialLoader.h"
#include "Common/TestData.h"
#include "Core/Log.h"
#include "Core/Math.h"

namespace
{
    using SDEngine::Asset::ApplyParticleMaterialPatch;
    using SDEngine::Asset::LoadParticleMaterial;
    using SDEngine::Asset::ParticleBlendMode;
    using SDEngine::Asset::ParticleMaterialDesc;
    using SDEngine::Tests::TestDataPath;

    constexpr const char* PARTICLES_UNLIT_GUID = "0406db5a14f94604a8c57ccfbc9f3b46";
    constexpr const char* TEXTURE_GUID = "7f1a0000000000000000000000000001";

    // floats は、m_Floats の下に置く行（"    - _Blend: 2\n" の形）。
    std::string MakeYaml(const std::string& floats, const std::string& guid = PARTICLES_UNLIT_GUID,
                         const std::string& file_id = "4800000")
    {
        return "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!21 &2100000\nMaterial:\n  serializedVersion: 8\n"
               "  m_Name: test\n  m_Shader: {fileID: " +
               file_id + ", guid: " + guid +
               ", type: 3}\n  m_SavedProperties:\n    serializedVersion: 3\n    m_TexEnvs: []\n    m_Floats:\n" +
               floats + "    m_Colors: []\n";
    }

    uint32_t CountWarnings(const auto& action)
    {
        uint32_t count = 0;
        const SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([&count](const SDEngine::LogEntry& entry) {
            if (entry.level == SDEngine::LogLevel::Warning)
            {
                ++count;
            }
        });
        action();
        SDEngine::RemoveLogSink(handle);
        return count;
    }

    bool Same(const ParticleMaterialDesc& a, const ParticleMaterialDesc& b)
    {
        return a.blend_mode == b.blend_mode && a.base_color == b.base_color && a.base_map == b.base_map &&
               a.emission_color == b.emission_color;
    }
}

TEST_CASE("ParticleMaterialLoader: files written by C#")
{
    struct Sample
    {
        const char* file;
        ParticleBlendMode blend_mode;
        bool has_texture;
    };
    constexpr std::array<Sample, 4> SAMPLES = {{
        {"Particles/unlit_alpha.mat", ParticleBlendMode::Alpha, true},
        {"Particles/unlit_premultiply.mat", ParticleBlendMode::Premultiply, true},
        {"Particles/unlit_additive.mat", ParticleBlendMode::Additive, true},
        {"Particles/unlit_multiply.mat", ParticleBlendMode::Multiply, false},
    }};
    for (const Sample& sample : SAMPLES)
    {
        CAPTURE(sample.file);
        const auto desc = SDEngine::Asset::LoadParticleMaterialFile(TestDataPath(sample.file));
        REQUIRE(desc.has_value());
        CHECK(desc->blend_mode == sample.blend_mode);
        CHECK(desc->base_color == SDEngine::Float4{0.5f, 0.25f, 1.0f, 0.5f});
        CHECK(desc->emission_color == SDEngine::Float4{4.0f, 2.0f, 0.5f, 1.0f});
        if (sample.has_texture)
        {
            CHECK(desc->base_map.guid == *SDEngine::Guid::Parse(TEXTURE_GUID));
            CHECK(desc->base_map.file_id == 2800000);
        }
        else
        {
            CHECK(desc->base_map == SDEngine::AssetRef{});
        }
    }
}

TEST_CASE("ParticleMaterialLoader: blend values outside the table")
{
    struct Case
    {
        const char* floats;
        ParticleBlendMode expected;
    };
    constexpr std::array<Case, 7> CASES = {{
        {"    - _Surface: 1\n", ParticleBlendMode::Alpha},
        {"    - _Blend: -1\n", ParticleBlendMode::Alpha},
        {"    - _Blend: 4\n", ParticleBlendMode::Multiply},
        {"    - _Blend: 1.4\n", ParticleBlendMode::Premultiply},
        {"    - _Blend: 1.6\n", ParticleBlendMode::Additive},
        // ちょうど中間は偶数。
        {"    - _Blend: 2.5\n", ParticleBlendMode::Additive},
        {"    - _Blend: x\n", ParticleBlendMode::Alpha},
    }};
    for (const Case& item : CASES)
    {
        CAPTURE(item.floats);
        const auto desc = LoadParticleMaterial(MakeYaml(item.floats));
        REQUIRE(desc.has_value());
        CHECK(desc->blend_mode == item.expected);
    }
}

TEST_CASE("ParticleMaterialLoader: opaque surface")
{
    const uint32_t warnings = CountWarnings([] {
        const auto desc = LoadParticleMaterial(MakeYaml("    - _Surface: 0\n    - _Blend: 2\n"));
        REQUIRE(desc.has_value());
        CHECK(desc->blend_mode == ParticleBlendMode::Additive);
    });
    CHECK(warnings == 0);
}

TEST_CASE("ParticleMaterialLoader: patches")
{
    ParticleMaterialDesc desc;
    const ParticleMaterialDesc defaults;

    CHECK(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Floats._Blend", 2));
    CHECK(desc.blend_mode == ParticleBlendMode::Additive);
    CHECK(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Floats._Blend", 4));
    CHECK(desc.blend_mode == ParticleBlendMode::Multiply);
    CHECK(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Floats._Blend", 1.6));
    CHECK(desc.blend_mode == ParticleBlendMode::Additive);
    CHECK(desc.base_color == defaults.base_color);
    CHECK(desc.emission_color == defaults.emission_color);
    CHECK(desc.base_map == defaults.base_map);

    CHECK(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Colors._BaseColor",
                                     nlohmann::json::array({0.5, 0.25, 1, 0.5})));
    CHECK(desc.base_color == SDEngine::Float4{0.5f, 0.25f, 1.0f, 0.5f});
    CHECK(desc.emission_color == defaults.emission_color);

    CHECK(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Colors._EmissionColor",
                                     nlohmann::json::array({4, 2, 0.5, 1})));
    CHECK(desc.emission_color == SDEngine::Float4{4.0f, 2.0f, 0.5f, 1.0f});
    CHECK(desc.base_color == SDEngine::Float4{0.5f, 0.25f, 1.0f, 0.5f});
    CHECK(desc.base_map == defaults.base_map);

    CHECK(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_TexEnvs._BaseMap",
                                     nlohmann::json{{"guid", TEXTURE_GUID}, {"fileID", 2800000}}));
    CHECK(desc.base_map.guid == *SDEngine::Guid::Parse(TEXTURE_GUID));
    CHECK(desc.base_map.file_id == 2800000);
    CHECK(desc.blend_mode == ParticleBlendMode::Additive);

    SUBCASE("refused patches")
    {
        const ParticleMaterialDesc before = desc;
        CHECK_FALSE(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Floats._Blend", "x"));
        CHECK_FALSE(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Colors._BaseColor",
                                               nlohmann::json::array({1, 0, 0})));
        CHECK_FALSE(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Colors._EmissionColor", 1));
        CHECK_FALSE(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_TexEnvs._BaseMap",
                                               nlohmann::json{{"guid", "zz"}, {"fileID", 2800000}}));
        CHECK_FALSE(ApplyParticleMaterialPatch(desc, "m_SavedProperties.m_Floats._Unknown", 1));
        CHECK_FALSE(ApplyParticleMaterialPatch(desc, "m_Name", 1));
        CHECK(Same(desc, before));
    }
}

TEST_CASE("ParticleMaterialLoader: other shaders")
{
    CHECK_FALSE(SDEngine::Asset::LoadParticleMaterialFile(TestDataPath("Material/known_lit.mat")).has_value());
    CHECK_FALSE(LoadParticleMaterial(MakeYaml("", "00000000000000000000000000000abc")).has_value());
    CHECK_FALSE(LoadParticleMaterial(MakeYaml("", PARTICLES_UNLIT_GUID, "1")).has_value());
    CHECK(LoadParticleMaterial(MakeYaml("")).has_value());
}
