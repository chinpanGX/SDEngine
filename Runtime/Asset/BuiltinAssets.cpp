#include "pch.h"
#include "Asset/BuiltinAssets.h"

#include <array>
#include <string>

#include "Asset/BuiltinPrimitives.h"
#include "Core/Assert.h"
#include "Core/ResourceDirectory.h"

namespace SDEngine::Asset
{
    namespace
    {
        // GUID の表記の形（ハイフンなし、小文字の 16 進数 32 桁）。ほかのアセットの GUID（エディタが発番する）と
        // ぶつからない値にする。
        constexpr std::string_view GUID_TEXT = "5d3e0000000000000000000000000001";

        // fileID は Unity の組み込みの値に合わせた（Cube、Sphere、Plane のメッシュと Default-Material）。
        // Unity の内蔵のフォントの fileID に合わせた。ほかの内蔵アセットと重ならなければよい。
        constexpr int64_t DEFAULT_FONT_FILE_ID = 10102;

        // 保存した参照が切れるので、あとから変えない。
        constexpr int64_t DEFAULT_PARTICLE_MATERIAL_FILE_ID = 10308;
        constexpr int64_t DEFAULT_PARTICLE_TEXTURE_FILE_ID = 10300;

        constexpr std::array<BuiltinAssetInfo, 9> ASSETS = {{
            {.name = "Cube", .kind = BuiltinAssetKind::Mesh, .file_id = 10202},
            {.name = "Sphere", .kind = BuiltinAssetKind::Mesh, .file_id = 10207},
            {.name = "Plane", .kind = BuiltinAssetKind::Mesh, .file_id = 10209},
            {.name = "DefaultMaterial", .kind = BuiltinAssetKind::Material, .file_id = 10303},
            // Unity の Shader の fileID（4800000）。Material の m_Shader が指す内蔵の Lit。
            {.name = "LitShader", .kind = BuiltinAssetKind::Shader, .file_id = 4800000},
            {.name = "DefaultFont", .kind = BuiltinAssetKind::Font, .file_id = DEFAULT_FONT_FILE_ID},
            // ゲーム内 UI の既定の画像（角の丸い四角）。ファイルは、同梱するデータの UI/ にある。
            {.name = "RoundedRect", .kind = BuiltinAssetKind::Texture, .file_id = 10905, .directory = "UI"},
            {.name = "DefaultParticleMaterial",
             .kind = BuiltinAssetKind::ParticleMaterial,
             .file_id = DEFAULT_PARTICLE_MATERIAL_FILE_ID},
            // 粒の既定の画像（丸くぼけた絵）。ファイルは、同梱するデータの Particles/ にある。
            {.name = "DefaultParticle",
             .kind = BuiltinAssetKind::Texture,
             .file_id = DEFAULT_PARTICLE_TEXTURE_FILE_ID,
             .directory = "Particles"},
        }};

        std::string_view ToString(BuiltinAssetKind kind)
        {
            switch (kind)
            {
            case BuiltinAssetKind::Mesh:
                return "Mesh";
            case BuiltinAssetKind::Material:
                return "Material";
            case BuiltinAssetKind::Shader:
                return "Shader";
            case BuiltinAssetKind::Font:
                return "Font";
            case BuiltinAssetKind::Texture:
                return "Texture";
            case BuiltinAssetKind::ParticleMaterial:
                return "ParticleMaterial";
            }
            return "Mesh";
        }

        MeshData CreateMesh(std::string_view name)
        {
            if (name == "Cube")
            {
                return CreateCubeMesh();
            }
            if (name == "Sphere")
            {
                return CreateSphereMesh();
            }
            Check(name == "Plane", "内蔵のメッシュの作り方が決まっていない");
            return CreatePlaneMesh();
        }
    }

    const AssetGuid& BuiltinAssets::GetGuid() noexcept
    {
        static const AssetGuid guid = *AssetGuid::Parse(GUID_TEXT);
        return guid;
    }

    std::span<const BuiltinAssetInfo> BuiltinAssets::GetAssets() noexcept
    {
        return ASSETS;
    }

    std::optional<BuiltinAssetInfo> BuiltinAssets::Find(const AssetGuid& guid, int64_t file_id) noexcept
    {
        if (guid != GetGuid())
        {
            return std::nullopt;
        }
        for (const BuiltinAssetInfo& asset : ASSETS)
        {
            if (asset.file_id == file_id)
            {
                return asset;
            }
        }
        return std::nullopt;
    }

    bool BuiltinAssets::IsLitShader(const AssetGuid& guid, int64_t file_id) noexcept
    {
        const auto asset = Find(guid, file_id);
        return asset && asset->kind == BuiltinAssetKind::Shader;
    }

    AssetRef BuiltinAssets::GetDefaultFont() noexcept
    {
        return AssetRef{.guid = GetGuid().GetGuid(), .file_id = DEFAULT_FONT_FILE_ID};
    }

    std::optional<std::filesystem::path> BuiltinAssets::GetTexturePath(const AssetGuid& guid, int64_t file_id)
    {
        const auto asset = Find(guid, file_id);
        if (!asset || asset->kind != BuiltinAssetKind::Texture)
        {
            return std::nullopt;
        }
        const std::filesystem::path directory = GetResourceDirectory();
        if (directory.empty())
        {
            return std::nullopt;
        }
        return directory / asset->directory / (std::string(asset->name) + ".png");
    }

    AssetRef BuiltinAssets::GetDefaultParticleMaterial() noexcept
    {
        return AssetRef{.guid = GetGuid().GetGuid(), .file_id = DEFAULT_PARTICLE_MATERIAL_FILE_ID};
    }

    ParticleMaterialDesc BuiltinAssets::CreateParticleMaterial()
    {
        return ParticleMaterialDesc{
            .base_map = AssetRef{.guid = GetGuid().GetGuid(), .file_id = DEFAULT_PARTICLE_TEXTURE_FILE_ID}};
    }

    ModelData BuiltinAssets::CreateModelData()
    {
        ModelData model;
        for (const BuiltinAssetInfo& asset : ASSETS)
        {
            // メッシュと Lit の材質のほか（シェーダ、フォント、画像、粒の材質）は、モデルの中身ではない。
            if (asset.kind == BuiltinAssetKind::Mesh)
            {
                model.meshes.push_back(CreateMesh(asset.name));
            }
            else if (asset.kind == BuiltinAssetKind::Material)
            {
                // 白の基底色。Lit の既定のマテリアルへは、Deferred 描画の骨格ができたときに替える。
                model.materials.push_back(MaterialData{.name = std::string(asset.name)});
            }
        }
        return model;
    }

    nlohmann::json BuiltinAssets::ToSchemaJson()
    {
        nlohmann::json assets = nlohmann::json::array();
        for (const BuiltinAssetInfo& asset : ASSETS)
        {
            assets.push_back({{"name", std::string(asset.name)},
                              {"kind", std::string(ToString(asset.kind))},
                              {"fileID", asset.file_id}});
        }
        return {{"guid", GetGuid().ToString()}, {"assets", std::move(assets)}};
    }
}
