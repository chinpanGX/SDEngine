#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/ModelData.h"
#include "Asset/ParticleMaterialDesc.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Asset
{
    enum class BuiltinAssetKind : uint32_t
    {
        Mesh,
        Material,
        Shader,
        Font,
        Texture,
        // 粒用の材質。Material と分けるのは、Material の行が、白の材質として内蔵のモデルに入るため。
        ParticleMaterial,
    };

    // 内蔵アセット 1 つ。名前は C# の定数名にもなる（BuiltinAssets.g.cs）。
    struct BuiltinAssetInfo
    {
        std::string_view name;
        BuiltinAssetKind kind = BuiltinAssetKind::Mesh;
        int64_t file_id = 0;
        // 画像のファイルがある、同梱するデータの中のフォルダ。画像でなければ空。schema.json には出さない。
        std::string_view directory;
    };

    // 内蔵アセット（プリミティブのメッシュと既定のマテリアル）の、固定の GUID と fileID の定義（C++ の 1
    // か所）。 内蔵アセットにはファイルが無いので、GUID は .meta を使わずに、この表で直接解決する。 C#
    // へは、schema.json の builtinAssets の節を通して生成する。
    class BuiltinAssets
    {
      public:
        [[nodiscard]] static const AssetGuid& GetGuid() noexcept;

        // 表の順は、CreateModelData の meshes と materials の中の順（種類ごと）と同じ。
        [[nodiscard]] static std::span<const BuiltinAssetInfo> GetAssets() noexcept;

        // guid が内蔵アセットの GUID でないときと、fileID の無いときは std::nullopt。
        [[nodiscard]] static std::optional<BuiltinAssetInfo> Find(const AssetGuid& guid, int64_t file_id) noexcept;

        // 内蔵の Lit シェーダの参照か（Material の m_Shader の確認）。Shader の種類は表にだけあり、
        // CreateModelData には入らない（シェーダはモデルの中身ではない）。
        [[nodiscard]] static bool IsLitShader(const AssetGuid& guid, int64_t file_id) noexcept;

        // 内蔵のフォントの参照。Font の種類も表にだけあり、CreateModelData には入らない。
        // ファイルは、同梱するデータの Fonts/ にある（FontLibrary が読む）。
        [[nodiscard]] static AssetRef GetDefaultFont() noexcept;

        // 内蔵の画像のファイルの絶対パス。guid と file_id が内蔵の画像を指さないときは std::nullopt。
        // ファイルがあるかは見ない（読む側が、読めないときの扱いを決める）。
        [[nodiscard]] static std::optional<std::filesystem::path> GetTexturePath(const AssetGuid& guid,
                                                                                 int64_t file_id);

        // 既定の粒の材質の参照。
        [[nodiscard]] static AssetRef GetDefaultParticleMaterial() noexcept;

        // 既定の粒の材質の値。Alpha、白、既定の絵（丸くぼけた絵）、Emission は黒。
        [[nodiscard]] static ParticleMaterialDesc CreateParticleMaterial();

        // 内蔵のメッシュ 3 つ（表の順）と既定のマテリアル 1 つ（白の基底色）を 1 つのモデルにする。
        // 描く側は、通常のモデルと同じ経路で GPU に載せる。
        [[nodiscard]] static ModelData CreateModelData();

        // schema.json の builtinAssets の節（guid と、assets の name、kind、fileID）。
        [[nodiscard]] static nlohmann::json ToSchemaJson();
    };
}
