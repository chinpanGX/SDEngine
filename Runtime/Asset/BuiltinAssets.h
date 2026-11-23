#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/ModelData.h"

namespace SDEngine::Asset
{
    enum class BuiltinAssetKind : uint32_t
    {
        Mesh,
        Material,
        Shader,
    };

    // 内蔵アセット 1 つ。名前は C# の定数名にもなる（BuiltinAssets.g.cs）。
    struct BuiltinAssetInfo
    {
        std::string_view name;
        BuiltinAssetKind kind = BuiltinAssetKind::Mesh;
        int64_t file_id = 0;
    };

    // 内蔵アセット（プリミティブのメッシュと既定のマテリアル。FR-PLC-03）の、固定の GUID と fileID の定義（C++ の 1
    // か所）。 内蔵アセットにはファイルが無いので、GUID は .meta を使わずに、この表で直接解決する（D-PH-15）。 C#
    // へは、schema.json の builtinAssets の節を通して生成する（D-EDT-20、仮 ID D-EDT-25）。
    class BuiltinAssets
    {
      public:
        [[nodiscard]] static const AssetGuid& GetGuid() noexcept;

        // 表の順は、CreateModelData の meshes と materials の中の順（種類ごと）と同じ。
        [[nodiscard]] static std::span<const BuiltinAssetInfo> GetAssets() noexcept;

        // guid が内蔵アセットの GUID でないときと、fileID の無いときは std::nullopt。
        [[nodiscard]] static std::optional<BuiltinAssetInfo> Find(const AssetGuid& guid, int64_t file_id) noexcept;

        // 内蔵の Lit シェーダの参照か（Material の m_Shader の確認。D-ENG-60）。Shader の種類は表にだけあり、
        // CreateModelData には入らない（シェーダはモデルの中身ではない）。
        [[nodiscard]] static bool IsLitShader(const AssetGuid& guid, int64_t file_id) noexcept;

        // 内蔵のメッシュ 3 つ（表の順）と既定のマテリアル 1 つ（白の基底色）を 1 つのモデルにする。
        // 描く側は、通常のモデルと同じ経路で GPU に載せる（D-ENG-53）。
        [[nodiscard]] static ModelData CreateModelData();

        // schema.json の builtinAssets の節（guid と、assets の name、kind、fileID）。
        [[nodiscard]] static nlohmann::json ToSchemaJson();
    };
}
