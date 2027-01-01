#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <latch>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/Font/FontLibrary.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Core/Async.h"
#include "Core/Log.h"
#include "Core/TaskVoid.h"
#include "Core/TaskScheduler.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploadJob.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"
#include "RenderPipeline/PostProcess/ProfileTextures.h"
#include "RenderPipeline/TextureUploader.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/SceneAssetLoader.h"
#include "Runtime/UiContentLibrary.h"
#include "Runtime/UiTextCache.h"
#include "Runtime/VolumeProfileFiles.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/MeshShapeRequests.h"
#include "Scene/SceneAssetReferences.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/TransformSystem.h"
#include "Scene/Ui/Image.h"
#include "Scene/Volume.h"

// 裏で読むシーンのアセットを、ワーカーで読み、数フレームに分けて GPU に送る。
namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::AssetRef;
    using SDEngine::RenderPipeline::UploadBudget;

    constexpr std::string_view MODEL_GUID = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view IMAGE_GUID = "11111111111111111111111111111111";
    constexpr std::string_view BROKEN_GUID = "22222222222222222222222222222222";
    constexpr const char* MODEL_PATH = "Assets/tri.gltf";
    constexpr int64_t MESH_FILE_ID = 4300000;
    // ワーカーを待つフレームの数の上限。固定の時間は待たない。
    constexpr uint32_t FRAME_LIMIT = 200000;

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

    // 同じ頂点とインデックスを使うメッシュを mesh_count 個（名前は 1 つ目が tri、あとは tri1、tri2…）と、
    // マテリアル（paint）を、埋め込みのバッファで持つ glTF。image が空でなければ、paint の Base Map にする
    // 埋め込みの画像として持つ。
    std::string MakeGltf(uint32_t vertex_count, uint32_t index_count, uint32_t mesh_count, std::string_view image)
    {
        const size_t index_offset = size_t{vertex_count} * 12;
        const size_t image_offset = index_offset + size_t{index_count} * 2;
        std::vector<uint8_t> buffer((image_offset + image.size() + 3) / 4 * 4, 0);
        for (uint32_t i = 0; i < vertex_count; ++i)
        {
            // 重なる頂点が無いように、格子に並べる。
            const std::array<float, 3> position = {static_cast<float>(i % 64), static_cast<float>(i / 64), 1.0f};
            std::memcpy(buffer.data() + size_t{i} * 12, position.data(), sizeof(position));
        }
        for (uint32_t i = 0; i < index_count; ++i)
        {
            const uint16_t index = static_cast<uint16_t>(i % vertex_count);
            std::memcpy(buffer.data() + index_offset + size_t{i} * 2, &index, sizeof(index));
        }
        std::memcpy(buffer.data() + image_offset, image.data(), image.size());

        std::string meshes;
        for (uint32_t i = 0; i < mesh_count; ++i)
        {
            meshes += std::string(i == 0 ? "" : ",") + R"({"name":"tri)" + (i == 0 ? "" : std::to_string(i)) +
                      R"(","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]})";
        }
        std::string views = R"({"buffer":0,"byteOffset":0,"byteLength":)" + std::to_string(index_offset) +
                            R"(},{"buffer":0,"byteOffset":)" + std::to_string(index_offset) + R"(,"byteLength":)" +
                            std::to_string(size_t{index_count} * 2) + "}";
        std::string material = R"({"name":"paint"})";
        std::string images;
        if (!image.empty())
        {
            views += R"(,{"buffer":0,"byteOffset":)" + std::to_string(image_offset) + R"(,"byteLength":)" +
                     std::to_string(image.size()) + "}";
            material = R"({"name":"paint","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}})";
            images = R"("images":[{"bufferView":2,"mimeType":"image/png"}],"textures":[{"source":0}],)";
        }
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"n","mesh":0}],)"
               R"("meshes":[)" +
               meshes + R"(],"materials":[)" + material + "]," + images +
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":)" + std::to_string(vertex_count) +
               R"(,"type":"VEC3","min":[0,0,1],"max":[63,)" + std::to_string((vertex_count - 1) / 64) +
               R"(,1]},{"bufferView":1,"componentType":5123,"count":)" + std::to_string(index_count) +
               R"(,"type":"SCALAR"}],"bufferViews":[)" + views + R"(],"buffers":[{"byteLength":)" +
               std::to_string(buffer.size()) + R"(,"uri":"data:application/octet-stream;base64,)" + Base64(buffer) +
               R"("}]})";
    }

    // 三角形 1 つのメッシュ（tri）とマテリアル（paint）を持つ glTF。
    std::string MakeGltf()
    {
        return MakeGltf(3, 3, 1, {});
    }

    void WriteFile(const std::filesystem::path& path, const std::string& text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    [[nodiscard]] std::string MakeMeta(std::string_view guid)
    {
        return "fileFormatVersion: 2\nguid: " + std::string(guid) + "\n";
    }

    // メッシュの tri（fileID は MESH_FILE_ID）を持つモデルの .meta。
    [[nodiscard]] std::string MakeModelMeta(std::string_view guid)
    {
        return MakeMeta(guid) + "ModelImporter:\n  subAssets:\n  - type: Mesh\n    name: tri\n"
                                "    fileID: 4300000\n  - type: Material\n    name: paint\n"
                                "    fileID: 2100000\n";
    }

    [[nodiscard]] AssetRef MakeRef(std::string_view guid, int64_t file_id = 0)
    {
        return {.guid = *SDEngine::Guid::Parse(guid), .file_id = file_id};
    }

    // Assets に、モデル（tri.gltf）、読める画像（known.png）、壊れた画像（broken.png）を持つ一時のプロジェクトと、
    // 描画の表の一式。後ろのものが前のものを使うので、この順に宣言する。
    struct LoaderFixture
    {
        // has_scheduler が偽なら、TaskScheduler を作らない（スレッドに 1 つだけなので、ほかの土台が持つとき）。
        explicit LoaderFixture(bool has_scheduler = true)
        {
            if (has_scheduler)
            {
                this->scheduler.emplace();
            }
            const std::filesystem::path assets = this->directory.GetPath() / "Assets";
            WriteFile(assets / "tri.gltf", MakeGltf());
            WriteFile(assets / "tri.gltf.meta", MakeModelMeta(MODEL_GUID));
            std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Textures/known_2x2.png"), assets / "known.png");
            WriteFile(assets / "known.png.meta", MakeMeta(IMAGE_GUID));
            WriteFile(assets / "broken.png", "PNG ではない");
            WriteFile(assets / "broken.png.meta", MakeMeta(BROKEN_GUID));
            this->registry.Scan(this->directory.GetPath());

            auto created_device =
                Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
            REQUIRE(created_device.has_value());
            this->device = std::move(*created_device);
            auto created_heap = Rhi::DescriptorHeap::Create(*this->device);
            REQUIRE(created_heap.has_value());
            this->heap = std::move(*created_heap);
            Rhi::CreateDefaultSamplers(*this->device, *this->heap);
            auto created_frames = Rhi::FrameResources::Create(*this->device);
            REQUIRE(created_frames.has_value());
            this->frames = std::move(*created_frames);
            const std::filesystem::path& root = this->directory.GetPath();
            this->textures =
                std::make_unique<SDEngine::RenderPipeline::TextureUploader>(*this->device, *this->heap, *this->frames);
            this->uploader = std::make_unique<SDEngine::RenderPipeline::ModelUploader>(*this->device, *this->heap,
                                                                                       *this->frames, *this->textures);
            auto created_materials =
                SDEngine::RenderPipeline::MaterialCache::Create(*this->textures, this->registry, root);
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            this->particle_materials = std::make_unique<SDEngine::RenderPipeline::ParticleMaterialCache>(
                *this->materials, this->registry, root);
            this->models = std::make_unique<SDEngine::ModelLibrary>(this->registry, root);
            this->loader = std::make_unique<SDEngine::SceneAssetLoader>(this->registry, root, *this->models,
                                                                        *this->textures, *this->uploader);
        }

        ~LoaderFixture()
        {
            this->loader.reset();
            this->models->ReleaseAll(*this->uploader);
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
        }

        void SetMaterials()
        {
            this->loader->SetMaterials(this->materials.get(), this->particle_materials.get());
        }

        // 描画の記録と同じ順に、1 フレーム進める。
        UploadBudget Frame(uint64_t limit_bytes = SDEngine::RenderPipeline::SCENE_UPLOAD_BYTES_PER_FRAME)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->uploader->Collect();
            const UploadBudget budget = this->loader->Update(limit_bytes);
            REQUIRE(this->frames->EndFrame().has_value());
            return budget;
        }

        // 進みが target に着くまでフレームを進め、控えた進みを返す。
        std::vector<float> RunUntil(float target,
                                    uint64_t limit_bytes = SDEngine::RenderPipeline::SCENE_UPLOAD_BYTES_PER_FRAME)
        {
            std::vector<float> progress{this->loader->GetProgress()};
            for (uint32_t frame = 0; frame < FRAME_LIMIT && this->loader->GetProgress() < target; ++frame)
            {
                (void)this->Frame(limit_bytes);
                if (this->loader->GetProgress() != progress.back())
                {
                    progress.push_back(this->loader->GetProgress());
                }
                std::this_thread::yield();
            }
            return progress;
        }

        // GPU が終わるのを待って、解放の列を空にする。
        void CollectAll()
        {
            REQUIRE(this->frames->WaitIdle().has_value());
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->uploader->Collect();
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }

        // ワーカーへ移るのに要る。
        std::optional<SDEngine::TaskScheduler> scheduler;
        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<SDEngine::RenderPipeline::TextureUploader> textures;
        std::unique_ptr<SDEngine::RenderPipeline::ModelUploader> uploader;
        std::unique_ptr<SDEngine::RenderPipeline::MaterialCache> materials;
        std::unique_ptr<SDEngine::RenderPipeline::ParticleMaterialCache> particle_materials;
        std::unique_ptr<SDEngine::ModelLibrary> models;
        std::unique_ptr<SDEngine::SceneAssetLoader> loader;
    };

    // 「読めない」の警告を数える。
    struct UnreadableWarnings
    {
        UnreadableWarnings()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Warning && entry.message.find("を読めない") != std::string::npos)
                {
                    ++this->count;
                }
            });
        }
        ~UnreadableWarnings()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
        UnreadableWarnings(const UnreadableWarnings&) = delete;
        UnreadableWarnings& operator=(const UnreadableWarnings&) = delete;

        uint32_t count = 0;
        SDEngine::LogSinkHandle handle = 0;
    };
}

