#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/GltfImporter.h"
#include "Asset/TextureImporter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Core/Log.h"
#include "Core/Math.h"

namespace
{
    using SDEngine::Bounds;
    using SDEngine::Float3;
    using SDEngine::Float4;
    using SDEngine::Matrix4x4;

    std::string Base64(const std::vector<uint8_t>& bytes)
    {
        constexpr std::string_view TABLE = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string text;
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            const uint32_t b0 = bytes[i];
            const uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0;
            const uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0;
            const uint32_t value = (b0 << 16) | (b1 << 8) | b2;
            text += TABLE[(value >> 18) & 63];
            text += TABLE[(value >> 12) & 63];
            text += i + 1 < bytes.size() ? TABLE[(value >> 6) & 63] : '=';
            text += i + 2 < bytes.size() ? TABLE[value & 63] : '=';
        }
        return text;
    }

    // 頂点 (0,0,1)、(1,0,1)、(0,1,1) とインデックス 0,1,2 の三角形 1 つを、埋め込みのバッファで持つ glTF。
    // nodes_json は nodes の配列の中身（JSON）。
    std::string MakeTriangleGltf(const std::string& nodes_json)
    {
        std::vector<uint8_t> buffer(44, 0);
        const std::array<float, 9> positions = {0, 0, 1, 1, 0, 1, 0, 1, 1};
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        const std::array<uint16_t, 3> indices = {0, 1, 2};
        std::memcpy(buffer.data() + 36, indices.data(), sizeof(indices));
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[)" + nodes_json +
               R"(],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],)"
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,1],"max":[1,1,1]},)"
               R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],)"
               R"("buffers":[{"byteLength":44,"uri":"data:application/octet-stream;base64,)" +
               Base64(buffer) + R"("}]})";
    }

    // 三角形 1 つ（頂点 (0,0,1)、(1,0,1)、(0,1,1)）に、名前付きのノード、メッシュ、マテリアルを付けた埋め込みの glTF。
    // png が空でなければ、バッファの後ろに PNG を足し、bufferView の画像として、マテリアルのベースカラーに使う。
    // ノードは、親（番号 0。移動 (1,2,3)）と、その子（番号 1。メッシュを指す。移動 (0,0,5)）。
    std::string MakeNamedGltf(const std::vector<uint8_t>& png)
    {
        std::vector<uint8_t> buffer(44, 0);
        const std::array<float, 9> positions = {0, 0, 1, 1, 0, 1, 0, 1, 1};
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        const std::array<uint16_t, 3> indices = {0, 1, 2};
        std::memcpy(buffer.data() + 36, indices.data(), sizeof(indices));
        buffer.insert(buffer.end(), png.begin(), png.end());
        const std::string image_views =
            png.empty() ? "" : ",{\"buffer\":0,\"byteOffset\":44,\"byteLength\":" + std::to_string(png.size()) + "}";
        const std::string material =
            png.empty() ? R"({"name":"paint"})"
                        : R"({"name":"paint","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}})";
        const std::string textures =
            png.empty()
                ? ""
                : R"("textures":[{"source":0}],"images":[{"name":"known","bufferView":2,"mimeType":"image/png"}],)";
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"name":"parent","translation":[1,2,3],"children":[1]},)"
               R"({"name":"child","mesh":0,"translation":[0,0,5]}],)"
               R"("meshes":[{"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],)"
               R"("materials":[)" +
               material + "]," + textures +
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,1],"max":[1,1,1]},)"
               R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6})" +
               image_views + R"(],"buffers":[{"byteLength":)" + std::to_string(buffer.size()) +
               R"(,"uri":"data:application/octet-stream;base64,)" + Base64(buffer) + R"("}]})";
    }

    std::vector<uint8_t> DecodeBase64(std::string_view text)
    {
        std::vector<uint8_t> bytes;
        uint32_t accumulator = 0;
        int bits = 0;
        for (const char c : text)
        {
            int value = -1;
            if (c >= 'A' && c <= 'Z')
                value = c - 'A';
            else if (c >= 'a' && c <= 'z')
                value = c - 'a' + 26;
            else if (c >= '0' && c <= '9')
                value = c - '0' + 52;
            else if (c == '+')
                value = 62;
            else if (c == '/')
                value = 63;
            if (value < 0)
            {
                continue;
            }
            accumulator = (accumulator << 6) | static_cast<uint32_t>(value);
            bits += 6;
            if (bits >= 8)
            {
                bits -= 8;
                bytes.push_back(static_cast<uint8_t>((accumulator >> bits) & 0xFF));
            }
        }
        return bytes;
    }

    // ---- Sponza の期待値を、cgltf を使わずに glTF の JSON と .bin
    // から数える（読み込みの処理と同じ間違いをしないため） ----

    struct ExpectedCounts
    {
        uint32_t meshes = 0;
        uint32_t materials = 0;
        uint64_t triangles = 0;
        Bounds bounds;
    };

    std::vector<uint8_t> ReadBinary(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        REQUIRE(stream.good());
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    struct JsonScene
    {
        nlohmann::json document;
        std::vector<std::vector<uint8_t>> buffers;

        // 要素 index の先頭のバイト位置（バッファ内）と、1 要素の間隔を求める。
        [[nodiscard]] const uint8_t* ElementPointer(const nlohmann::json& accessor, size_t element,
                                                    size_t natural_size) const
        {
            const nlohmann::json& view = this->document["bufferViews"][accessor["bufferView"].get<size_t>()];
            const size_t stride = view.value("byteStride", natural_size);
            const size_t offset =
                view.value("byteOffset", size_t{0}) + accessor.value("byteOffset", size_t{0}) + element * stride;
            return this->buffers[view["buffer"].get<size_t>()].data() + offset;
        }

        [[nodiscard]] Float3 ReadPosition(const nlohmann::json& accessor, size_t element) const
        {
            REQUIRE(accessor["componentType"].get<int>() == 5126);
            float values[3];
            std::memcpy(values, this->ElementPointer(accessor, element, 12), sizeof(values));
            return {values[0], values[1], values[2]};
        }

        [[nodiscard]] size_t ReadIndex(const nlohmann::json& accessor, size_t element) const
        {
            switch (accessor["componentType"].get<int>())
            {
            case 5121:
                return *this->ElementPointer(accessor, element, 1);
            case 5123: {
                uint16_t value;
                std::memcpy(&value, this->ElementPointer(accessor, element, 2), sizeof(value));
                return value;
            }
            case 5125: {
                uint32_t value;
                std::memcpy(&value, this->ElementPointer(accessor, element, 4), sizeof(value));
                return value;
            }
            }
            FAIL("知らないインデックスの型");
            return 0;
        }
    };

    Matrix4x4 JsonLocalMatrix(const nlohmann::json& node)
    {
        if (node.contains("matrix"))
        {
            float values[16];
            for (size_t i = 0; i < 16; ++i)
            {
                values[i] = node["matrix"][i].get<float>();
            }
            return SDEngine::FromGltfMatrix(values);
        }
        Float3 translation = {0, 0, 0};
        Float4 rotation = {0, 0, 0, 1};
        Float3 scale = {1, 1, 1};
        if (node.contains("translation"))
        {
            translation = {node["translation"][0].get<float>(), node["translation"][1].get<float>(),
                           node["translation"][2].get<float>()};
        }
        if (node.contains("rotation"))
        {
            rotation = {node["rotation"][0].get<float>(), node["rotation"][1].get<float>(),
                        node["rotation"][2].get<float>(), node["rotation"][3].get<float>()};
        }
        if (node.contains("scale"))
        {
            scale = {node["scale"][0].get<float>(), node["scale"][1].get<float>(), node["scale"][2].get<float>()};
        }
        return SDEngine::FromGltfTrs(translation, rotation, scale);
    }

    // 数え方は次のとおり。
    // - 三角形数: 三角形のプリミティブごとに、インデックス数（無ければ頂点数）÷ 3 を足す。メッシュごとに 1
    // 回だけ数える。
    // - AABB: メッシュを指すノードごとに、そのメッシュの全プリミティブの頂点（Z を反転したもの）の局所の箱を作り、
    //   8 つの角をノードのワールド行列（親からの行列の積。行列は左手系の形）で変換して、シーン全体に広げる。
    //   accessor の min / max は使わない（JSON の 10 進の値が丸められていることがあるため）。
    // - 同じメッシュを複数のノードが指しても、三角形数は 1 回、AABB はノードごとの行列で広げる（ImportGltf と同じ）。
    ExpectedCounts CountFromGltfJson(const std::filesystem::path& gltf_path)
    {
        JsonScene scene;
        {
            std::ifstream stream(gltf_path, std::ios::binary);
            REQUIRE(stream.good());
            scene.document = nlohmann::json::parse(stream);
        }
        for (const auto& buffer : scene.document["buffers"])
        {
            REQUIRE(buffer.contains("uri"));
            const std::string uri = buffer["uri"].get<std::string>();
            constexpr std::string_view DATA_PREFIX = "data:application/octet-stream;base64,";
            if (uri.starts_with(DATA_PREFIX))
            {
                scene.buffers.push_back(DecodeBase64(std::string_view(uri).substr(DATA_PREFIX.size())));
            }
            else
            {
                scene.buffers.push_back(ReadBinary(gltf_path.parent_path() / uri));
            }
        }

        ExpectedCounts counts;
        const nlohmann::json empty_array = nlohmann::json::array();
        const auto& meshes = scene.document.value("meshes", empty_array);
        const auto& nodes = scene.document.value("nodes", empty_array);
        counts.meshes = static_cast<uint32_t>(meshes.size());
        counts.materials = static_cast<uint32_t>(scene.document.value("materials", empty_array).size());

        std::vector<Bounds> local_bounds(meshes.size());
        for (size_t mesh = 0; mesh < meshes.size(); ++mesh)
        {
            for (const auto& primitive : meshes[mesh]["primitives"])
            {
                if (primitive.value("mode", 4) != 4)
                {
                    continue;
                }
                const auto& position_accessor =
                    scene.document["accessors"][primitive["attributes"]["POSITION"].get<size_t>()];
                const size_t vertex_count = position_accessor["count"].get<size_t>();
                for (size_t i = 0; i < vertex_count; ++i)
                {
                    Float3 position = scene.ReadPosition(position_accessor, i);
                    position.z = -position.z;
                    local_bounds[mesh].Expand(position);
                }
                const size_t index_count =
                    primitive.contains("indices")
                        ? scene.document["accessors"][primitive["indices"].get<size_t>()]["count"].get<size_t>()
                        : vertex_count;
                counts.triangles += index_count / 3;
            }
        }

        std::vector<int> parents(nodes.size(), -1);
        for (size_t node = 0; node < nodes.size(); ++node)
        {
            for (const auto& child : nodes[node].value("children", empty_array))
            {
                parents[child.get<size_t>()] = static_cast<int>(node);
            }
        }
        std::function<Matrix4x4(size_t)> world_of = [&](size_t node) -> Matrix4x4 {
            const Matrix4x4 local = JsonLocalMatrix(nodes[node]);
            return parents[node] < 0 ? local : SDEngine::Multiply(local, world_of(static_cast<size_t>(parents[node])));
        };
        for (size_t node = 0; node < nodes.size(); ++node)
        {
            if (nodes[node].contains("mesh"))
            {
                counts.bounds.Expand(
                    SDEngine::TransformBounds(local_bounds[nodes[node]["mesh"].get<size_t>()], world_of(node)));
            }
        }
        return counts;
    }
}

