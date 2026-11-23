#pragma once

#include <filesystem>
#include <string>
#include <string_view>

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
}
