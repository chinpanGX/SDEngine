#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/FbxImporter.h"
#include "Asset/GltfImporter.h"
#include "Asset/MeshCompare.h"
#include "Asset/TextureImporter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Common/Tolerances.h"

namespace
{
    using SDEngine::Bounds;
    using SDEngine::Asset::ModelData;

    // 各成分の差の最大。
    float BoundsDiffer(const Bounds& a, const Bounds& b)
    {
        return std::max({std::abs(a.min.x - b.min.x), std::abs(a.min.y - b.min.y), std::abs(a.min.z - b.min.z),
                         std::abs(a.max.x - b.max.x), std::abs(a.max.y - b.max.y), std::abs(a.max.z - b.max.z)});
    }

    // マテリアルのベースカラーのテクスチャの画素。外部か埋め込みかに関わらず読み込む。テクスチャが無ければ、空。
    std::vector<uint8_t> LoadBaseColorPixels(const ModelData& model, size_t material)
    {
        const int32_t index = model.materials[material].base_color_texture;
        if (index < 0)
        {
            return {};
        }
        const SDEngine::Asset::TextureRef& texture = model.textures[static_cast<size_t>(index)];
        const auto image =
            texture.kind == SDEngine::Asset::TextureRef::Kind::Embedded
                ? SDEngine::Asset::ImportTextureFromMemory(texture.data, SDEngine::Asset::ColorSpace::Srgb)
                : SDEngine::Asset::ImportTexture(texture.path, SDEngine::Asset::ColorSpace::Srgb);
        REQUIRE(image.has_value());
        std::vector<uint8_t> pixels = image->mips[0].pixels;
        // 幅と高さも比べられるよう、末尾に足す。
        for (const uint32_t value : {image->width, image->height})
        {
            for (int shift = 0; shift < 32; shift += 8)
            {
                pixels.push_back(static_cast<uint8_t>(value >> shift));
            }
        }
        return pixels;
    }

    bool BaseColorTexturesMatch(const ModelData& a, const ModelData& b)
    {
        if (a.materials.size() != b.materials.size())
        {
            return false;
        }
        for (size_t material = 0; material < a.materials.size(); ++material)
        {
            const auto pixels_a = LoadBaseColorPixels(a, material);
            const auto pixels_b = LoadBaseColorPixels(b, material);
            if (pixels_a.empty() || pixels_a != pixels_b)
            {
                return false;
            }
        }
        return true;
    }

    // Tests/Data/KayKit/ の、同じモデルの FBX 版と glTF 版（CC0。Tests/Data/KayKit/LICENSE）。
    constexpr const char* KAYKIT_MODELS[] = {"barrel", "building_home_A_blue"};
}

// 受け入れ条件 2（CPU テスト）。正解は glTF 版から機械で決まるので、golden の承認は要らない（26_Project 3.5 節）。
TEST_CASE("the FBX version of a KayKit model matches its glTF version")
{
    for (const char* name : KAYKIT_MODELS)
    {
        CAPTURE(name);
        const auto start = std::chrono::steady_clock::now();
        const auto fbx =
            SDEngine::Asset::ImportFbx(SDEngine::Tests::TestDataPath(std::string("KayKit/fbx/") + name + ".fbx"));
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        const auto gltf =
            SDEngine::Asset::ImportGltf(SDEngine::Tests::TestDataPath(std::string("KayKit/gltf/") + name + ".gltf"));
        REQUIRE(fbx.has_value());
        REQUIRE(gltf.has_value());
        // 読み込みの時間（X-26-B。FBX のための内部形式を入れるかの判断に使う）。
        MESSAGE("ImportFbx ", std::string(name), ": ", elapsed.count(), " ms");

        CHECK(SDEngine::Asset::CountUniqueVertices(*fbx) == SDEngine::Asset::CountUniqueVertices(*gltf));
        CHECK(fbx->CountTriangles() == gltf->CountTriangles());
        const Bounds fbx_bounds = fbx->ComputeBounds();
        const Bounds gltf_bounds = gltf->ComputeBounds();
        CHECK_FALSE(fbx_bounds.IsEmpty());
        // 各成分の差の最大 ≤ 1e-5 m（40_検証 §3.7。値は tolerances.json から引き、直書きしない）。
        CHECK(BoundsDiffer(fbx_bounds, gltf_bounds) <= SDEngine::Tests::GetTolerance("fbx_gltf.bounds_error"));
        CHECK(BaseColorTexturesMatch(*fbx, *gltf));
    }
}