TEST_CASE("glTF is converted to left-handed: Z is negated and the winding is reversed")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "triangle.gltf";
    SDEngine::Tests::WriteTextFile(path, MakeTriangleGltf(R"({"mesh":0})"));
    const auto u8 = path.generic_u8string();
    const auto model = SDEngine::Asset::ImportGltf(std::string(u8.begin(), u8.end()));
    REQUIRE(model.has_value());
    REQUIRE(model->meshes.size() == 1);
    REQUIRE(model->meshes[0].primitives.size() == 1);
    const SDEngine::Asset::MeshPrimitive& primitive = model->meshes[0].primitives[0];
    REQUIRE(primitive.vertices.size() == 3);
    CHECK(primitive.vertices[0].position == Float3{0, 0, -1});
    CHECK(primitive.vertices[1].position == Float3{1, 0, -1});
    CHECK(primitive.vertices[2].position == Float3{0, 1, -1});
    CHECK(primitive.indices == std::vector<uint32_t>{0, 2, 1});
    // 法線が無いので作る。左手系の時計回りの表を向く（-Z を向く三角形の表は、カメラ側の -Z）。
    CHECK(primitive.vertices[0].normal.z == doctest::Approx(-1));
    CHECK(model->CountMeshes() == 1);
    CHECK(model->CountTriangles() == 1);
}

