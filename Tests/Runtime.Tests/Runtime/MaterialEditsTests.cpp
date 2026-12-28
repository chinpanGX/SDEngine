#include <fstream>
#include <sstream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestData.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "Runtime/App/MaterialEdits.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::App::PendingMaterialEdit;

    std::string ReadTestData(std::string_view relative)
    {
        std::ifstream file(Tests::TestDataPath(relative), std::ios::binary);
        REQUIRE(file.good());
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return buffer.str();
    }

    PendingMaterialEdit MakeSet(const Asset::AssetGuid& guid, std::string yaml)
    {
        return PendingMaterialEdit{.guid = guid, .yaml = std::move(yaml), .is_set = true};
    }

    PendingMaterialEdit MakePatch(const Asset::AssetGuid& guid, std::string path, nlohmann::json value)
    {
        return PendingMaterialEdit{.guid = guid, .path = std::move(path), .value = std::move(value)};
    }
}

TEST_CASE("MaterialEdits: patches and shader changes")
{
    Tests::ParticleMaterialFixture fixture;
    const AssetRef reference = Tests::MaterialFileRef(Tests::KNOWN_LIT_GUID);
    const Asset::AssetGuid guid(reference.guid);
    const std::string particle_yaml = ReadTestData("Particles/unlit_alpha.mat");
    const std::string lit_yaml = ReadTestData("Material/known_lit.mat");
    fixture.InFrame([&](MaterialCache& materials, ParticleMaterialCache& particles) {
        // 編集の前は、ファイルのとおり Lit。
        CHECK(materials.Find(reference) != nullptr);
        CHECK(particles.Find(reference) == nullptr);

        CHECK(App::ApplyMaterialEdit(materials, particles, MakeSet(guid, particle_yaml)));
        const ParticleMaterialGpu* particle = particles.Find(reference);
        REQUIRE(particle != nullptr);
        CHECK(particle->blend_mode == ParticleBlendMode::Alpha);
        CHECK(particle->base_color == Float4{0.5f, 0.25f, 1.0f, 0.5f});
        CHECK(materials.Find(reference) == nullptr);

        CHECK(App::ApplyMaterialEdit(materials, particles, MakePatch(guid, "m_SavedProperties.m_Floats._Blend", 2)));
        particle = particles.Find(reference);
        REQUIRE(particle != nullptr);
        CHECK(particle->blend_mode == ParticleBlendMode::Additive);
        CHECK(materials.Find(reference) == nullptr);

        // 読めない DocSet は、前のまま。
        CHECK_FALSE(App::ApplyMaterialEdit(materials, particles, MakeSet(guid, "x")));
        particle = particles.Find(reference);
        REQUIRE(particle != nullptr);
        CHECK(particle->blend_mode == ParticleBlendMode::Additive);
        CHECK(materials.Find(reference) == nullptr);

        CHECK(App::ApplyMaterialEdit(materials, particles, MakeSet(guid, lit_yaml)));
        const LitMaterialGpu* lit = materials.Find(reference);
        REQUIRE(lit != nullptr);
        CHECK(lit->metallic == doctest::Approx(1.0f));
        CHECK(particles.Find(reference) == nullptr);

        // Lit に戻ったあとの DocPatch は、Lit に届く。
        CHECK(App::ApplyMaterialEdit(materials, particles,
                                     MakePatch(guid, "m_SavedProperties.m_Floats._Metallic", 0.25)));
        lit = materials.Find(reference);
        REQUIRE(lit != nullptr);
        CHECK(lit->metallic == doctest::Approx(0.25f));
    });
}

TEST_CASE("MaterialEdits: edits before the caches exist")
{
    const Asset::AssetGuid guid = *Asset::AssetGuid::Parse(Tests::KNOWN_LIT_GUID);
    CHECK(App::IsValidMaterialEdit(MakeSet(guid, ReadTestData("Particles/unlit_alpha.mat"))));
    CHECK(App::IsValidMaterialEdit(MakePatch(guid, "m_SavedProperties.m_Floats._Blend", 2)));
    CHECK(App::IsValidMaterialEdit(MakeSet(guid, ReadTestData("Material/known_lit.mat"))));
    CHECK_FALSE(App::IsValidMaterialEdit(MakePatch(guid, "m_SavedProperties.m_Floats._Unknown", 1)));
    CHECK_FALSE(App::IsValidMaterialEdit(MakeSet(guid, "x")));
}
