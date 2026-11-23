#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Asset/LitMaterialDesc.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    struct MaterialFileError
    {
        std::string message;
    };

    // Material のファイル（.mat。D-ENG-60）の YAML を読む。m_Shader が内蔵の Lit の固定 GUID でないとき、YAML として
    // 読めないときは MaterialFileError。無いプロパティは URP の Lit の既定値。
    // rapidyaml の例外は、この関数の中で捕まえて Result に変える（D-ENG-14）。
    [[nodiscard]] Result<LitMaterialDesc, MaterialFileError> LoadMaterial(std::string_view yaml);

    [[nodiscard]] Result<LitMaterialDesc, MaterialFileError> LoadMaterialFile(const std::filesystem::path& path);

    // DocPatch の経路（"m_SavedProperties.m_Floats._Metallic" など）の値を desc に書く。value は、Floats が数、
    // Colors が [r, g, b, a]、TexEnvs が {"guid": 32 桁の 16 進, "fileID": 数}。知らない経路、形の違う値は false
    // で、desc を変えない。
    [[nodiscard]] bool ApplyMaterialPatch(LitMaterialDesc& desc, std::string_view path, const nlohmann::json& value);
}