TEST_CASE("scene asset loader: progress follows decode and upload")
{
    LoaderFixture fixture;
    fixture.SetMaterials();
    UnreadableWarnings warnings;
    const AssetRef mesh = MakeRef(MODEL_GUID, MESH_FILE_ID);
    const AssetRef image = MakeRef(IMAGE_GUID);
    const AssetRef broken = MakeRef(BROKEN_GUID);
    // 同じ参照の重なりと、無参照は数えない。
    const std::array references{mesh, image, broken, image, AssetRef{}};

    fixture.loader->Begin(references);
    REQUIRE(fixture.loader->IsActive());
    CHECK(fixture.loader->GetProgress() == 0.0f);
    const std::vector<float> progress = fixture.RunUntil(1.0f);

    CHECK(fixture.loader->GetProgress() == 1.0f);
    CHECK(std::ranges::is_sorted(progress));
    // 作る前は、今のシーンが引く表に入れない。
    CHECK_FALSE(fixture.models->IsKnown(MODEL_PATH));
    CHECK_FALSE(fixture.materials->HasTexture(image, true));
    CHECK(warnings.count == 0);

    fixture.loader->Commit();
    CHECK_FALSE(fixture.loader->IsActive());
    CHECK(fixture.models->IsKnown(MODEL_PATH));
    CHECK(fixture.materials->HasTexture(image, true));
    // 読めなかった画像も渡す。警告は、受け取った表が 1 回だけ出す。
    CHECK(fixture.materials->HasTexture(broken, true));
    CHECK(warnings.count == 1);

    // 受け取った物は、メインスレッドで読み直さない。
    const auto resolved = fixture.models->FindMesh(mesh);
    REQUIRE(resolved.has_value());
    CHECK(fixture.models->IsUploaded(resolved->model));
    REQUIRE(fixture.frames->BeginFrame().has_value());
    CHECK(fixture.materials->LoadTexture(image, true) != fixture.materials->GetWhiteTextureIndex());
    CHECK(fixture.materials->LoadTexture(broken, true) == fixture.materials->GetWhiteTextureIndex());
    REQUIRE(fixture.frames->EndFrame().has_value());
    const auto info = fixture.materials->GetTextureInfo(image, true);
    REQUIRE(info.has_value());
    CHECK(info->width == 2);
    CHECK(info->height == 2);
    CHECK(fixture.models->GetFileReadCount() == 0);
    CHECK(fixture.materials->GetFileReadCount() == 0);
    CHECK(warnings.count == 1);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: nothing to read is not active")
{
    LoaderFixture fixture;
    fixture.SetMaterials();
    const std::array references{AssetRef{}, MakeRef("ffffffffffffffffffffffffffffffff")};
    fixture.loader->Begin(references);
    CHECK_FALSE(fixture.loader->IsActive());
    CHECK(fixture.loader->GetProgress() == 1.0f);
    CHECK(fixture.Frame().GetTakenCount() == 0);
}

namespace
{
    constexpr std::string_view LARGE_MODEL_GUID = "88888888888888888888888888888888";
    constexpr std::string_view MEBIBYTE_IMAGE_GUID = "99999999999999999999999999999999";

    // 圧縮していない RGBA 8 ビットの DDS（mip は 1 段）。
    [[nodiscard]] std::string MakeDds(uint32_t width, uint32_t height)
    {
        std::array<uint32_t, 32> header{};
        header[0] = 0x20534444; // "DDS "
        header[1] = 124;
        header[2] = 0x100F; // CAPS、HEIGHT、WIDTH、PITCH、PIXELFORMAT
        header[3] = height;
        header[4] = width;
        header[5] = width * 4;
        header[19] = 32;
        header[20] = 0x41; // RGB と ALPHAPIXELS
        header[22] = 32;
        header[23] = 0x000000FF;
        header[24] = 0x0000FF00;
        header[25] = 0x00FF0000;
        header[26] = 0xFF000000;
        header[27] = 0x1000; // TEXTURE
        std::string file(sizeof(header) + size_t{width} * height * 4, '\x7F');
        std::memcpy(file.data(), header.data(), sizeof(header));
        return file;
    }
}

TEST_CASE("scene asset loader: one frame stays under the upload limit")
{
    LoaderFixture fixture;
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    // 頂点（32 バイト x 2048）とインデックス（4 バイト x 16383）が、どちらもほぼ 64 KiB のメッシュを 6 個。
    // バッファは 12 個になる。
    WriteFile(assets / "large.gltf", MakeGltf(2048, 16383, 6, {}));
    WriteFile(assets / "large.gltf.meta", MakeModelMeta(LARGE_MODEL_GUID));
    // 1 MiB の画像。
    WriteFile(assets / "mebibyte.dds", MakeDds(512, 512));
    WriteFile(assets / "mebibyte.dds.meta", MakeMeta(MEBIBYTE_IMAGE_GUID));
    fixture.registry.Scan(fixture.directory.GetPath());
    fixture.SetMaterials();
    constexpr uint64_t LIMIT_BYTES = 256 * 1024;
    constexpr uint64_t BUFFER_BYTES = 64 * 1024;
    const std::array references{MakeRef(LARGE_MODEL_GUID, MESH_FILE_ID), MakeRef(MEBIBYTE_IMAGE_GUID)};
    fixture.loader->Begin(references);

    uint32_t upload_frames = 0;
    uint32_t sent_resources = 0;
    uint64_t sent_bytes = 0;
    uint32_t oversized_frames = 0;
    for (uint32_t frame = 0; frame < FRAME_LIMIT && fixture.loader->GetProgress() < 1.0f; ++frame)
    {
        const UploadBudget budget = fixture.Frame(LIMIT_BYTES);
        upload_frames += budget.GetTakenCount() != 0 ? 1 : 0;
        sent_resources += budget.GetTakenCount();
        sent_bytes += budget.GetUsedBytes();
        if (budget.GetUsedBytes() > LIMIT_BYTES)
        {
            // 上限より大きい資源は、その 1 つだけを送る。
            ++oversized_frames;
            CHECK(budget.GetTakenCount() == 1);
            CHECK(budget.GetUsedBytes() >= 1024 * 1024);
        }
        std::this_thread::yield();
    }
    CHECK(fixture.loader->GetProgress() == 1.0f);
    CHECK(oversized_frames == 1);
    // 白、バッファ 12 個、画像。
    CHECK(sent_resources == 14);
    CHECK(sent_bytes >= 11 * BUFFER_BYTES + 1024 * 1024);
    // バッファは 1 フレームに 4 個まで。画像は 1 フレームを使う。
    CHECK(upload_frames >= 4);
    fixture.loader->Commit();
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: models arrive while the main thread receives them")
{
    // ワーカーがモデルを 1 つずつ渡すあいだ、メインスレッドは休まずに受け取る。
    // 受け渡しの並びを鍵の外で触る誤りは、時期が合ったときだけ並びを壊す。このテストで必ず落ちるわけではない。
    LoaderFixture fixture;
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    constexpr uint32_t MODEL_COUNT = 64;
    std::vector<AssetRef> references;
    for (uint32_t index = 0; index < MODEL_COUNT; ++index)
    {
        const std::string guid = std::format("f{:031x}", index);
        const std::string name = std::format("many_{}.gltf", index);
        WriteFile(assets / name, MakeGltf());
        WriteFile(assets / (name + ".meta"), MakeModelMeta(guid));
        references.push_back(MakeRef(guid, MESH_FILE_ID));
    }
    fixture.registry.Scan(fixture.directory.GetPath());
    fixture.SetMaterials();
    fixture.loader->Begin(references);
    for (uint32_t frame = 0; frame < FRAME_LIMIT && fixture.loader->GetProgress() < 1.0f; ++frame)
    {
        (void)fixture.Frame();
    }
    CHECK(fixture.loader->GetProgress() == 1.0f);
    fixture.loader->Commit();
    for (uint32_t index = 0; index < MODEL_COUNT; ++index)
    {
        CHECK(fixture.models->IsKnown(std::format("Assets/many_{}.gltf", index)));
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: stopping leaves no GPU resource")
{
    LoaderFixture fixture;
    fixture.SetMaterials();
    const std::array references{MakeRef(MODEL_GUID, MESH_FILE_ID), MakeRef(IMAGE_GUID)};
    const uint32_t live_before = fixture.heap->GetLiveResourceIndexCount();
    const Rhi::MemoryStatistics memory_before = fixture.device->GetMemoryAllocator().GetStatistics();

    SUBCASE("while decoding")
    {
        fixture.loader->Begin(references);
    }
    SUBCASE("while uploading")
    {
        fixture.loader->Begin(references);
        // 1 バイトの上限では、1 フレームに資源 1 つだけが進む。
        for (uint32_t frame = 0; frame < FRAME_LIMIT && fixture.Frame(1).GetTakenCount() == 0; ++frame)
        {
            std::this_thread::yield();
        }
        CHECK(fixture.loader->GetProgress() < 1.0f);
    }
    SUBCASE("after everything was uploaded")
    {
        fixture.loader->Begin(references);
        (void)fixture.RunUntil(1.0f);
    }
    fixture.loader->Cancel();
    CHECK_FALSE(fixture.loader->IsActive());
    fixture.CollectAll();

    CHECK(fixture.uploader->GetPendingReleaseCount() == 0);
    CHECK(fixture.textures->GetPendingReleaseCount() == 0);
    CHECK(fixture.heap->GetLiveResourceIndexCount() == live_before);
    const Rhi::MemoryStatistics memory_after = fixture.device->GetMemoryAllocator().GetStatistics();
    CHECK(memory_after.allocation_count == memory_before.allocation_count);
    CHECK(memory_after.allocation_bytes == memory_before.allocation_bytes);
    CHECK_FALSE(fixture.models->IsKnown(MODEL_PATH));
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: a model the current scene loads first is kept")
{
    LoaderFixture fixture;
    fixture.SetMaterials();
    const AssetRef mesh = MakeRef(MODEL_GUID, MESH_FILE_ID);
    const std::array references{mesh};
    fixture.loader->Begin(references);
    (void)fixture.RunUntil(1.0f);

    // 今のシーンが、同じモデルを先に引いて載せる。
    const auto resolved = fixture.models->FindMesh(mesh);
    REQUIRE(resolved.has_value());
    REQUIRE(fixture.frames->BeginFrame().has_value());
    REQUIRE(fixture.models->UploadPending(*fixture.uploader).has_value());
    REQUIRE(fixture.frames->EndFrame().has_value());
    const uint32_t vertices =
        fixture.models->GetGpuModels()[resolved->model].meshes[resolved->mesh].primitives[0].vertices->GetSrvIndex();

    fixture.loader->Commit();
    CHECK(fixture.models->GetModelCount() == 1);
    CHECK(fixture.models->FindMesh(mesh)->model == resolved->model);
    CHECK(
        fixture.models->GetGpuModels()[resolved->model].meshes[resolved->mesh].primitives[0].vertices->GetSrvIndex() ==
        vertices);
    // 重なった分は、解放の列を通って消える。
    CHECK(fixture.uploader->GetPendingReleaseCount() != 0);
    fixture.CollectAll();
    CHECK(fixture.uploader->GetPendingReleaseCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: a load can begin before the material tables exist")
{
    LoaderFixture fixture;
    const AssetRef image = MakeRef(IMAGE_GUID);
    const std::array references{image};
    fixture.loader->Begin(references);
    REQUIRE(fixture.loader->IsActive());

    // 表が無いあいだは、送り終えても 1 にならない。
    const UploadBudget none(0);
    for (uint32_t frame = 0; frame < FRAME_LIMIT && fixture.Frame().GetTakenCount() == none.GetTakenCount(); ++frame)
    {
        std::this_thread::yield();
    }
    (void)fixture.Frame();
    CHECK(fixture.loader->GetProgress() < 1.0f);

    fixture.SetMaterials();
    (void)fixture.RunUntil(1.0f);
    CHECK(fixture.loader->GetProgress() == 1.0f);
    fixture.loader->Commit();
    CHECK(fixture.materials->HasTexture(image, true));
    CHECK(fixture.materials->GetFileReadCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

namespace
{
    constexpr std::string_view MATERIAL_GUID = "33333333333333333333333333333333";
    constexpr std::string_view LARGE_IMAGE_GUID = "44444444444444444444444444444444";
    constexpr std::string_view PROFILE_GUID = "55555555555555555555555555555555";
    constexpr std::string_view BROKEN_MODEL_GUID = "66666666666666666666666666666666";
    constexpr std::string_view MISSING_IMAGE_GUID = "77777777777777777777777777777777";
    constexpr const char* PROFILE_PATH = "Assets/bloom.volumeprofile";

    [[nodiscard]] std::string ReadTestData(const char* relative_path)
    {
        std::ifstream file(SDEngine::Tests::TestDataPath(relative_path), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    [[nodiscard]] std::string Replace(std::string text, std::string_view from, std::string_view to)
    {
        const size_t found = text.find(from);
        REQUIRE(found != std::string::npos);
        return text.replace(found, from.size(), to);
    }

    // Base Map が base_map_guid の画像を指す Lit の材質。
    [[nodiscard]] std::string MakeLitMaterial(std::string_view base_map_guid)
    {
        return Replace(ReadTestData("Material/known_lit.mat"), "7f1a0000000000000000000000000001", base_map_guid);
    }

    // LoaderFixture の Assets に、Lit の材質（lit.mat。Base Map は known.png）、大きさの違う画像（large.dds。4 x 4）、
    // Bloom の Dirt が known.png を指す Volume Profile を足して、表を読み直す。
    void AddMaterialAssets(LoaderFixture& fixture)
    {
        const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
        WriteFile(assets / "lit.mat", MakeLitMaterial(IMAGE_GUID));
        WriteFile(assets / "lit.mat.meta", MakeMeta(MATERIAL_GUID));
        std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Textures/known_4x4_mips.dds"), assets / "large.dds");
        WriteFile(assets / "large.dds.meta", MakeMeta(LARGE_IMAGE_GUID));
        WriteFile(assets / "bloom.volumeprofile", Replace(ReadTestData("VolumeProfile/player_bloom.volumeprofile"),
                                                          "6a00000000000000000000000000f201", IMAGE_GUID));
        WriteFile(assets / "bloom.volumeprofile.meta", MakeMeta(PROFILE_GUID));
        fixture.registry.Scan(fixture.directory.GetPath());
    }

    // 警告を数える。インポータが出すエラーの行は、メインスレッドで読むときと同じなので数えない。
    struct WarningCount
    {
        WarningCount()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Warning)
                {
                    ++this->count;
                }
            });
        }
        ~WarningCount()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
        WarningCount(const WarningCount&) = delete;
        WarningCount& operator=(const WarningCount&) = delete;

        uint32_t count = 0;
        SDEngine::LogSinkHandle handle = 0;
    };

    // エラーの行を、出た順に控える。
    struct ErrorLines
    {
        ErrorLines()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Error)
                {
                    this->messages.emplace_back(entry.message);
                }
            });
        }
        ~ErrorLines()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
        ErrorLines(const ErrorLines&) = delete;
        ErrorLines& operator=(const ErrorLines&) = delete;

        std::vector<std::string> messages;
        SDEngine::LogSinkHandle handle = 0;
    };
}

TEST_CASE("scene asset loader: a material and a volume profile are not read on the main thread")
{
    LoaderFixture fixture;
    AddMaterialAssets(fixture);
    fixture.SetMaterials();
    SDEngine::VolumeProfileFiles files(fixture.registry, fixture.directory.GetPath(), "テスト: ");
    fixture.loader->SetVolumeProfiles(&files, {});
    const AssetRef material = MakeRef(MATERIAL_GUID);
    const AssetRef image = MakeRef(IMAGE_GUID);
    const std::array references{material, MakeRef(PROFILE_GUID)};

    fixture.loader->Begin(references);
    REQUIRE(fixture.loader->IsActive());
    const std::vector<float> progress = fixture.RunUntil(1.0f);
    REQUIRE(fixture.loader->GetProgress() == 1.0f);
    CHECK(std::is_sorted(progress.begin(), progress.end()));
    fixture.loader->Commit();

    // 材質の中の画像（sRGB）と、Bloom の Dirt（sRGB）は同じ 1 枚。
    CHECK(fixture.materials->HasTexture(image, true));
    REQUIRE(fixture.frames->BeginFrame().has_value());
    const auto* found = fixture.materials->Find(material);
    REQUIRE(found != nullptr);
    CHECK(found->metallic == doctest::Approx(1.0f));
    CHECK(found->base_texture != fixture.materials->GetWhiteTextureIndex());
    REQUIRE(fixture.frames->EndFrame().has_value());
    const auto* profile = files.Find(PROFILE_PATH);
    CHECK(profile != nullptr);
    CHECK(fixture.materials->GetFileReadCount() == 0);
    CHECK(fixture.particle_materials->GetFileReadCount() == 0);
    CHECK(files.GetFileReadCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: an unsaved material edit wins")
{
    LoaderFixture fixture;
    AddMaterialAssets(fixture);
    const AssetRef material = MakeRef(MATERIAL_GUID);
    const AssetRef large = MakeRef(LARGE_IMAGE_GUID);
    const SDEngine::Asset::AssetGuid guid(material.guid);
    const std::array references{material};
    constexpr std::string_view FILE_IMAGE_GUID = "7f1a0000000000000000000000000001";
    bool is_particle = false;

    SUBCASE("a mesh material, the edit comes before the load begins")
    {
        fixture.SetMaterials();
        // 色と、Base Map の画像を差し替えた編集。
        REQUIRE(fixture.materials->SetDocument(guid, Replace(MakeLitMaterial(LARGE_IMAGE_GUID),
                                                             "_BaseColor: {r: 0.8, g: 0.4, b: 0.2, a: 1}",
                                                             "_BaseColor: {r: 0.1, g: 0.9, b: 0.3, a: 1}")));
    }
    SUBCASE("a particle material, the edit comes before the load begins")
    {
        is_particle = true;
        const std::string file = ReadTestData("Particles/unlit_alpha.mat");
        WriteFile(fixture.directory.GetPath() / "Assets" / "lit.mat", Replace(file, FILE_IMAGE_GUID, IMAGE_GUID));
        fixture.SetMaterials();
        REQUIRE(fixture.particle_materials->SetDocument(guid, Replace(Replace(file, FILE_IMAGE_GUID, LARGE_IMAGE_GUID),
                                                                      "_BaseColor: {r: 0.5, g: 0.25, b: 1, a: 0.5}",
                                                                      "_BaseColor: {r: 0.1, g: 0.9, b: 0.3, a: 1}")));
    }
    SUBCASE("a mesh material, the edit comes after the load began, before the tables are set")
    {
        fixture.loader->Begin(references);
        REQUIRE(fixture.materials->SetDocument(guid, Replace(MakeLitMaterial(LARGE_IMAGE_GUID),
                                                             "_BaseColor: {r: 0.8, g: 0.4, b: 0.2, a: 1}",
                                                             "_BaseColor: {r: 0.1, g: 0.9, b: 0.3, a: 1}")));
        fixture.SetMaterials();
    }
    const uint32_t mesh_reads = fixture.materials->GetFileReadCount();
    const uint32_t particle_reads = fixture.particle_materials->GetFileReadCount();
    if (!fixture.loader->IsActive())
    {
        fixture.loader->Begin(references);
    }
    REQUIRE(fixture.loader->IsActive());
    (void)fixture.RunUntil(1.0f);
    REQUIRE(fixture.loader->GetProgress() == 1.0f);
    fixture.loader->Commit();

    REQUIRE(fixture.frames->BeginFrame().has_value());
    if (is_particle)
    {
        const auto* found = fixture.particle_materials->Find(material);
        REQUIRE(found != nullptr);
        CHECK(found->base_color.y == doctest::Approx(0.9f));
        CHECK(found->base_texture != fixture.materials->GetWhiteTextureIndex());
    }
    else
    {
        const auto* found = fixture.materials->Find(material);
        REQUIRE(found != nullptr);
        CHECK(found->base_color.y == doctest::Approx(0.9f));
        CHECK(found->base_texture != fixture.materials->GetWhiteTextureIndex());
    }
    REQUIRE(fixture.frames->EndFrame().has_value());
    const auto info = fixture.materials->GetTextureInfo(large, true);
    REQUIRE(info.has_value());
    CHECK(info->width == 4);
    CHECK(fixture.materials->GetFileReadCount() == mesh_reads);
    CHECK(fixture.particle_materials->GetFileReadCount() == particle_reads);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: an unreadable asset warns once")
{
    LoaderFixture fixture;
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    WriteFile(assets / "broken.glb", "glTF ではない");
    WriteFile(assets / "broken.glb.meta", MakeMeta(BROKEN_MODEL_GUID));
    // 表に無い画像を指す材質。
    WriteFile(assets / "lit.mat", MakeLitMaterial(MISSING_IMAGE_GUID));
    WriteFile(assets / "lit.mat.meta", MakeMeta(MATERIAL_GUID));
    fixture.registry.Scan(fixture.directory.GetPath());
    fixture.SetMaterials();
    const AssetRef model = MakeRef(BROKEN_MODEL_GUID, MESH_FILE_ID);
    const AssetRef material = MakeRef(MATERIAL_GUID);
    const std::array references{model, material};
    const WarningCount warnings;

    fixture.loader->Begin(references);
    (void)fixture.RunUntil(1.0f);
    REQUIRE(fixture.loader->GetProgress() == 1.0f);
    // ワーカーと SceneAssetLoader は、警告を出さない。出すのは、受け取った表。
    CHECK(warnings.count == 0);
    fixture.loader->Commit();
    for (uint32_t i = 0; i < 2; ++i)
    {
        REQUIRE(fixture.frames->BeginFrame().has_value());
        CHECK_FALSE(fixture.models->FindMesh(model).has_value());
        CHECK(fixture.materials->Find(material) != nullptr);
        CHECK(fixture.models->UploadPending(*fixture.uploader).has_value());
        REQUIRE(fixture.frames->EndFrame().has_value());
    }
    // 壊れたモデルで 1 回、無い画像で 1 回。
    CHECK(warnings.count == 2);
    CHECK(fixture.models->GetFileReadCount() == 0);
    CHECK(fixture.materials->GetFileReadCount() == 0);
}

namespace
{
    constexpr std::string_view VRM_GUID = "5a1e7c0d3b6f4e2a8c9d1f0b2a3c4d5e";
    constexpr std::string_view EMBEDDED_MODEL_GUID = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    constexpr std::string_view LOOKUP_IMAGE_GUID = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    constexpr std::string_view LOOKUP_PROFILE_GUID = "cccccccccccccccccccccccccccccccc";
    constexpr std::string_view GRAIN_PROFILE_GUID = "dddddddddddddddddddddddddddddddd";
    constexpr const char* LOOKUP_PROFILE_PATH = "Assets/lookup.volumeprofile";
    constexpr const char* GRAIN_PROFILE_PATH = "Assets/grain.volumeprofile";
    constexpr std::string_view OVERRIDE_IMAGE_GUID = "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
    // Normal、Occlusion、Emission の画像。
    constexpr std::array<std::string_view, 3> EXTRA_IMAGE_GUIDS{
        "7f1a0000000000000000000000000011", "7f1a0000000000000000000000000012", "7f1a0000000000000000000000000013"};

    [[nodiscard]] std::string MakeTextureEntry(std::string_view name, std::string_view guid)
    {
        return std::format("    - {}:\n        m_Texture: {{fileID: 2800000, guid: {}, type: 3}}\n"
                           "        m_Scale: {{x: 1, y: 1}}\n        m_Offset: {{x: 0, y: 0}}\n",
                           name, guid);
    }

    // Base Map、Normal Map、Occlusion Map、Emission Map が、別々の画像を指す Lit の材質。
    [[nodiscard]] std::string MakeFourImageMaterial()
    {
        std::string text =
            Replace(MakeLitMaterial(IMAGE_GUID), "m_Texture: {fileID: 0}",
                    std::format("m_Texture: {{fileID: 2800000, guid: {}, type: 3}}", EXTRA_IMAGE_GUIDS[0]));
        return Replace(std::move(text), "    m_Floats:",
                       MakeTextureEntry("_OcclusionMap", EXTRA_IMAGE_GUIDS[1]) +
                           MakeTextureEntry("_EmissionMap", EXTRA_IMAGE_GUIDS[2]) + "    m_Floats:");
    }

    // 部品を 1 つだけ持つ Volume Profile。fields は、部品の欄（字下げは 2 つ）。
    [[nodiscard]] std::string MakeProfile(std::string_view first, std::string_view second = {})
    {
        std::string text = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n"
                           "  serializedVersion: 1\n  m_TypeName: \"VolumeProfile\"\n  components:\n"
                           "  - {fileID: 1000001}\n";
        text += second.empty() ? "" : "  - {fileID: 1000002}\n";
        text += "--- !u!114 &1000001\nMonoBehaviour:\n  serializedVersion: 1\n" + std::string(first);
        text +=
            second.empty() ? "" : "--- !u!114 &1000002\nMonoBehaviour:\n  serializedVersion: 1\n" + std::string(second);
        return text;
    }

    [[nodiscard]] std::string MakeFilmGrain(SDEngine::RenderPipeline::FilmGrainLookup type, std::string_view texture)
    {
        std::string text =
            "  m_TypeName: \"FilmGrain\"\n  m_Active: 1\n  m_Type:\n    m_OverrideState: 1\n    m_Value: " +
            std::to_string(static_cast<int32_t>(type)) + "\n  m_Intensity:\n    m_OverrideState: 1\n    m_Value: 1\n";
        if (!texture.empty())
        {
            text +=
                "  m_Texture:\n    m_OverrideState: 1\n    m_Value: {fileID: 2800000, guid: " + std::string(texture) +
                ", type: 3}\n";
        }
        return text;
    }
}

TEST_CASE("scene asset loader: the main thread does not read assets")
{
    using SDEngine::RenderPipeline::FilmGrainLookup;
    using SDEngine::Tests::SceneSwitchFixture;
    // TaskScheduler は、SceneSwitchFixture の物を使う。
    SceneSwitchFixture fixture;
    LoaderFixture assets(false);
    AddMaterialAssets(assets);
    const std::filesystem::path root = assets.directory.GetPath();
    // 画像を埋め込んだモデル、.vrm、Color Lookup（4 x 2）と同梱の Film Grain の Profile、Custom の Film Grain の
    // Profile。
    WriteFile(root / "Assets" / "lit.mat", MakeFourImageMaterial());
    for (size_t index = 0; index < EXTRA_IMAGE_GUIDS.size(); ++index)
    {
        const std::string name = std::format("extra_{}.png", index);
        std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Textures/known_2x2.png"), root / "Assets" / name);
        WriteFile(root / "Assets" / (name + ".meta"), MakeMeta(EXTRA_IMAGE_GUIDS[index]));
    }
    WriteFile(root / "Assets" / "embedded.gltf", MakeGltf(3, 3, 1, ReadTestData("Textures/known_2x2.png")));
    WriteFile(root / "Assets" / "embedded.gltf.meta", MakeModelMeta(EMBEDDED_MODEL_GUID));
    WriteFile(root / "Assets" / "toon.vrm", ReadTestData("Toon/toon_alpha.vrm"));
    WriteFile(root / "Assets" / "toon.vrm.meta", ReadTestData("Toon/toon_alpha.vrm.meta"));
    WriteFile(root / "Assets" / "lookup.dds", MakeDds(4, 2));
    WriteFile(root / "Assets" / "lookup.dds.meta", MakeMeta(LOOKUP_IMAGE_GUID));
    WriteFile(root / "Assets" / "lookup.volumeprofile",
              MakeProfile("  m_TypeName: \"ColorLookup\"\n  m_Active: 1\n  m_Texture:\n    m_OverrideState: 1\n"
                          "    m_Value: {fileID: 2800000, guid: " +
                              std::string(LOOKUP_IMAGE_GUID) +
                              ", type: 3}\n  m_Contribution:\n    m_OverrideState: 1\n    m_Value: 1\n",
                          MakeFilmGrain(FilmGrainLookup::Medium1, {})));
    WriteFile(root / "Assets" / "lookup.volumeprofile.meta", MakeMeta(LOOKUP_PROFILE_GUID));
    WriteFile(root / "Assets" / "grain.volumeprofile",
              MakeProfile(MakeFilmGrain(FilmGrainLookup::Custom, LARGE_IMAGE_GUID)));
    WriteFile(root / "Assets" / "grain.volumeprofile.meta", MakeMeta(GRAIN_PROFILE_GUID));
    assets.registry.Scan(root);
    assets.SetMaterials();
    SDEngine::VolumeProfileFiles files(assets.registry, root, "テスト: ");
    assets.loader->SetVolumeProfiles(&files, {});
    SDEngine::Asset::FontLibrary fonts(assets.registry, root,
                                       std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources");
    SDEngine::UiTextCache text_cache;
    SDEngine::UiContentLibrary ui_content(assets.registry, root, fonts, text_cache);
    assets.loader->SetUiContent(&ui_content);
    const AssetRef mesh = MakeRef(MODEL_GUID, MESH_FILE_ID);
    const AssetRef embedded_mesh = MakeRef(EMBEDDED_MODEL_GUID, MESH_FILE_ID);
    const AssetRef vrm_mesh = MakeRef(VRM_GUID, MESH_FILE_ID);
    const AssetRef material = MakeRef(MATERIAL_GUID);
    const AssetRef sprite = MakeRef(IMAGE_GUID);
    const AssetRef lookup = MakeRef(LOOKUP_IMAGE_GUID);
    const AssetRef grain = MakeRef(LARGE_IMAGE_GUID);

    // A は、B が使う物をどれも使わない。
    fixture.AddScene("A", SDEngine::Tests::MakeSceneYaml(SDEngine::Tests::SCENE_A_ENTITIES));
    fixture.AddScene(
        "B", SDEngine::Tests::MakeSceneYaml(SDEngine::Tests::SCENE_B_ENTITIES, {}, [&](SDEngine::Scene::Scene& scene) {
            auto first = *scene.FindEntity(SDEngine::Tests::TestGuid(201));
            first.Add<SDEngine::Scene::MeshFilter>({.mesh = mesh});
            first.Add<SDEngine::Scene::MeshRenderer>({.materials = {material}});
            first.Add<SDEngine::Scene::Volume>({.profile = std::string(PROFILE_GUID)});
            first.Add<SDEngine::Scene::Image>({.sprite = sprite});
            auto second = *scene.FindEntity(SDEngine::Tests::TestGuid(202));
            second.Add<SDEngine::Scene::MeshFilter>({.mesh = embedded_mesh});
            second.Add<SDEngine::Scene::Volume>({.profile = std::string(LOOKUP_PROFILE_GUID)});
            auto third = *scene.CreateEntity(SDEngine::Tests::TestGuid(203));
            third.Add<SDEngine::Scene::MeshFilter>({.mesh = vrm_mesh});
            third.Add<SDEngine::Scene::Volume>({.profile = std::string(GRAIN_PROFILE_GUID)});
        }));
    fixture.manager.SetAssetPreloader(assets.loader.get());
    fixture.Start("A");
    std::shared_ptr<SDEngine::Scene::SceneLoadOperation> operation;
    fixture.on_stage[static_cast<size_t>(SDEngine::FrameTiming::Simulation)] =
        [&operation, is_requested = false](SDEngine::Scene::SystemContext& context) mutable {
            if (!is_requested)
            {
                is_requested = true;
                operation = context.scene_manager->LoadSceneAsync("B");
            }
        };

    float last_progress = 0.0f;
    bool was_active = false;
    for (uint32_t frame = 0; frame < FRAME_LIMIT && !(operation != nullptr && operation->IsDone()); ++frame)
    {
        fixture.RunFrame();
        was_active = was_active || assets.loader->IsActive();
        (void)assets.Frame();
        if (operation != nullptr)
        {
            CHECK(operation->GetProgress() >= last_progress);
            last_progress = operation->GetProgress();
        }
        std::this_thread::yield();
    }
    REQUIRE(operation != nullptr);
    REQUIRE(operation->IsDone());
    CHECK(was_active);
    CHECK(fixture.scene.GetEntityCount() == SDEngine::Tests::SCENE_B_COUNT + 1);

    // 作ったフレームの抽出と、描画が引く物は、どれも表にある。
    SDEngine::RenderExtractContext& extract = SDEngine::GetRenderExtractContext();
    extract.models = assets.models.get();
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    SDEngine::Scene::SystemContext extract_context{fixture.scene, {}};
    SDEngine::RenderExtractSystem().Update(extract_context);
    CHECK_FALSE(extract.scene.meshes.empty());
    extract.models = nullptr;
    extract.scene = {};
    REQUIRE(assets.frames->BeginFrame().has_value());
    CHECK(assets.models->FindMesh(mesh).has_value());
    CHECK(assets.models->FindMesh(embedded_mesh).has_value());
    CHECK(assets.models->FindMesh(vrm_mesh).has_value());
    const auto* found = assets.materials->Find(material);
    REQUIRE(found != nullptr);
    CHECK(found->base_texture != assets.materials->GetWhiteTextureIndex());
    CHECK(assets.models->UploadPending(*assets.uploader).has_value());
    CHECK(assets.materials->LoadTexture(lookup, false) != assets.materials->GetWhiteTextureIndex());
    CHECK(assets.materials->LoadTexture(grain, false) != assets.materials->GetWhiteTextureIndex());
    CHECK(assets.materials->LoadResourceTexture(
              SDEngine::RenderPipeline::GetFilmGrainTexturePath(FilmGrainLookup::Medium1)) != 0);
    REQUIRE(assets.frames->EndFrame().has_value());
    CHECK(files.Find(PROFILE_PATH) != nullptr);
    CHECK(files.Find(LOOKUP_PROFILE_PATH) != nullptr);
    CHECK(files.Find(GRAIN_PROFILE_PATH) != nullptr);
    CHECK(assets.materials->HasTexture(sprite, true));
    for (const std::string_view guid : EXTRA_IMAGE_GUIDS)
    {
        const AssetRef extra = MakeRef(guid);
        CHECK((assets.materials->HasTexture(extra, true) || assets.materials->HasTexture(extra, false)));
    }
    const auto info = assets.materials->GetTextureInfo(lookup, false);
    REQUIRE(info.has_value());
    CHECK_FALSE(info->srgb);
    CHECK(info->width == 4);
    CHECK(info->height == 2);
    CHECK(info->mip_count == 1);
    const auto size = ui_content.GetImageSize(sprite);
    REQUIRE(size.has_value());
    CHECK(*size == SDEngine::Vector2{2.0f, 2.0f});
    CHECK(assets.models->GetFileReadCount() == 0);
    CHECK(assets.materials->GetFileReadCount() == 0);
    CHECK(assets.particle_materials->GetFileReadCount() == 0);
    CHECK(files.GetFileReadCount() == 0);
    CHECK(ui_content.GetImageReadCount() == 0);
    CHECK(assets.device->GetDebugMessageCount() == 0);
    fixture.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("scene asset loader: an image the loader does not send still gets its size")
{
    LoaderFixture fixture;
    AddMaterialAssets(fixture);
    fixture.SetMaterials();
    const std::filesystem::path root = fixture.directory.GetPath();
    SDEngine::VolumeProfileFiles files(fixture.registry, root, "テスト: ");
    fixture.loader->SetVolumeProfiles(&files, {});
    SDEngine::Asset::FontLibrary fonts(fixture.registry, root,
                                       std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources");
    SDEngine::UiTextCache text_cache;
    SDEngine::UiContentLibrary ui_content(fixture.registry, root, fonts, text_cache);
    fixture.loader->SetUiContent(&ui_content);
    const AssetRef sprite = MakeRef(IMAGE_GUID);
    const AssetRef broken = MakeRef(BROKEN_GUID);
    // 今のシーンの材質が、同じ画像を Base Map（sRGB）として読む。
    const auto load_as_current_scene = [&fixture, &sprite] {
        REQUIRE(fixture.frames->BeginFrame().has_value());
        CHECK(fixture.materials->LoadTexture(sprite, true) != fixture.materials->GetWhiteTextureIndex());
        REQUIRE(fixture.frames->EndFrame().has_value());
    };
    std::vector<AssetRef> references{sprite};
    bool has_broken = false;

    SUBCASE("the current scene loaded it before the load began")
    {
        load_as_current_scene();
        fixture.loader->Begin(references);
        CHECK_FALSE(fixture.loader->IsActive());
    }
    SUBCASE("the current scene loads it while the worker reads")
    {
        references.push_back(broken);
        has_broken = true;
        fixture.loader->Begin(references);
        REQUIRE(fixture.loader->IsActive());
        load_as_current_scene();
        (void)fixture.RunUntil(1.0f);
    }
    SUBCASE("a volume profile asks for the same image first")
    {
        // 読んである Profile の Bloom の Dirt（sRGB）が、同じ画像を指す。
        REQUIRE(files.Find(PROFILE_PATH) != nullptr);
        references.insert(references.begin(), MakeRef(PROFILE_GUID));
        fixture.loader->Begin(references);
        REQUIRE(fixture.loader->IsActive());
        (void)fixture.RunUntil(1.0f);
    }
    REQUIRE(fixture.loader->GetProgress() == 1.0f);
    fixture.loader->Commit();

    const auto size = ui_content.GetImageSize(sprite);
    REQUIRE(size.has_value());
    CHECK(*size == SDEngine::Vector2{2.0f, 2.0f});
    if (has_broken)
    {
        CHECK_FALSE(ui_content.GetImageSize(broken).has_value());
    }
    CHECK(ui_content.GetImageReadCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: a changed image file gets its size from the file again")
{
    LoaderFixture fixture;
    fixture.SetMaterials();
    const std::filesystem::path root = fixture.directory.GetPath();
    SDEngine::Asset::FontLibrary fonts(fixture.registry, root,
                                       std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources");
    SDEngine::UiTextCache text_cache;
    SDEngine::UiContentLibrary ui_content(fixture.registry, root, fonts, text_cache);
    fixture.loader->SetUiContent(&ui_content);
    const AssetRef sprite = MakeRef(IMAGE_GUID);
    // 今のシーンが画像を表に載せる。表の大きさは、このときのファイルのもの。
    REQUIRE(fixture.frames->BeginFrame().has_value());
    CHECK(fixture.materials->LoadTexture(sprite, true) != fixture.materials->GetWhiteTextureIndex());
    REQUIRE(fixture.frames->EndFrame().has_value());

    const std::filesystem::path file = root / "Assets" / "known.png";
    bool is_readable = true;
    SUBCASE("the file is saved with another size")
    {
        std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Sponza/glTF/white.png"), file,
                                   std::filesystem::copy_options::overwrite_existing);
    }
    SUBCASE("the file is saved broken")
    {
        WriteFile(file, "PNG ではない");
        is_readable = false;
    }
    ui_content.ForgetImage(SDEngine::Asset::AssetGuid(sprite.guid));
    const std::array references{sprite};
    fixture.loader->Begin(references);
    if (fixture.loader->IsActive())
    {
        (void)fixture.RunUntil(1.0f);
    }
    fixture.loader->Commit();

    const auto size = ui_content.GetImageSize(sprite);
    CHECK(size.has_value() == is_readable);
    if (size)
    {
        CHECK_FALSE(*size == SDEngine::Vector2{2.0f, 2.0f});
    }
    CHECK(ui_content.GetImageReadCount() == 1);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

namespace
{
    SDEngine::TaskVoid BlockWorker(std::latch* release, std::atomic<uint32_t>* blocked_count,
                                   std::atomic<uint32_t>* released_count)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        blocked_count->fetch_add(1);
        release->wait();
        released_count->fetch_add(1);
    }

    [[nodiscard]] bool WaitForCount(const std::atomic<uint32_t>& count, uint32_t expected)
    {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (count.load() < expected)
        {
            if (std::chrono::steady_clock::now() > limit)
            {
                return false;
            }
            std::this_thread::yield();
        }
        return true;
    }
}

TEST_CASE("scene asset loader: a registry rescan does not disturb the worker")
{
    LoaderFixture fixture;
    AddMaterialAssets(fixture);
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    WriteFile(assets / "lookup.dds", MakeDds(4, 2));
    WriteFile(assets / "lookup.dds.meta", MakeMeta(LOOKUP_IMAGE_GUID));
    WriteFile(assets / "lookup.volumeprofile",
              MakeProfile("  m_TypeName: \"ColorLookup\"\n  m_Active: 1\n  m_Texture:\n    m_OverrideState: 1\n"
                          "    m_Value: {fileID: 2800000, guid: " +
                          std::string(LOOKUP_IMAGE_GUID) + ", type: 3}\n"));
    WriteFile(assets / "lookup.volumeprofile.meta", MakeMeta(LOOKUP_PROFILE_GUID));
    // 移す先の、大きさの違う画像（8 x 8）。
    WriteFile(assets / "moved" / "image.dds", MakeDds(8, 8));
    WriteFile(assets / "moved" / "lookup.dds", MakeDds(8, 8));
    // Base Color の画像を上書きした .vrm。上書きの画像は、モデルと一緒にワーカーが読む。
    WriteFile(assets / "toon.vrm", ReadTestData("Toon/toon_alpha.vrm"));
    WriteFile(
        assets / "toon.vrm.meta",
        ReadTestData("Toon/toon_alpha.vrm.meta") +
            "  vrmMaterialOverrides:\n  - materialIndex: 0\n    values:\n      baseColorTexture: {fileID: 0, guid: " +
            std::string(OVERRIDE_IMAGE_GUID) + ", type: 3}\n");
    WriteFile(assets / "override.dds", MakeDds(4, 2));
    WriteFile(assets / "override.dds.meta", MakeMeta(OVERRIDE_IMAGE_GUID));
    WriteFile(assets / "moved" / "override.dds", MakeDds(8, 8));
    fixture.registry.Scan(fixture.directory.GetPath());
    fixture.SetMaterials();
    const AssetRef image = MakeRef(IMAGE_GUID);
    const AssetRef lookup = MakeRef(LOOKUP_IMAGE_GUID);
    const AssetRef vrm_mesh = MakeRef(VRM_GUID, MESH_FILE_ID);
    const std::array references{MakeRef(MATERIAL_GUID), MakeRef(LOOKUP_PROFILE_GUID), vrm_mesh};

    // ワーカーを全部止めてから頼む。読み込みは、表を読み直したあとに始まる。
    const uint32_t worker_count = fixture.scheduler->GetWorkerCount();
    std::latch release(1);
    std::atomic<uint32_t> blocked_count = 0;
    std::atomic<uint32_t> released_count = 0;
    for (uint32_t index = 0; index < worker_count; ++index)
    {
        BlockWorker(&release, &blocked_count, &released_count).Forget();
    }
    const bool are_blocked = WaitForCount(blocked_count, worker_count);
    fixture.loader->Begin(references);

    // 3 枚の画像の .meta を、別の画像の隣へ移す。
    std::filesystem::rename(assets / "override.dds.meta", assets / "moved" / "override.dds.meta");
    std::filesystem::rename(assets / "known.png.meta", assets / "moved" / "image.dds.meta");
    std::filesystem::rename(assets / "lookup.dds.meta", assets / "moved" / "lookup.dds.meta");
    const bool has_changed = fixture.registry.Rescan();
    release.count_down();
    // 全部のワーカーが待ちを抜けるまで、latch を壊さない。
    const bool are_released = WaitForCount(released_count, worker_count);
    REQUIRE(are_blocked);
    REQUIRE(are_released);
    CHECK(has_changed);
    // 今の表は、移した先を指す。
    REQUIRE(fixture.registry.FindPath(IMAGE_GUID) == std::string_view("Assets/moved/image.dds"));

    (void)fixture.RunUntil(1.0f);
    REQUIRE(fixture.loader->GetProgress() == 1.0f);
    fixture.loader->Commit();
    // どちらも、頼んだときの表のパスで読む。
    const auto image_info = fixture.materials->GetTextureInfo(image, true);
    REQUIRE(image_info.has_value());
    CHECK(image_info->width == 2);
    const auto lookup_info = fixture.materials->GetTextureInfo(lookup, false);
    REQUIRE(lookup_info.has_value());
    CHECK(lookup_info->width == 4);
    const auto vrm = fixture.models->FindMesh(vrm_mesh);
    REQUIRE(vrm.has_value());
    const auto& vrm_textures = fixture.models->GetModel(vrm->model).textures;
    CHECK(std::ranges::count(vrm_textures, std::string("Assets/override.dds"), &SDEngine::Asset::TextureRef::name) ==
          1);
    CHECK(std::ranges::count(vrm_textures, std::string("Assets/moved/override.dds"),
                             &SDEngine::Asset::TextureRef::name) == 0);
    CHECK(fixture.models->GetFileReadCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: a broken embedded image reports its errors once")
{
    LoaderFixture fixture;
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    // メッシュは読めて、埋め込みの画像だけが PNG ではないモデル。
    WriteFile(assets / "embedded.gltf", MakeGltf(3, 3, 1, "PNG ではない"));
    WriteFile(assets / "embedded.gltf.meta", MakeModelMeta(BROKEN_MODEL_GUID));
    fixture.registry.Scan(fixture.directory.GetPath());
    fixture.SetMaterials();
    const AssetRef model = MakeRef(BROKEN_MODEL_GUID, MESH_FILE_ID);
    const std::array references{model};
    const ErrorLines errors;

    fixture.loader->Begin(references);
    (void)fixture.RunUntil(1.0f);
    REQUIRE(fixture.loader->GetProgress() == 1.0f);
    // ワーカーと SceneAssetLoader は、エラーを出さない。出すのは、受け取った表。
    CHECK(errors.messages.empty());
    fixture.loader->Commit();
    for (uint32_t i = 0; i < 2; ++i)
    {
        REQUIRE(fixture.frames->BeginFrame().has_value());
        (void)fixture.models->FindMesh(model);
        (void)fixture.models->UploadPending(*fixture.uploader);
        REQUIRE(fixture.frames->EndFrame().has_value());
    }
    REQUIRE(errors.messages.size() == 2);
    CHECK(errors.messages[0].find("テクスチャを読めない（0x") != std::string::npos);
    CHECK(errors.messages[0].ends_with(": #embedded:0"));
    CHECK(errors.messages[1].find("Assets/embedded.gltf を GPU に載せられない: 0x") != std::string::npos);
    CHECK(fixture.models->GetFileReadCount() == 0);
}

namespace
{
    constexpr std::string_view FLOOR_GUID = "f1000000000000000000000000000001";
    constexpr const char* FLOOR_PATH = "Assets/floor.gltf";
    constexpr SDEngine::Vector3 ONE{1.0f, 1.0f, 1.0f};

    // 一辺 10 の水平な四角（三角形 2 枚）のメッシュ（名前は tri）を、埋め込みのバッファで持つ glTF。
    // MakeGltf の三角形はつぶれていて、物理の形を作れないので、別に作る。
    [[nodiscard]] std::string MakeFloorGltf(float height = 0.0f)
    {
        const std::array<float, 12> positions = {-5.0f, height, 5.0f,  5.0f,  height, 5.0f,
                                                 5.0f,  height, -5.0f, -5.0f, height, -5.0f};
        const std::array<uint16_t, 6> indices = {0, 1, 2, 0, 2, 3};
        std::vector<uint8_t> buffer(sizeof(positions) + sizeof(indices));
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        std::memcpy(buffer.data() + sizeof(positions), indices.data(), sizeof(indices));
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"n","mesh":0}],)"
               R"("meshes":[{"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],)"
               R"("materials":[{"name":"paint"}],)"
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3",)" +
               std::format(R"("min":[-5,{0},-5],"max":[5,{0},5]}},)", height) +
               R"({"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},)"
               R"({"buffer":0,"byteOffset":48,"byteLength":12}],)"
               R"("buffers":[{"byteLength":60,"uri":"data:application/octet-stream;base64,)" +
               Base64(buffer) + R"("}]})";
    }

    void WriteFloor(LoaderFixture& fixture)
    {
        const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
        WriteFile(assets / "floor.gltf", MakeFloorGltf());
        WriteFile(assets / "floor.gltf.meta", MakeModelMeta(FLOOR_GUID));
        fixture.registry.Scan(fixture.directory.GetPath());
    }
}

TEST_CASE("scene asset loader: a mesh collider model is not read on the main thread")
{
    LoaderFixture fixture;
    WriteFloor(fixture);
    fixture.SetMaterials();
    SDEngine::PhysicsMeshLibrary physics(fixture.registry, fixture.directory.GetPath());
    physics.SetModels(fixture.models.get());
    const AssetRef mesh = MakeRef(FLOOR_GUID, MESH_FILE_ID);
    // 描画の部品が無く、Mesh Collider だけが指すモデル。
    SDEngine::Scene::Scene scene;
    const auto entity = scene.CreateEntity(SDEngine::Tests::TestGuid(301));
    REQUIRE(entity.has_value());
    entity->Add<SDEngine::Scene::MeshCollider>({.mesh = mesh});
    const std::vector<AssetRef> references = SDEngine::Scene::CollectAssetReferences(scene);
    REQUIRE(std::ranges::find(references, mesh) != references.end());

    fixture.loader->Begin(references);
    REQUIRE(fixture.loader->IsActive());
    (void)fixture.RunUntil(1.0f);
    fixture.loader->Commit();

    const auto shape = physics.Find(mesh, false, ONE);
    CHECK(shape != nullptr);
    CHECK(physics.Find(mesh, true, ONE) != nullptr);
    CHECK(physics.GetFileReadCount() == 0);
    CHECK(fixture.models->GetFileReadCount() == 0);

    // シーンを閉じて描画のモデルを捨てても、形は自分の写しから作れる。
    REQUIRE(fixture.frames->BeginFrame().has_value());
    CHECK(fixture.models->ReleaseUnused({}, *fixture.uploader) == 1);
    REQUIRE(fixture.frames->EndFrame().has_value());
    CHECK(physics.Find(mesh, false, SDEngine::Vector3{2.0f, 1.0f, 2.0f}) != nullptr);
    CHECK(physics.GetFileReadCount() == 0);
    fixture.CollectAll();
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: a model drawn and used as a collider is read once")
{
    LoaderFixture fixture;
    WriteFloor(fixture);
    SDEngine::PhysicsMeshLibrary physics(fixture.registry, fixture.directory.GetPath());
    physics.SetModels(fixture.models.get());
    const AssetRef mesh = MakeRef(FLOOR_GUID, MESH_FILE_ID);

    // 裏で読まない読み込み。描画が先に読んだモデルを、物理が読み直さない。
    REQUIRE(fixture.models->FindMesh(mesh).has_value());
    CHECK(physics.Find(mesh, false, ONE) != nullptr);
    CHECK(fixture.models->GetFileReadCount() == 1);
    CHECK(physics.GetFileReadCount() == 0);
    CHECK(fixture.models->FindLoadedByPath(FLOOR_PATH) != nullptr);

    // 描画が読んでいないモデルは、物理が自分で読む。
    SDEngine::PhysicsMeshLibrary alone(fixture.registry, fixture.directory.GetPath());
    CHECK(alone.Find(mesh, false, ONE) != nullptr);
    CHECK(alone.GetFileReadCount() == 1);
}

namespace
{
    constexpr std::string_view SIGN_GUID = "f1000000000000000000000000000002";

    // 形の高さ。形が無ければ、ありえない値。
    [[nodiscard]] float HeightOf(const std::shared_ptr<const SDEngine::Physics::MeshShape>& shape)
    {
        return shape ? shape->GetBounds().max.y : -1000.0f;
    }
}

TEST_CASE("scene asset loader: a file changed before the first collider lookup is read from the file")
{
    LoaderFixture fixture;
    WriteFloor(fixture);
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    // 変更の知らせが届いたことを知るための、物理がもう読んでいるモデル。
    WriteFile(assets / "sign.gltf", MakeFloorGltf());
    WriteFile(assets / "sign.gltf.meta", MakeModelMeta(SIGN_GUID));
    fixture.registry.Scan(fixture.directory.GetPath());
    SDEngine::PhysicsMeshLibrary physics(fixture.registry, fixture.directory.GetPath());
    physics.SetModels(fixture.models.get());
    REQUIRE(physics.StartWatching().has_value());
    const AssetRef mesh = MakeRef(FLOOR_GUID, MESH_FILE_ID);
    const AssetRef sign = MakeRef(SIGN_GUID, MESH_FILE_ID);
    REQUIRE(physics.Find(sign, false, ONE) != nullptr);
    REQUIRE(physics.GetFileReadCount() == 1);

    // 描画が読んだあとで、物理がまだ引いていないモデルのファイルが変わる。
    REQUIRE(fixture.models->FindMesh(mesh).has_value());
    WriteFile(assets / "floor.gltf", MakeFloorGltf(2.0f));
    WriteFile(assets / "sign.gltf", MakeFloorGltf(1.0f));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool is_notified = false;
    while (!is_notified && std::chrono::steady_clock::now() < deadline)
    {
        is_notified = physics.Update();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(is_notified);
    REQUIRE(HeightOf(physics.Find(sign, false, ONE)) == doctest::Approx(1.0f));

    // 描画のモデルの表は、変わる前の中身を持っている。物理は、今のファイルを読む。
    REQUIRE(fixture.models->FindLoadedByPath(FLOOR_PATH) != nullptr);
    CHECK(HeightOf(physics.Find(mesh, false, ONE)) == doctest::Approx(2.0f));
    CHECK(physics.GetFileReadCount() == 3);
}

TEST_CASE("scene asset loader: a collider model that left the registry and came back is read from the file")
{
    LoaderFixture fixture;
    WriteFloor(fixture);
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    SDEngine::PhysicsMeshLibrary physics(fixture.registry, fixture.directory.GetPath());
    physics.SetModels(fixture.models.get());
    const AssetRef mesh = MakeRef(FLOOR_GUID, MESH_FILE_ID);
    REQUIRE(fixture.models->FindMesh(mesh).has_value());
    REQUIRE(HeightOf(physics.Find(mesh, false, ONE)) == doctest::Approx(0.0f));
    REQUIRE(physics.GetFileReadCount() == 0);

    std::filesystem::remove(assets / "floor.gltf.meta");
    REQUIRE(fixture.registry.Rescan());
    CHECK(physics.Update());
    CHECK(physics.Find(mesh, false, ONE) == nullptr);

    // 同じパスに、中身を替えて戻る。描画のモデルの表は、前の中身のまま。
    WriteFile(assets / "floor.gltf", MakeFloorGltf(2.0f));
    WriteFile(assets / "floor.gltf.meta", MakeModelMeta(FLOOR_GUID));
    REQUIRE(fixture.registry.Rescan());
    CHECK(physics.Update());
    REQUIRE(fixture.models->FindLoadedByPath(FLOOR_PATH) != nullptr);
    CHECK(HeightOf(physics.Find(mesh, false, ONE)) == doctest::Approx(2.0f));
    CHECK(physics.GetFileReadCount() == 1);
}

namespace
{
    [[nodiscard]] SDEngine::Scene::MeshShapeRequest MakeShapeRequest(const AssetRef& mesh, bool is_convex,
                                                                     const SDEngine::Vector3& scale)
    {
        return {.mesh = mesh, .is_convex = is_convex, .scale = scale};
    }

    [[nodiscard]] uint32_t GetMainThreadCreateCount()
    {
        return SDEngine::Physics::MeshShape::GetCreateCountOnThisThread();
    }
}

TEST_CASE("scene asset loader: mesh collider shapes are created on the worker")
{
    LoaderFixture fixture;
    WriteFloor(fixture);
    fixture.SetMaterials();
    SDEngine::PhysicsMeshLibrary physics(fixture.registry, fixture.directory.GetPath());
    physics.SetModels(fixture.models.get());
    fixture.loader->SetPhysicsMeshes(&physics);
    const AssetRef mesh = MakeRef(FLOOR_GUID, MESH_FILE_ID);
    // 表の先頭は、内蔵のメッシュ。
    const AssetRef cube{.guid = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid(),
                        .file_id = SDEngine::Asset::BuiltinAssets::GetAssets().front().file_id};
    constexpr SDEngine::Vector3 WIDE{2.0f, 1.0f, 2.0f};
    const std::array references{mesh};
    const uint32_t before = GetMainThreadCreateCount();
    uint32_t expected_reads = 0;

    SUBCASE("a model that nobody has read")
    {
        const std::array shapes{MakeShapeRequest(mesh, false, ONE), MakeShapeRequest(mesh, true, ONE),
                                MakeShapeRequest(mesh, false, WIDE), MakeShapeRequest(mesh, false, ONE),
                                MakeShapeRequest(cube, true, ONE)};
        fixture.loader->Begin(references, shapes);
        (void)fixture.RunUntil(1.0f);
        fixture.loader->Commit();
        CHECK(physics.GetShapeCount() == 4);
        // 最初の刻みまで何フレーム空いても、捨てない。
        for (uint32_t i = 0; i < 5; ++i)
        {
            (void)physics.Update();
        }
        CHECK(physics.GetShapeCount() == 4);
        const auto shape = physics.Find(mesh, false, ONE);
        REQUIRE(shape != nullptr);
        CHECK_FALSE(shape->IsConvex());
        CHECK(shape->GetBounds().max.x == doctest::Approx(5.0f));
        CHECK(physics.Find(mesh, true, ONE) != nullptr);
        const auto wide = physics.Find(mesh, false, WIDE);
        REQUIRE(wide != nullptr);
        CHECK(wide->GetBounds().max.x == doctest::Approx(10.0f));
        CHECK(physics.Find(cube, true, ONE) != nullptr);
        CHECK(GetMainThreadCreateCount() == before);

        // 引かれたあとは、ほかの形と同じ。体が持っている形だけが残る。
        (void)physics.Update();
        CHECK(physics.Update());
        CHECK(physics.GetShapeCount() == 2);
    }
    SUBCASE("a model that is already drawn and used by the current scene")
    {
        REQUIRE(fixture.models->FindMesh(mesh).has_value());
        auto current = physics.Find(mesh, false, ONE);
        REQUIRE(current != nullptr);
        const uint32_t after_current = GetMainThreadCreateCount();
        const auto* const address = current.get();
        const std::array shapes{MakeShapeRequest(mesh, false, ONE), MakeShapeRequest(mesh, true, ONE)};
        fixture.loader->Begin(references, shapes);
        REQUIRE(fixture.loader->IsActive());
        // 今のシーンの体が先に消えても、次のシーンが使う形は残る。
        current.reset();
        (void)physics.Update();
        (void)physics.Update();
        (void)fixture.RunUntil(1.0f);
        fixture.loader->Commit();
        (void)physics.Update();
        (void)physics.Update();
        CHECK(physics.Find(mesh, false, ONE).get() == address);
        CHECK(physics.Find(mesh, true, ONE) != nullptr);
        CHECK(GetMainThreadCreateCount() == after_current);
    }
    SUBCASE("a canceled load keeps nothing")
    {
        const std::array shapes{MakeShapeRequest(mesh, false, ONE)};
        fixture.loader->Begin(references, shapes);
        fixture.loader->Cancel();
        CHECK(physics.GetShapeCount() == 0);
        fixture.loader->Begin(references, shapes);
        (void)fixture.RunUntil(1.0f);
        fixture.loader->Cancel();
        CHECK(physics.GetShapeCount() == 0);
        CHECK(GetMainThreadCreateCount() == before);
    }
    SUBCASE("a commit before the worker ends leaves the shape to the first lookup")
    {
        const std::array shapes{MakeShapeRequest(mesh, false, ONE)};
        fixture.loader->Begin(references, shapes);
        fixture.loader->Commit();
        CHECK(physics.GetShapeCount() == 0);
        // モデルも届いていないので、引いたときに読む。
        expected_reads = 1;
        CHECK(physics.Find(mesh, false, ONE) != nullptr);
    }
    SUBCASE("the next load does not drop the shapes that wait for the first step")
    {
        const std::array first{MakeShapeRequest(mesh, false, ONE)};
        fixture.loader->Begin(references, first);
        (void)fixture.RunUntil(1.0f);
        fixture.loader->Commit();
        (void)physics.Update();
        const std::array second{MakeShapeRequest(mesh, true, ONE)};
        fixture.loader->Begin(references, second);
        (void)physics.Update();
        (void)physics.Update();
        CHECK(physics.Find(mesh, false, ONE) != nullptr);
        (void)fixture.RunUntil(1.0f);
        fixture.loader->Commit();
        CHECK(physics.Find(mesh, true, ONE) != nullptr);
        CHECK(GetMainThreadCreateCount() == before);
    }
    SUBCASE("shapes that nobody looks up are dropped after a physics step")
    {
        const std::array shapes{MakeShapeRequest(mesh, false, ONE)};
        fixture.loader->Begin(references, shapes);
        (void)fixture.RunUntil(1.0f);
        fixture.loader->Commit();
        (void)physics.Update();
        (void)physics.Update();
        CHECK(physics.GetShapeCount() == 1);
        physics.EndStep();
        (void)physics.Update();
        (void)physics.Update();
        CHECK(physics.GetShapeCount() == 0);
    }
    CHECK(physics.GetFileReadCount() == expected_reads);
    fixture.CollectAll();
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("scene asset loader: a collider shape made from an old file is not used")
{
    LoaderFixture fixture;
    WriteFloor(fixture);
    fixture.SetMaterials();
    SDEngine::PhysicsMeshLibrary physics(fixture.registry, fixture.directory.GetPath());
    physics.SetModels(fixture.models.get());
    fixture.loader->SetPhysicsMeshes(&physics);
    const AssetRef mesh = MakeRef(FLOOR_GUID, MESH_FILE_ID);
    REQUIRE(physics.Find(mesh, true, ONE) != nullptr);
    const std::array references{mesh};
    const std::array shapes{MakeShapeRequest(mesh, false, ONE)};
    fixture.loader->Begin(references, shapes);
    (void)fixture.RunUntil(1.0f);

    // 形ができてから Commit までに、モデルが読み直される。
    const std::filesystem::path assets = fixture.directory.GetPath() / "Assets";
    std::filesystem::remove(assets / "floor.gltf.meta");
    REQUIRE(fixture.registry.Rescan());
    CHECK(physics.Update());
    WriteFile(assets / "floor.gltf", MakeFloorGltf(2.0f));
    WriteFile(assets / "floor.gltf.meta", MakeModelMeta(FLOOR_GUID));
    REQUIRE(fixture.registry.Rescan());
    CHECK(physics.Update());

    fixture.loader->Commit();
    CHECK(physics.GetShapeCount() == 0);
    CHECK(HeightOf(physics.Find(mesh, false, ONE)) == doctest::Approx(2.0f));
}
