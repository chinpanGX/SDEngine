#include <array>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ParticleMaterialDesc.h"
#include "Asset/ParticleMaterialLoader.h"
#include "Common/TestData.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::Asset;
    using SDEngine::Tests::TestDataPath;

    constexpr std::array<std::string_view, 4> BLEND_NAMES = {"alpha", "premultiply", "additive", "multiply"};
    constexpr std::array<const char*, 3> LIT_FLOATS = {"_Metallic", "_Smoothness", "_BumpScale"};

    Float3 ReadLitFloats(const ParticleMaterialDesc& desc)
    {
        return {desc.metallic, desc.smoothness, desc.bump_scale};
    }

    ParticleMaterialDesc Load(std::string_view floats)
    {
        const auto loaded = LoadParticleMaterial(
            std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!21 &2100000\nMaterial:\n"
                        "  m_Shader: {{fileID: 4800000, guid: b7839dad95683814aa64166edc107ae2, type: 3}}\n"
                        "  m_SavedProperties:\n    m_Floats: [{}]\n",
                        floats));
        REQUIRE(loaded.has_value());
        return *loaded;
    }

    bool PatchFloat(ParticleMaterialDesc& desc, const char* name, float value)
    {
        return ApplyParticleMaterialPatch(desc, std::string("m_SavedProperties.m_Floats.") + name, value);
    }
}

TEST_CASE("ParticleLitMaterial: read and patch")
{
    for (size_t blend = 0; blend < BLEND_NAMES.size(); ++blend)
    {
        CAPTURE(blend);
        const auto desc =
            LoadParticleMaterialFile(TestDataPath(std::format("Particles/lit_{}.mat", BLEND_NAMES[blend])));
        REQUIRE(desc.has_value());
        CHECK(desc->shading == ParticleShading::Lit);
        CHECK(desc->blend_mode == static_cast<ParticleBlendMode>(blend));
        CHECK(ReadLitFloats(*desc) == Float3{0.25f, 0.75f, 1.5f});
        CHECK(desc->base_color == Float4{0.5f, 0.25f, 1.0f, 0.5f});
        CHECK(desc->emission_color == Float4{4.0f, 2.0f, 0.5f, 1.0f});
        CHECK(desc->soft_particles_enabled);
        CHECK(desc->soft_near_fade == 0.5f);
        CHECK(desc->soft_far_fade == 2.0f);
        const bool has_textures = blend != 3;
        CHECK(desc->base_map.guid == (has_textures ? *Guid::Parse("7f1a0000000000000000000000000001") : Guid{}));
        CHECK(desc->normal_map.guid == (has_textures ? *Guid::Parse("7f1a0000000000000000000000000002") : Guid{}));
    }

    const ParticleMaterialDesc defaults = Load("");
    CHECK(defaults.shading == ParticleShading::Lit);
    CHECK(ReadLitFloats(defaults) == Float3{0.0f, 0.5f, 1.0f});
    CHECK(defaults.normal_map == AssetRef{});
    CHECK(ReadLitFloats(Load("_Metallic: -1, _Smoothness: -1")) == Float3{0.0f, 0.0f, 1.0f});
    CHECK(ReadLitFloats(Load("_Metallic: 2, _Smoothness: 2")) == Float3{1.0f, 1.0f, 1.0f});

    ParticleMaterialDesc lit = Load("");
    CHECK(PatchFloat(lit, "_Metallic", 0.25f));
    CHECK(PatchFloat(lit, "_Smoothness", 0.75f));
    CHECK(PatchFloat(lit, "_BumpScale", 1.5f));
    CHECK(ReadLitFloats(lit) == Float3{0.25f, 0.75f, 1.5f});
    for (const char* name : LIT_FLOATS)
    {
        CHECK(PatchFloat(lit, name, std::numeric_limits<float>::quiet_NaN()));
    }
    CHECK(ReadLitFloats(lit) == Float3{0.0f, 0.5f, 1.0f});
    const nlohmann::json texture = {{"guid", "7f1a0000000000000000000000000002"}, {"fileID", 2800000}};
    CHECK(ApplyParticleMaterialPatch(lit, "m_SavedProperties.m_TexEnvs._BumpMap", texture));
    CHECK(lit.normal_map.guid == *Guid::Parse("7f1a0000000000000000000000000002"));
    CHECK(lit.base_map == AssetRef{});

    const auto loaded = LoadParticleMaterialFile(TestDataPath("Particles/unlit_alpha.mat"));
    REQUIRE(loaded.has_value());
    ParticleMaterialDesc unlit = *loaded;
    CHECK(unlit.shading == ParticleShading::Unlit);
    for (const char* name : LIT_FLOATS)
    {
        CHECK_FALSE(PatchFloat(unlit, name, 0.25f));
    }
    CHECK_FALSE(ApplyParticleMaterialPatch(unlit, "m_SavedProperties.m_TexEnvs._BumpMap", texture));
    CHECK(ReadLitFloats(unlit) == Float3{0.0f, 0.5f, 1.0f});
    CHECK(unlit.normal_map == AssetRef{});
}
