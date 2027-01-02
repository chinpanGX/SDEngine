#include <limits>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ParticleMaterialDesc.h"
#include "Asset/ParticleMaterialLoader.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Asset::ApplyParticleMaterialPatch;
    using SDEngine::Asset::LoadParticleMaterialFile;
    using SDEngine::Asset::ParticleMaterialDesc;
    using SDEngine::Tests::TestDataPath;

    constexpr const char* ENABLED = "_SoftParticlesEnabled";
    constexpr const char* NEAR_FADE = "_SoftParticlesNearFadeDistance";
    constexpr const char* FAR_FADE = "_SoftParticlesFarFadeDistance";

    bool Patch(ParticleMaterialDesc& desc, const char* name, const nlohmann::json& value)
    {
        return ApplyParticleMaterialPatch(desc, std::string("m_SavedProperties.m_Floats.") + name, value);
    }

    void CheckSoft(const ParticleMaterialDesc& desc, bool enabled, float near_fade, float far_fade)
    {
        CHECK(desc.soft_particles_enabled == enabled);
        CHECK(desc.soft_near_fade == near_fade);
        CHECK(desc.soft_far_fade == far_fade);
    }
}

TEST_CASE("ParticleSoftMaterial: read and patch")
{
    const auto soft = LoadParticleMaterialFile(TestDataPath("Particles/soft_alpha.mat"));
    REQUIRE(soft.has_value());
    CheckSoft(*soft, true, 0.5f, 2.0f);
    const auto plain = LoadParticleMaterialFile(TestDataPath("Particles/unlit_alpha.mat"));
    REQUIRE(plain.has_value());
    CheckSoft(*plain, false, 0.0f, 1.0f);

    ParticleMaterialDesc desc;
    CHECK(Patch(desc, ENABLED, 1));
    CheckSoft(desc, true, 0.0f, 1.0f);
    CHECK(Patch(desc, NEAR_FADE, 0.5f));
    CheckSoft(desc, true, 0.5f, 1.0f);
    CHECK(Patch(desc, FAR_FADE, 2.0f));
    CheckSoft(desc, true, 0.5f, 2.0f);

    ParticleMaterialDesc invalid = desc;
    for (const char* name : {ENABLED, NEAR_FADE, FAR_FADE})
    {
        CHECK(Patch(invalid, name, std::numeric_limits<float>::quiet_NaN()));
    }
    CheckSoft(invalid, false, 0.0f, 1.0f);

    CHECK_FALSE(Patch(desc, "_SoftParticleFadeParams", 1));
    CHECK_FALSE(Patch(desc, NEAR_FADE, "x"));
    CheckSoft(desc, true, 0.5f, 2.0f);
}