TEST_CASE("the FBX import is converted to left-handed Y-up meters with the winding kept outward")
{
    // 法線と巻き順の整合: 三角形の面の法線（cross(e1, e2)。左手系の時計回りの表）が、頂点の法線と同じ側を向く。
    // 軸の反転で巻き順を反転し忘れると、ほぼ全部の三角形が逆になる。
    const auto fbx = SDEngine::Asset::ImportFbx(SDEngine::Tests::TestDataPath("KayKit/fbx/barrel.fbx"));
    REQUIRE(fbx.has_value());
    uint64_t agreeing = 0;
    uint64_t total = 0;
    for (const auto& mesh : fbx->meshes)
    {
        for (const auto& primitive : mesh.primitives)
        {
            for (size_t i = 0; i + 2 < primitive.indices.size(); i += 3)
            {
                const auto& a = primitive.vertices[primitive.indices[i]];
                const auto& b = primitive.vertices[primitive.indices[i + 1]];
                const auto& c = primitive.vertices[primitive.indices[i + 2]];
                const SDEngine::Float3 e1 = {b.position.x - a.position.x, b.position.y - a.position.y,
                                             b.position.z - a.position.z};
                const SDEngine::Float3 e2 = {c.position.x - a.position.x, c.position.y - a.position.y,
                                             c.position.z - a.position.z};
                const SDEngine::Float3 n = {e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z,
                                            e1.x * e2.y - e1.y * e2.x};
                const float dot = n.x * a.normal.x + n.y * a.normal.y + n.z * a.normal.z;
                ++total;
                if (dot > 0)
                {
                    ++agreeing;
                }
            }
        }
    }
    REQUIRE(total > 0);
    CHECK(static_cast<double>(agreeing) / static_cast<double>(total) > 0.99);
    // 単位はメートル: 樽の高さは 1 m 前後（cm のままなら 100 前後）。
    const Bounds bounds = fbx->ComputeBounds();
    CHECK(bounds.max.y - bounds.min.y > 0.1f);
    CHECK(bounds.max.y - bounds.min.y < 5.0f);
    // Y が上: 樽は地面（Y = 0）に置かれ、上へ伸びる。
    CHECK(bounds.min.y == doctest::Approx(0).epsilon(1e-3).scale(1.0));
}

TEST_CASE("a missing or broken FBX file is an error")
{
    CHECK_FALSE(SDEngine::Asset::ImportFbx(SDEngine::Tests::TestDataPath("NoSuchFolder/missing.fbx")).has_value());

    SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "broken.fbx";
    SDEngine::Tests::WriteTextFile(path, "this is not an FBX file");
    const auto u8 = path.generic_u8string();
    CHECK_FALSE(SDEngine::Asset::ImportFbx(std::string(u8.begin(), u8.end())).has_value());
}

TEST_CASE("the FBX version lists the same sub-assets by kind")
{
    const auto fbx = SDEngine::Asset::ImportFbx(SDEngine::Tests::TestDataPath("KayKit/fbx/barrel.fbx"));
    REQUIRE(fbx.has_value());
    const auto sub_assets = SDEngine::Asset::ListSubAssets(*fbx);
    uint32_t meshes = 0;
    uint32_t materials = 0;
    uint32_t textures = 0;
    for (const auto& sub_asset : sub_assets)
    {
        switch (sub_asset.kind)
        {
        case SDEngine::Asset::SubAssetKind::Mesh:
            ++meshes;
            break;
        case SDEngine::Asset::SubAssetKind::Material:
            ++materials;
            break;
        case SDEngine::Asset::SubAssetKind::Texture:
            ++textures;
            break;
        }
    }
    CHECK(meshes == fbx->CountMeshes());
    CHECK(materials == fbx->CountMaterials());
    CHECK(textures == fbx->textures.size());
    CHECK(SDEngine::Asset::GetNodeHierarchy(*fbx).size() == fbx->nodes.size());
}
