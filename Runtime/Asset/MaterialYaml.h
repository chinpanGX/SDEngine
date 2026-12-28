#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>
#include <ryml.hpp>

#include "Asset/MaterialLoader.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

// .mat（Unity の Material の YAML）と DocPatch の値を読む補助。シェーダの種類ごとの読み込みが共有する。
// SettingsYaml にも同じ名前の関数があるので、名前空間を分けている。
namespace SDEngine::Asset::MaterialYaml
{
    inline constexpr std::string_view FLOATS_PREFIX = "m_SavedProperties.m_Floats.";
    inline constexpr std::string_view COLORS_PREFIX = "m_SavedProperties.m_Colors.";
    inline constexpr std::string_view TEXTURES_PREFIX = "m_SavedProperties.m_TexEnvs.";

    [[nodiscard]] c4::csubstr ToSubstr(std::string_view text);
    [[nodiscard]] std::unexpected<MaterialFileError> Fail(std::string message);

    // ファイルの全文。開けないときは MaterialFileError。
    [[nodiscard]] Result<std::string, MaterialFileError> ReadFile(const std::filesystem::path& path);

    // ヘッダ行（%YAML、%TAG）と区切りの行を除いた、主のオブジェクトの本体を取り出す。
    [[nodiscard]] Result<std::string, MaterialFileError> ExtractBody(std::string_view text);

    [[nodiscard]] std::optional<c4::yml::ConstNodeRef> GetChild(c4::yml::ConstNodeRef map, std::string_view key);

    // guid の無い参照（同じファイルの中）は無参照にする。fileID が無いときは std::nullopt。
    [[nodiscard]] std::optional<AssetRef> ReadAssetRef(c4::yml::ConstNodeRef node);

    // m_Floats、m_Colors、m_TexEnvs の節から、name のプロパティを読む。無いとき、形が違うときは
    // fallback（画像は無参照）。
    [[nodiscard]] float ReadFloat(c4::yml::ConstNodeRef floats, std::string_view name, float fallback);
    [[nodiscard]] Float4 ReadColor(c4::yml::ConstNodeRef colors, std::string_view name, const Float4& fallback);
    [[nodiscard]] AssetRef ReadTexture(c4::yml::ConstNodeRef textures, std::string_view name);

    // DocPatch の値。色は [r, g, b, a]、画像は {"guid": 32 桁の 16 進, "fileID": 整数}。形が違えば std::nullopt。
    [[nodiscard]] std::optional<Float4> ParsePatchColor(const nlohmann::json& value);
    [[nodiscard]] std::optional<AssetRef> ParsePatchTexture(const nlohmann::json& value);
}
