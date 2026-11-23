#include "pch.h"
#include "Asset/BuiltinAssets.h"

#include <array>

#include "Asset/BuiltinPrimitives.h"
#include "Core/Assert.h"

namespace SDEngine::Asset
{
    namespace
    {
        // 02_規約 §3.3 の形（ハイフンなし、小文字の 16 進数 32 桁）。ほかのアセットの GUID（エディタが発番する）と
        // ぶつからない値にする。
        constexpr std::string_view GUID_TEXT = "5d3e0000000000000000000000000001";

        // fileID は Unity の組み込みの値に合わせた（Cube、Sphere、Plane のメッシュと Default-Material）。
        constexpr std::array<BuiltinAssetInfo, 4> ASSETS = {{
            {.name = "Cube", .kind = BuiltinAssetKind::Mesh, .file_id = 10202},
            {.name = "Sphere", .kind = BuiltinAssetKind::Mesh, .file_id = 10207},
            {.name = "Plane", .kind = BuiltinAssetKind::Mesh, .file_id = 10209},
            {.name = "DefaultMaterial", .kind = BuiltinAssetKind::Material, .file_id = 10303},
        }};

        std::string_view ToString(BuiltinAssetKind kind)
        {
            switch (kind)
            {
            case BuiltinAssetKind::Mesh:
                return "Mesh";
            case BuiltinAssetKind::Material:
                return "Material";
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

    ModelData BuiltinAssets::CreateModelData()
    {
        ModelData model;
        for (const BuiltinAssetInfo& asset : ASSETS)
        {
            if (asset.kind == BuiltinAssetKind::Mesh)
            {
                model.meshes.push_back(CreateMesh(asset.name));
            }
            else
            {
                // 白の基底色。Lit の既定のマテリアルへは FR-RND-01 で替える。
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
