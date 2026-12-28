#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Asset::BuiltinAssets;
    using SDEngine::Tests::MaterialFileRef;
}

TEST_CASE("ParticleMaterial: find")
{
    Tests::ParticleMaterialFixture fixture;
    const Guid builtin = BuiltinAssets::GetGuid().GetGuid();
    fixture.InFrame([&](MaterialCache& materials, ParticleMaterialCache& particles) {
        const Tests::ParticleWarningCounter warnings;
        const uint32_t default_texture = materials.LoadTexture({.guid = builtin, .file_id = 10300}, true);
        CHECK(default_texture != materials.GetWhiteTextureIndex());

        for (int round = 0; round < 2; ++round)
        {
            CHECK(particles.Find(AssetRef{}) == nullptr);
            CHECK(warnings.count == 0);
        }
        for (int round = 0; round < 2; ++round)
        {
            const ParticleMaterialGpu* multiply = particles.Find(MaterialFileRef(Tests::UNLIT_MULTIPLY_GUID));
            REQUIRE(multiply != nullptr);
            CHECK(multiply->blend_mode == ParticleBlendMode::Multiply);
            CHECK(multiply->base_color == Float4{0.5f, 0.25f, 1.0f, 0.5f});
            CHECK(multiply->emission_color == Float4{4.0f, 2.0f, 0.5f, 1.0f});
            CHECK(multiply->base_texture == materials.GetWhiteTextureIndex());

            const ParticleMaterialGpu* fallback = particles.Find(BuiltinAssets::GetDefaultParticleMaterial());
            REQUIRE(fallback != nullptr);
            CHECK(fallback->blend_mode == ParticleBlendMode::Alpha);
            CHECK(fallback->base_color == Float4{1.0f, 1.0f, 1.0f, 1.0f});
            CHECK(fallback->emission_color == Float4{0.0f, 0.0f, 0.0f, 1.0f});
            // 画像は MaterialCache の控えを共有する（2 度載せない）。
            CHECK(fallback->base_texture == default_texture);
            CHECK(warnings.count == 0);
        }
        for (int round = 0; round < 2; ++round)
        {
            CHECK(particles.Find(MaterialFileRef(Tests::KNOWN_LIT_GUID)) == nullptr);
            CHECK(warnings.count == 1);
        }
        for (int round = 0; round < 2; ++round)
        {
            CHECK(particles.Find({.guid = builtin, .file_id = 10303}) == nullptr);
            CHECK(warnings.count == 2);
        }
        for (int round = 0; round < 2; ++round)
        {
            CHECK(particles.Find(MaterialFileRef("00000000000000000000000000000abc")) == nullptr);
            CHECK(warnings.count == 3);
        }
        // 既定の材質が引けたあとも、Lit の既定の材質は引けないまま（GUID が同じでも、番号で分ける）。
        CHECK(particles.Find(BuiltinAssets::GetDefaultParticleMaterial()) != nullptr);
        CHECK(warnings.count == 3);
    });
}

TEST_CASE("ParticleMaterial: a mesh does not use it")
{
    Tests::ParticleMaterialFixture fixture;
    fixture.InFrame([&](MaterialCache& materials, ParticleMaterialCache&) {
        const Tests::ParticleWarningCounter warnings;
        for (int round = 0; round < 3; ++round)
        {
            CHECK(materials.Find(MaterialFileRef(Tests::UNLIT_ALPHA_GUID)) == nullptr);
            CHECK(warnings.count == 1);
        }
        for (int round = 0; round < 3; ++round)
        {
            CHECK(materials.Find(BuiltinAssets::GetDefaultParticleMaterial()) == nullptr);
            CHECK(warnings.count == 2);
        }
    });
}