TEST_CASE("node matrices are converted and the bounds include the node transform")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "moved.gltf";
    SDEngine::Tests::WriteTextFile(path, MakeTriangleGltf(R"({"mesh":0,"translation":[10,20,30]})"));
    const auto u8 = path.generic_u8string();
    const auto model = SDEngine::Asset::ImportGltf(std::string(u8.begin(), u8.end()));
    REQUIRE(model.has_value());
    const Bounds bounds = model->ComputeBounds();
    // 移動も Z を反転する。頂点の Z は -1（元は 1）で、移動は -30（元は 30）。
    CHECK(bounds.min == Float3{10, 20, -31});
    CHECK(bounds.max == Float3{11, 21, -31});
    // 期待値の側の数え方（cgltf を使わない）とも一致する。
    const ExpectedCounts expected = CountFromGltfJson(path);
    CHECK(expected.meshes == 1);
    CHECK(expected.triangles == 1);
    CHECK(expected.bounds == bounds);
}

TEST_CASE("sub-assets and the node hierarchy of a small glTF are listed")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "named.gltf";
    SDEngine::Tests::WriteTextFile(path, MakeNamedGltf({}));
    const auto u8 = path.generic_u8string();
    const auto model = SDEngine::Asset::ImportGltf(std::string(u8.begin(), u8.end()));
    REQUIRE(model.has_value());

    using SDEngine::Asset::SubAsset;
    using SDEngine::Asset::SubAssetKind;
    const std::vector<SubAsset> sub_assets = SDEngine::Asset::ListSubAssets(*model);
    CHECK(sub_assets == std::vector<SubAsset>{{SubAssetKind::Mesh, 0, "tri"}, {SubAssetKind::Material, 0, "paint"}});

    const auto hierarchy = SDEngine::Asset::GetNodeHierarchy(*model);
    REQUIRE(hierarchy.size() == 2);
    CHECK(hierarchy[0].name == "parent");
    CHECK(hierarchy[0].parent == -1);
    CHECK(hierarchy[0].mesh == -1);
    CHECK(hierarchy[1].name == "child");
    CHECK(hierarchy[1].parent == 0);
    CHECK(hierarchy[1].mesh == 0);
    // 移動の Z は反転する（左手系）。
    CHECK(hierarchy[0].translation == Float3{1, 2, -3});
    CHECK(hierarchy[1].translation == Float3{0, 0, -5});
    CHECK(hierarchy[1].scale == Float3{1, 1, 1});
    // 分解した形は、ローカルの行列と同じ変換になる（行列を分解し直しても同じ）。
    Float3 translation;
    Float4 rotation;
    Float3 scale;
    SDEngine::Asset::DecomposeMatrix(model->nodes[0].local, translation, rotation, scale);
    CHECK(translation == hierarchy[0].translation);
    CHECK(rotation.w == doctest::Approx(1));
    // 子のワールドの移動は、親の移動と足した値。
    CHECK(model->ComputeWorldMatrices()[1].m[3][2] == doctest::Approx(-8));
}

