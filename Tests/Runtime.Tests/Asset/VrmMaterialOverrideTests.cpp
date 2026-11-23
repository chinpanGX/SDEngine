#include <string>

#include <doctest/doctest.h>

#include "Asset/MetaFile.h"
#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"

using namespace SDEngine::Asset;

namespace
{
    constexpr const char* META_WITH_OVERRIDES = R"(fileFormatVersion: 2
guid: 0123456789abcdef0123456789abcdef
ModelImporter:
  subAssets: []
  vrmMaterialOverrides:
  - materialIndex: 1
    values:
      alphaMode: 2
      alphaCutoff: 0.25
      doubleSided: 1
      shadeColorFactor: {r: 0.1, g: 0.2, b: 0.3, a: 1}
      outlineWidthMode: 1
      renderQueueOffsetNumber: -3
)";
}

TEST_CASE("ReadMetaFile reads vrmMaterialOverrides")
{
    const auto meta = ReadMetaFile(META_WITH_OVERRIDES);
    REQUIRE(meta.has_value());
    REQUIRE(meta->vrm_material_overrides.size() == 1);
    const auto& item = meta->vrm_material_overrides[0];
    CHECK(item.material_index == 1);
    CHECK(item.values.at("alphaCutoff")[0] == doctest::Approx(0.25f));
    CHECK(item.values.at("shadeColorFactor")[2] == doctest::Approx(0.3f));
}

TEST_CASE("ReadMetaFile rejects a vrmMaterialOverrides item without values")
{
    const auto meta = ReadMetaFile("fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nModelImporter:\n  "
                                   "vrmMaterialOverrides:\n  - materialIndex: 0\n");
    CHECK_FALSE(meta.has_value());
}

TEST_CASE("ApplyVrmMaterialOverrides changes only the listed items")
{
    const auto meta = ReadMetaFile(META_WITH_OVERRIDES);
    REQUIRE(meta.has_value());
    MToonMaterialDesc desc;
    ApplyVrmMaterialOverrides(desc, meta->vrm_material_overrides[0]);
    CHECK(desc.alpha_mode == AlphaMode::Blend);
    CHECK(desc.alpha_cutoff == doctest::Approx(0.25f));
    CHECK(desc.double_sided);
    CHECK(desc.shade_color_factor.y == doctest::Approx(0.2f));
    CHECK(desc.outline_width_mode == OutlineWidthMode::WorldCoordinates);
    CHECK(desc.render_queue_offset_number == -3);
    CHECK(desc.shading_toony_factor == doctest::Approx(0.9f));
    CHECK_FALSE(desc.transparent_with_z_write);
}
