#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "Asset/Vrm/MToonMaterialDesc.h"

namespace SDEngine::Tests
{
    // GLB の JSON のチャンクを、cgltf を使わずに直接読む（インポータの結果と比べる期待値の元）。
    [[nodiscard]] nlohmann::json ReadGlbJsonChunk(const std::string& path);

    // JSON のテキストだけを持つ GLB（バッファなし）を組み立てる。
    [[nodiscard]] std::vector<std::byte> BuildGlb(std::string_view json_text);

    // VRMC_vrm（specVersion 1.0、hips だけの humanoid）と、マテリアル 1 つ（VRMC_materials_mtoon の中身が
    // mtoon_json）と、 image と texture を 1 つずつ（texture 0）持つ最小の VRM。
    [[nodiscard]] std::vector<std::byte> BuildMinimalVrm(std::string_view mtoon_json);

    // VRM の仕様の表の全項目を、material_index 番のマテリアルの JSON（仕様の既定値つき）と 1 つずつ比べる。
    void CheckMToonEqualsJson(const SDEngine::Asset::MToonMaterialDesc& desc, const nlohmann::json& root,
                              uint32_t material_index);
}