TEST_CASE("an embedded texture in glTF is loaded from memory")
{
    // Tests/Data/Textures/known_2x2.png（画素は TextureImportTests と同じ）を bufferView に埋め込む。
    const std::vector<uint8_t> png =
        ReadBinary(std::filesystem::path(SDEngine::Tests::TestDataPath("Textures/known_2x2.png")));
    SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "embedded.gltf";
    SDEngine::Tests::WriteTextFile(path, MakeNamedGltf(png));
    const auto u8 = path.generic_u8string();
    const auto model = SDEngine::Asset::ImportGltf(std::string(u8.begin(), u8.end()));
    REQUIRE(model.has_value());

    REQUIRE(model->textures.size() == 1);
    const SDEngine::Asset::TextureRef& texture = model->textures[0];
    CHECK(texture.name == "known");
    CHECK(texture.kind == SDEngine::Asset::TextureRef::Kind::Embedded);
    CHECK(texture.data.size() == png.size());
    REQUIRE(model->materials.size() == 1);
    CHECK(model->materials[0].base_color_texture == 0);
    // 埋め込みなので、外部のファイルのパスは無い。
    CHECK(model->materials[0].base_color_texture_path.empty());

    const auto image = SDEngine::Asset::ImportTextureFromMemory(texture.data, SDEngine::Asset::ColorSpace::Srgb);
    REQUIRE(image.has_value());
    CHECK(image->width == 2);
    CHECK(image->height == 2);
    REQUIRE(image->mips.size() == 1);
    CHECK(image->mips[0].pixels ==
          std::vector<uint8_t>{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});

    const auto sub_assets = SDEngine::Asset::ListSubAssets(*model);
    REQUIRE(sub_assets.size() == 3);
    CHECK(sub_assets[2] == SDEngine::Asset::SubAsset{SDEngine::Asset::SubAssetKind::Texture, 0, "known"});
}

TEST_CASE("broken embedded image data is an error")
{
    const std::vector<std::byte> garbage(16, std::byte{0x5A});
    CHECK_FALSE(SDEngine::Asset::ImportTextureFromMemory(garbage, SDEngine::Asset::ColorSpace::Srgb).has_value());
    CHECK_FALSE(SDEngine::Asset::ImportTextureFromMemory({}, SDEngine::Asset::ColorSpace::Srgb).has_value());
}

TEST_CASE("a missing glTF file is an error")
{
    const auto model = SDEngine::Asset::ImportGltf(SDEngine::Tests::TestDataPath("NoSuchFolder/missing.gltf"));
    CHECK_FALSE(model.has_value());
}

// Sponza が要るテストは、テストスイート RequiresSponza に入れる。doctest には実行中に SKIP にする仕組みが無いので、
// RunTests.bat が Sponza の有無を見て、このスイートだけを別に実行するか、理由付きの SKIP の行を書く。
TEST_SUITE("RequiresSponza")
{
    TEST_CASE("Sponza counts match the values counted directly from the glTF JSON")
    {
        const std::string path = SDEngine::Tests::TestDataPath("Sponza/glTF/Sponza.gltf");
        const auto start = std::chrono::steady_clock::now();
        const auto scene = SDEngine::Asset::ImportGltf(path);
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        REQUIRE(scene.has_value());
        // 読み込みの時間。FBX のための内部形式を入れるかの判断に使う。
        MESSAGE("Sponza ImportGltf: ", elapsed.count(), " ms");
        // Sponza は、メッシュ 1 つをノード 1 つが指す。同じメッシュを複数のノードが指す場合は、三角形数はメッシュごとに
        // 1 回、AABB はノードごとの行列で広げる（CountFromGltfJson も同じ数え方）。
        const ExpectedCounts expected =
            CountFromGltfJson(std::filesystem::path(std::u8string(path.begin(), path.end())));
        CHECK(scene->CountMeshes() == expected.meshes);
        CHECK(scene->CountMaterials() == expected.materials);
        CHECK(scene->CountTriangles() == expected.triangles);
        const Bounds bounds = scene->ComputeBounds();
        CHECK(bounds == expected.bounds);
        MESSAGE("Sponza: meshes=", scene->CountMeshes(), " materials=", scene->CountMaterials(),
                " triangles=", scene->CountTriangles(), " bounds=(", bounds.min.x, ",", bounds.min.y, ",", bounds.min.z,
                ")-(", bounds.max.x, ",", bounds.max.y, ",", bounds.max.z, ")");
    }
}

namespace
{
    // 三角形 1 つに、ボーン 4 本のスキンを付けた埋め込みの glTF。JOINTS_0 は、頂点ごとに違う並びにする。
    constexpr std::array<uint16_t, 12> SKIN_JOINTS = {0, 1, 2, 3, 3, 2, 1, 0, 1, 0, 3, 2};

    // スキンの値を読めないファイルの形。
    enum class SkinFault
    {
        None,
        // JOINTS_0 のアクセサに sparse を付ける。
        SparseJoints,
        // 読めるプリミティブの後ろに、JOINTS_0 が sparse のプリミティブを足す。
        SparseJointsInSecondPrimitive,
        // WEIGHTS_0 を VEC3 にする（4 つの重みを読めない）。
        Vec3Weights,
    };

    constexpr std::string_view SPARSE_JOINTS =
        R"(,"sparse":{"count":1,"indices":{"bufferView":1,"componentType":5123},"values":{"bufferView":2}})";

    std::string MakeSkinnedTriangleGltf(SkinFault fault = SkinFault::None)
    {
        std::vector<uint8_t> buffer(116, 0);
        const std::array<float, 9> positions = {0, 0, 1, 1, 0, 1, 0, 1, 1};
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        const std::array<uint16_t, 3> indices = {0, 1, 2};
        std::memcpy(buffer.data() + 36, indices.data(), sizeof(indices));
        std::memcpy(buffer.data() + 44, SKIN_JOINTS.data(), sizeof(SKIN_JOINTS));
        std::array<float, 12> weights;
        weights.fill(0.25f);
        std::memcpy(buffer.data() + 68, weights.data(), sizeof(weights));
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1,2,3,4]}],)"
               R"("nodes":[{"mesh":0,"skin":0},{},{},{},{}],"skins":[{"joints":[1,2,3,4]}],)"
               R"("meshes":[{"name":"Body","primitives":[)" +
               std::string(fault == SkinFault::SparseJointsInSecondPrimitive
                               ? R"({"attributes":{"POSITION":0,"JOINTS_0":4,"WEIGHTS_0":3},"indices":1},)"
                               : "") +
               R"({"attributes":{"POSITION":0,"JOINTS_0":2,"WEIGHTS_0":3},"indices":1}]}],)"
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,1],"max":[1,1,1]},)"
               R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"},)"
               R"({"bufferView":2,"componentType":5123,"count":3,"type":"VEC4")" +
               std::string(fault == SkinFault::SparseJoints || fault == SkinFault::SparseJointsInSecondPrimitive
                               ? SPARSE_JOINTS
                               : "") +
               R"(},)"
               R"({"bufferView":3,"componentType":5126,"count":3,"type":")" +
               std::string(fault == SkinFault::Vec3Weights ? "VEC3" : "VEC4") +
               R"("},)"
               R"({"bufferView":2,"componentType":5123,"count":3,"type":"VEC4"}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6},)"
               R"({"buffer":0,"byteOffset":44,"byteLength":24},{"buffer":0,"byteOffset":68,"byteLength":48}],)"
               R"("buffers":[{"byteLength":116,"uri":"data:application/octet-stream;base64,)" +
               Base64(buffer) + R"("}]})";
    }
}

TEST_CASE("glTF のスキン: JOINTS_0 の 4 つの番号を、頂点ごとにファイルのとおりに読む")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "skinned.gltf";
    SDEngine::Tests::WriteTextFile(path, MakeSkinnedTriangleGltf());
    const auto u8 = path.generic_u8string();
    const auto model = SDEngine::Asset::ImportGltf(std::string(u8.begin(), u8.end()));
    REQUIRE(model.has_value());
    REQUIRE(model->meshes.size() == 1);
    const SDEngine::Asset::MeshPrimitive& primitive = model->meshes[0].primitives[0];
    REQUIRE(primitive.skin_vertices.size() == 3);
    for (size_t vertex = 0; vertex < 3; ++vertex)
    {
        for (size_t k = 0; k < 4; ++k)
        {
            CAPTURE(vertex);
            CAPTURE(k);
            CHECK(primitive.skin_vertices[vertex].joints[k] == SKIN_JOINTS[vertex * 4 + k]);
            CHECK(primitive.skin_vertices[vertex].weights[k] == doctest::Approx(0.25f));
        }
    }
}

TEST_CASE("glTF のスキン: スキンの値を読めないメッシュは、エラーを 1 回出して、スキニングなしで読む")
{
    struct Case
    {
        SkinFault fault;
        size_t primitive_count;
    };
    for (const Case& test : {Case{SkinFault::SparseJoints, 1}, Case{SkinFault::SparseJointsInSecondPrimitive, 2},
                             Case{SkinFault::Vec3Weights, 1}})
    {
        CAPTURE(static_cast<int>(test.fault));
        SDEngine::Tests::TemporaryDirectory directory;
        const auto path = directory.GetPath() / "unreadable_skin.gltf";
        SDEngine::Tests::WriteTextFile(path, MakeSkinnedTriangleGltf(test.fault));
        std::vector<std::string> errors;
        const SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([&](const SDEngine::LogEntry& entry) {
            if (entry.level == SDEngine::LogLevel::Error)
            {
                errors.push_back(entry.message);
            }
        });
        const auto u8 = path.generic_u8string();
        const auto model = SDEngine::Asset::ImportGltf(std::string(u8.begin(), u8.end()));
        SDEngine::RemoveLogSink(handle);
        REQUIRE(model.has_value());
        REQUIRE(model->meshes.size() == 1);
        REQUIRE(model->meshes[0].primitives.size() == test.primitive_count);
        for (const SDEngine::Asset::MeshPrimitive& primitive : model->meshes[0].primitives)
        {
            CHECK(primitive.vertices.size() == 3);
            CHECK(primitive.skin_vertices.empty());
        }
        REQUIRE(errors.size() == 1);
        CHECK(errors[0].find("unreadable_skin.gltf") != std::string::npos);
        CHECK(errors[0].find("Body") != std::string::npos);
    }
}
