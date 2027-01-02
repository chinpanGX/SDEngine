#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/AllocationCounter.h"
#include "Common/GpuTestContext.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ColorLookup.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/SceneAssetLoader.h"
#include "Runtime/UnusedAssetRelease.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Particles/ParticleSystemRenderer.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SceneWriter.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/Volume.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::AssetRef;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::TestGuid;

    constexpr int64_t MESH_FILE_ID = 4300000;
    constexpr std::string_view ONLY_A = "a1a10000000000000000000000000001";
    constexpr std::string_view ONLY_B = "a1a10000000000000000000000000002";
    constexpr std::string_view SHARED = "a1a10000000000000000000000000003";
    constexpr std::string_view KEPT = "a1a10000000000000000000000000004";
    constexpr std::string_view ONLY_INACTIVE = "a1a10000000000000000000000000005";
    // 画像つきのモデル（樽）の写しと、画像を 1 枚使う .mat。A 用と B 用。
    constexpr std::string_view BARREL_A = "a1a1000000000000000000000000000a";
    constexpr std::string_view BARREL_B = "a1a1000000000000000000000000000b";
    constexpr std::string_view MATERIAL_A = "a1a100000000000000000000000000a1";
    constexpr std::string_view MATERIAL_B = "a1a100000000000000000000000000b1";
    constexpr std::string_view IMAGE_A = "a1a100000000000000000000000000a2";
    constexpr std::string_view IMAGE_B = "a1a100000000000000000000000000b2";
    // A と B の別の .mat（SHARED_MATERIAL_A、SHARED_MATERIAL_B）が使う 1 枚の画像。
    constexpr std::string_view IMAGE_SHARED = "a1a100000000000000000000000000c2";
    constexpr std::string_view SHARED_MATERIAL_A = "a1a100000000000000000000000000c1";
    constexpr std::string_view SHARED_MATERIAL_B = "a1a100000000000000000000000000c3";
    // B だけが使う画像: Image、World Space の Image、粒の .mat、無効の Volume の Color Lookup、既定の Profile の Dirt。
    constexpr std::string_view IMAGE_UI = "a1a100000000000000000000000000d1";
    constexpr std::string_view IMAGE_WORLD = "a1a100000000000000000000000000d2";
    constexpr std::string_view IMAGE_PARTICLE = "a1a100000000000000000000000000d3";
    constexpr std::string_view IMAGE_LOOKUP = "a1a100000000000000000000000000d4";
    constexpr std::string_view IMAGE_DIRT = "a1a100000000000000000000000000d5";
    constexpr std::string_view PARTICLE_MATERIAL = "a1a100000000000000000000000000d6";
    // テストデータの Toon/toon_alpha.vrm の GUID。
    constexpr std::string_view VRM_GUID = "5a1e7c0d3b6f4e2a8c9d1f0b2a3c4d5e";
    constexpr int64_t MATERIAL_FILE_ID = 2100000;
    constexpr uint32_t B_IMAGE = 204;
    constexpr uint32_t FRAME_LIMIT = 200000;

    // シーン A のエンティティ（only_a、shared、kept の順）と、B のエンティティ（only_b、shared）。
    constexpr uint32_t A_ONLY = 101;
    constexpr uint32_t A_SHARED = 102;
    constexpr uint32_t A_KEPT = 103;
    constexpr uint32_t B_ONLY = 201;
    constexpr uint32_t B_SHARED = 202;
    constexpr uint32_t B_EXTRA = 203;

    std::string Base64(const std::vector<uint8_t>& bytes)
    {
        constexpr std::string_view TABLE = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string text;
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            const uint32_t value = (static_cast<uint32_t>(bytes[i]) << 16) |
                                   (i + 1 < bytes.size() ? static_cast<uint32_t>(bytes[i + 1]) << 8 : 0u) |
                                   (i + 2 < bytes.size() ? static_cast<uint32_t>(bytes[i + 2]) : 0u);
            text += TABLE[(value >> 18) & 63];
            text += TABLE[(value >> 12) & 63];
            text += i + 1 < bytes.size() ? TABLE[(value >> 6) & 63] : '=';
            text += i + 2 < bytes.size() ? TABLE[value & 63] : '=';
        }
        return text;
    }

    // 三角形 1 つのメッシュ（tri）と、マテリアル 1 つ（paint）を、埋め込みのバッファで持つ glTF。
    std::string MakeGltf()
    {
        std::vector<uint8_t> buffer(44, 0);
        const std::array<float, 9> positions = {0, 0, 1, 1, 0, 1, 0, 1, 1};
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        const std::array<uint16_t, 3> indices = {0, 1, 2};
        std::memcpy(buffer.data() + 36, indices.data(), sizeof(indices));
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"n","mesh":0}],)"
               R"("meshes":[{"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],)"
               R"("materials":[{"name":"paint"}],)"
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,1],"max":[1,1,1]},)"
               R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],)"
               R"("buffers":[{"byteLength":44,"uri":"data:application/octet-stream;base64,)" +
               Base64(buffer) + R"("}]})";
    }

    void WriteFile(const std::filesystem::path& path, const std::string& text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary);
        stream << text;
    }

    std::string ReadFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        REQUIRE(stream.is_open());
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    std::string ReplaceAll(std::string text, std::string_view from, std::string_view to)
    {
        for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
        {
            text.replace(at, from.size(), to);
        }
        return text;
    }

    std::string MakeMeta(std::string_view guid)
    {
        return "fileFormatVersion: 2\nguid: " + std::string(guid) + "\n";
    }

    // 樽（画像つきの glTF）を directory に写し、GUID を guid にする。
    void WriteBarrel(const std::filesystem::path& directory, std::string_view guid)
    {
        std::filesystem::create_directories(directory);
        for (const char* name : {"barrel.gltf", "barrel.bin", "hexagons_medieval.png"})
        {
            std::filesystem::copy_file(SDEngine::Tests::TestDataPath(std::string("Placement/") + name),
                                       directory / name);
        }
        WriteFile(directory / "barrel.gltf.meta",
                  ReplaceAll(ReadFile(SDEngine::Tests::TestDataPath("Placement/barrel.gltf.meta")),
                             "b4a11e10000000000000000000000001", guid));
    }

    void WriteImage(const std::filesystem::path& assets, std::string_view name, std::string_view guid)
    {
        const std::string image = std::string(name) + ".png";
        std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Textures/known_2x2.png"), assets / image);
        WriteFile(assets / (image + ".meta"), MakeMeta(guid));
    }

    // 画像 1 枚（Base Map）を使う .mat を書く。source は、元にするテストデータの .mat。
    void WriteMaterial(const std::filesystem::path& assets, std::string_view name, std::string_view material_guid,
                       std::string_view image_guid, std::string_view source = "Material/known_lit.mat")
    {
        WriteFile(assets / (std::string(name) + ".mat"), ReplaceAll(ReadFile(SDEngine::Tests::TestDataPath(source)),
                                                                    "7f1a0000000000000000000000000001", image_guid));
        WriteFile(assets / (std::string(name) + ".mat.meta"), MakeMeta(material_guid));
    }

    void WriteVrm(const std::filesystem::path& assets)
    {
        std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Toon/toon_alpha.vrm"), assets / "toon.vrm");
        std::filesystem::copy_file(SDEngine::Tests::TestDataPath("Toon/toon_alpha.vrm.meta"), assets / "toon.vrm.meta");
    }

    AssetRef TextureRef(std::string_view guid)
    {
        return {.guid = *SDEngine::Guid::Parse(guid)};
    }

    // parent の子に、sprite を描く Image を作る。
    void AddImage(SDEngine::Scene::Scene& scene, uint32_t id, SDEngine::Scene::Entity parent, std::string_view sprite)
    {
        SDEngine::Scene::Entity entity = *scene.CreateEntity(TestGuid(id));
        entity.Add(SDEngine::Scene::EntityInfo{});
        entity.Add(SDEngine::Scene::Transform{});
        REQUIRE(scene.SetParent(entity, parent, 0).has_value());
        entity.Add(SDEngine::Scene::RectTransform{.size_delta = {10.0f, 10.0f}});
        entity.Add(SDEngine::Scene::Image{.sprite = TextureRef(sprite)});
    }

    AssetRef MaterialRef(std::string_view guid)
    {
        return {.guid = *SDEngine::Guid::Parse(guid), .file_id = MATERIAL_FILE_ID};
    }

    AssetRef MeshRef(std::string_view guid)
    {
        return {.guid = *SDEngine::Guid::Parse(guid), .file_id = MESH_FILE_ID};
    }

    void AddMesh(SDEngine::Scene::Scene& scene, uint32_t id, std::string_view guid)
    {
        SDEngine::Scene::Entity entity = *scene.FindEntity(TestGuid(id));
        entity.Add<SDEngine::Scene::MeshFilter>(SDEngine::Scene::MeshFilter{.mesh = MeshRef(guid)});
        entity.Add<SDEngine::Scene::MeshRenderer>(SDEngine::Scene::MeshRenderer{});
    }

    // Render の警告を数える。
    class RenderWarnings
    {
      public:
        RenderWarnings()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category == "Render" && entry.level == SDEngine::LogLevel::Warning)
                {
                    ++this->count;
                }
            });
        }
        ~RenderWarnings()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
        RenderWarnings(const RenderWarnings&) = delete;
        RenderWarnings& operator=(const RenderWarnings&) = delete;
        uint32_t count = 0;

      private:
        SDEngine::LogSinkHandle handle = 0;
    };

    struct ReleaseSetup
    {
        // シーンの YAML を書く前に、部品を足す。
        std::function<void(SDEngine::Scene::Scene&)> configure_a;
        std::function<void(SDEngine::Scene::Scene&)> configure_b;
        // AssetRegistry が見る前に、Assets にファイルを足す。
        std::function<void(const std::filesystem::path&)> write_assets;
    };

    // 4 つのモデルを持つ一時のプロジェクトと、シーン A、B。ランタイムと同じ SystemRunner で回し、抽出のあとに
    // UnusedAssetRelease::Update を呼ぶ。
    struct ReleaseFixture
    {
        explicit ReleaseFixture(const ReleaseSetup& setup = {})
            : frames(*Rhi::FrameResources::Create(gpu.GetDevice())), textures(gpu.GetDevice(), gpu.GetHeap(), *frames),
              uploader(gpu.GetDevice(), gpu.GetHeap(), *frames, textures)
        {
            const std::filesystem::path assets = this->directory.GetPath() / "Assets";
            for (const auto& [name, guid] : {std::pair{"only_a", ONLY_A}, std::pair{"only_b", ONLY_B},
                                             std::pair{"shared", SHARED}, std::pair{"kept", KEPT}})
            {
                WriteFile(assets / (std::string(name) + ".gltf"), MakeGltf());
                WriteFile(assets / (std::string(name) + ".gltf.meta"),
                          "fileFormatVersion: 2\nguid: " + std::string(guid) +
                              "\nModelImporter:\n  subAssets:\n  - type: Mesh\n    name: tri\n    fileID: 4300000\n"
                              "  - type: Material\n    name: paint\n    fileID: 2100000\n");
            }
            if (setup.write_assets)
            {
                setup.write_assets(assets);
            }
            this->registry.Scan(this->directory.GetPath());
            auto created_materials = SDEngine::RenderPipeline::MaterialCache::Create(this->textures, this->registry,
                                                                                     this->directory.GetPath());
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            this->particle_materials = std::make_unique<SDEngine::RenderPipeline::ParticleMaterialCache>(
                *this->materials, this->registry, this->directory.GetPath());
            this->models = std::make_unique<SDEngine::ModelLibrary>(this->registry, this->directory.GetPath());
            auto& context = SDEngine::GetRenderExtractContext();
            context.models = this->models.get();
            context.volume_profiles = nullptr;
            context.selection.clear();
            context.scene = {};

            const std::array<SwitchEntity, 3> a = {
                {{.id = A_ONLY, .name = "OnlyA"}, {.id = A_SHARED, .name = "Shared"}, {.id = A_KEPT, .name = "Kept"}}};
            const std::array<SwitchEntity, 3> b = {{{.id = B_ONLY, .name = "OnlyB"},
                                                    {.id = B_SHARED, .name = "Shared"},
                                                    {.id = B_EXTRA, .name = "Extra"}}};
            this->scenes.AddScene("A", SDEngine::Tests::MakeSceneYaml(a, {}, [&setup](SDEngine::Scene::Scene& scene) {
                                      AddMesh(scene, A_ONLY, ONLY_A);
                                      AddMesh(scene, A_SHARED, SHARED);
                                      AddMesh(scene, A_KEPT, KEPT);
                                      if (setup.configure_a)
                                      {
                                          setup.configure_a(scene);
                                      }
                                  }));
            this->scenes.AddScene("B", SDEngine::Tests::MakeSceneYaml(b, {}, [&setup](SDEngine::Scene::Scene& scene) {
                                      AddMesh(scene, B_ONLY, ONLY_B);
                                      AddMesh(scene, B_SHARED, SHARED);
                                      if (setup.configure_b)
                                      {
                                          setup.configure_b(scene);
                                      }
                                  }));
            this->scenes.Start("A");
            // 残す印は、再生中にだけ付けられる。印が付くのは、次のフレームの先頭。
            this->scenes.RunFrame();
            this->scenes.manager.DontDestroyOnLoad(TestGuid(A_KEPT));
        }
        ~ReleaseFixture()
        {
            auto& context = SDEngine::GetRenderExtractContext();
            context.models = nullptr;
            context.volume_profiles = nullptr;
            context.scene = {};
            (void)this->frames->WaitIdle();
            this->models->ReleaseAll(this->uploader);
        }
        ReleaseFixture(const ReleaseFixture&) = delete;
        ReleaseFixture& operator=(const ReleaseFixture&) = delete;

        // 抽出のあとの Update だけ。
        bool Update()
        {
            return this->release.Update(this->scenes.manager, this->scenes.scene, SDEngine::GetRenderExtractContext(),
                                        {.models = *this->models, .uploader = this->uploader});
        }
        // 1 フレーム: システムを回して抽出し、Update を呼ぶ。
        bool Frame()
        {
            this->scenes.RunFrame();
            return this->Update();
        }
        // 描画の記録と同じ順の 1 フレーム。材質と画像も捨てる。loader があれば、裏で読んだ物を受け取る。
        bool Record(SDEngine::SceneAssetLoader* loader = nullptr)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures.Collect();
            this->uploader.Collect();
            if (loader != nullptr)
            {
                (void)loader->Update();
            }
            const bool released =
                this->release.Update(this->scenes.manager, this->scenes.scene, SDEngine::GetRenderExtractContext(),
                                     {.models = *this->models,
                                      .uploader = this->uploader,
                                      .materials = this->materials.get(),
                                      .particle_materials = this->particle_materials.get(),
                                      .default_profile = this->default_profile});
            CHECK(this->models->UploadPending(this->uploader).has_value());
            REQUIRE(this->frames->EndFrame().has_value());
            return released;
        }
        // システムを回して抽出し、Record を呼ぶ。
        bool DrawFrame(SDEngine::SceneAssetLoader* loader = nullptr)
        {
            this->scenes.RunFrame();
            return this->Record(loader);
        }
        // 材質と画像を引く処理は、フレームの記録の中で呼ぶ（画像を送るため）。
        void InFrame(const std::function<void()>& body)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            body();
            REQUIRE(this->frames->EndFrame().has_value());
        }
        // GPU が終わるのを待って、解放の列を空にする。
        void CollectAll()
        {
            REQUIRE(this->frames->WaitIdle().has_value());
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures.Collect();
            this->uploader.Collect();
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }
        // 描画の側と同じに、まだ載せていないモデルを載せる。
        void UploadPending()
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            CHECK(this->models->UploadPending(this->uploader).has_value());
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }
        [[nodiscard]] uint32_t IndexOf(std::string_view guid) const
        {
            const auto index = this->models->FindLoadedModel(MeshRef(guid));
            REQUIRE(index.has_value());
            return *index;
        }

        SDEngine::Tests::GpuTestContext gpu;
        std::unique_ptr<Rhi::FrameResources> frames;
        SDEngine::RenderPipeline::TextureUploader textures;
        SDEngine::RenderPipeline::ModelUploader uploader;
        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        std::unique_ptr<SDEngine::RenderPipeline::MaterialCache> materials;
        std::unique_ptr<SDEngine::RenderPipeline::ParticleMaterialCache> particle_materials;
        std::unique_ptr<SDEngine::ModelLibrary> models;
        const SDEngine::RenderPipeline::VolumeProfile* default_profile = nullptr;
        SDEngine::Tests::SceneSwitchFixture scenes{true};
        SDEngine::UnusedAssetRelease release;
    };
}

TEST_CASE("unused assets: only the models of the old scene are released")
{
    ReleaseFixture fixture;
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        (void)fixture.Frame();
    }
    const uint32_t only_a = fixture.IndexOf(ONLY_A);
    const uint32_t shared = fixture.IndexOf(SHARED);
    const uint32_t kept = fixture.IndexOf(KEPT);
    CHECK(fixture.models->IsLoaded(only_a));
    const uint32_t reads = fixture.models->GetFileReadCount();

    fixture.scenes.manager.LoadScene("B");
    CHECK(fixture.Frame());

    CHECK_FALSE(fixture.models->IsLoaded(only_a));
    CHECK(fixture.models->IsLoaded(shared));
    CHECK(fixture.models->IsLoaded(kept));
    CHECK(fixture.models->IsLoaded(fixture.IndexOf(ONLY_B)));
    // 読んだのは only_b だけ。shared と kept は読み直していない。
    CHECK(fixture.models->GetFileReadCount() == reads + 1);
    // 捨てるのは、切り替えたフレームの 1 回だけ。
    CHECK_FALSE(fixture.Frame());
}

TEST_CASE("unused assets: adding and unloading release nothing")
{
    ReleaseFixture fixture;
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        (void)fixture.Frame();
    }
    SDEngine::Scene::SceneManager& manager = fixture.scenes.manager;

    manager.LoadScene("B", SDEngine::Scene::LoadSceneMode::Additive);
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        CHECK_FALSE(fixture.Frame());
    }
    const uint32_t only_b = fixture.IndexOf(ONLY_B);
    CHECK(fixture.models->IsLoaded(only_b));
    REQUIRE(manager.GetSceneCount() == 2);

    const SDEngine::Scene::SceneInfo added = *manager.GetSceneAt(1);
    CHECK(manager.UnloadSceneAsync(fixture.scenes.scene, added) != nullptr);
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        CHECK_FALSE(fixture.Frame());
    }
    CHECK(manager.GetSceneCount() == 1);
    // 使わないモデルは、次の重ねない切り替えまで残る。
    CHECK(fixture.models->IsLoaded(only_b));

    manager.LoadScene("A");
    CHECK(fixture.Frame());
    CHECK_FALSE(fixture.models->IsLoaded(only_b));
}

TEST_CASE("unused assets: inactive and disabled users keep a model")
{
    std::function<void(SDEngine::Scene::Scene&)> configure;
    SUBCASE("an inactive entity")
    {
        configure = [](SDEngine::Scene::Scene& scene) {
            AddMesh(scene, B_EXTRA, ONLY_A);
            scene.FindEntity(TestGuid(B_EXTRA))->Get<SDEngine::Scene::EntityInfo>().is_active = false;
        };
    }
    SUBCASE("a disabled MeshRenderer")
    {
        configure = [](SDEngine::Scene::Scene& scene) {
            SDEngine::Scene::Entity entity = *scene.FindEntity(TestGuid(B_EXTRA));
            entity.Add<SDEngine::Scene::MeshFilter>(SDEngine::Scene::MeshFilter{.mesh = MeshRef(ONLY_A)});
            entity.Add<SDEngine::Scene::MeshRenderer>(SDEngine::Scene::MeshRenderer{.enabled = false});
        };
    }
    ReleaseFixture fixture({.configure_b = configure});
    (void)fixture.Frame();
    const uint32_t only_a = fixture.IndexOf(ONLY_A);

    fixture.scenes.manager.LoadScene("B");
    CHECK(fixture.Frame());
    CHECK(fixture.models->IsLoaded(only_a));
}

TEST_CASE("unused assets: stopping lets the edited scene load again")
{
    ReleaseFixture fixture;
    (void)fixture.Frame();
    const uint32_t only_a = fixture.IndexOf(ONLY_A);
    fixture.scenes.manager.LoadScene("B");
    CHECK(fixture.Frame());
    REQUIRE_FALSE(fixture.models->IsLoaded(only_a));

    // 止めても、切り替えの回数は変わらないので、捨てない。
    RenderWarnings warnings;
    fixture.scenes.controller.SetState(SDEngine::Scene::PlayState::Stopped);
    const uint32_t only_b = fixture.IndexOf(ONLY_B);
    CHECK_FALSE(fixture.Frame());
    CHECK(fixture.models->IsLoaded(only_b));

    // 編集中のシーンの抽出が、捨てたモデルを引く。
    const auto found = fixture.models->FindMesh(MeshRef(ONLY_A));
    REQUIRE(found.has_value());
    CHECK(found->model == only_a);
    CHECK(fixture.models->IsLoaded(only_a));
    CHECK(fixture.models->GetModel(only_a).meshes.size() == 1);
    CHECK(warnings.count == 0);
}

TEST_CASE("unused assets: a released model is not uploaded empty")
{
    ReleaseFixture fixture;
    (void)fixture.Frame();
    fixture.UploadPending();
    const uint32_t only_a = fixture.IndexOf(ONLY_A);
    REQUIRE(fixture.models->IsUploaded(only_a));

    fixture.scenes.manager.LoadScene("B");
    CHECK(fixture.Frame());
    for (uint32_t pass = 0; pass < 2; ++pass)
    {
        fixture.UploadPending();
        CHECK_FALSE(fixture.models->IsUploaded(only_a));
        CHECK(fixture.models->GetGpuModels()[only_a].meshes.empty());
    }

    const auto found = fixture.models->FindMesh(MeshRef(ONLY_A));
    REQUIRE(found.has_value());
    CHECK(found->model == only_a);
    fixture.UploadPending();
    CHECK(fixture.models->IsUploaded(only_a));
    CHECK(fixture.models->GetGpuModels()[only_a].meshes.size() == 1);
    CHECK(fixture.gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("unused assets: an entity destroyed after extraction is still drawn")
{
    ReleaseFixture fixture;
    (void)fixture.Frame();
    fixture.scenes.manager.LoadScene("B");
    fixture.scenes.RunFrame();
    const uint32_t only_b = fixture.IndexOf(ONLY_B);

    // 抽出のあとに消えたエンティティは、このフレームではまだ描かれる。
    fixture.scenes.scene.DestroyEntity(*fixture.scenes.scene.FindEntity(TestGuid(B_ONLY)));
    CHECK(fixture.Update());
    CHECK(fixture.models->IsLoaded(only_b));
}

TEST_CASE("unused assets: mesh particles destroyed after extraction are still drawn")
{
    namespace Scene = SDEngine::Scene;
    // B では、A のモデルを粒だけが使う。
    ReleaseFixture fixture({.configure_b = [](Scene::Scene& scene) {
        Scene::Entity entity = *scene.FindEntity(TestGuid(B_EXTRA));
        entity.Add(Scene::ParticleSystem{.rate_over_time = {.scalar = 1000.0f}});
        entity.Add(Scene::ParticleSystemRenderer{.material = MaterialRef(PARTICLE_MATERIAL),
                                                 .render_mode = Scene::ParticleRenderMode::Mesh,
                                                 .mesh = MeshRef(ONLY_A)});
    }});
    (void)fixture.Frame();
    const uint32_t only_a = fixture.IndexOf(ONLY_A);
    fixture.scenes.manager.LoadScene("B");
    // 粒が出てから抽出するように、もう 1 フレーム回す。
    fixture.scenes.RunFrame();
    fixture.scenes.RunFrame();
    const auto& batches = SDEngine::GetRenderExtractContext().scene.particle_batches;
    REQUIRE(batches.size() == 1);
    REQUIRE(batches[0].model == only_a);

    fixture.scenes.scene.DestroyEntity(*fixture.scenes.scene.FindEntity(TestGuid(B_EXTRA)));
    CHECK(fixture.Update());
    CHECK(fixture.models->IsLoaded(only_a));
}

TEST_CASE("unused assets: a steady frame does not allocate")
{
    ReleaseFixture fixture;
    (void)fixture.Frame();
    fixture.scenes.manager.LoadScene("B");
    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        (void)fixture.Frame();
    }
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    bool released = false;
    for (uint32_t call = 0; call < 100; ++call)
    {
        released |= fixture.Update();
    }
    const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - before;
    CHECK_FALSE(released);
#ifdef NDEBUG
    CHECK(allocations == 0);
#else
    INFO("Debug でのヒープ確保: ", allocations);
#endif
}

TEST_CASE("unused assets: a model is kept while another load waits")
{
    ReleaseFixture fixture;
    (void)fixture.Frame();
    const uint32_t only_a = fixture.IndexOf(ONLY_A);

    // B に切り替えたフレームに、A を裏で頼む。有効にするのは止めておく。
    std::shared_ptr<SDEngine::Scene::SceneLoadOperation> operation;
    fixture.scenes.manager.LoadScene("B");
    fixture.scenes.on_stage[static_cast<size_t>(SDEngine::FrameTiming::Simulation)] =
        [&operation](SDEngine::Scene::SystemContext& context) {
            if (!operation)
            {
                operation = context.scene_manager->LoadSceneAsync("A");
                operation->SetSceneActivationAllowed(false);
            }
        };
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        CHECK_FALSE(fixture.Frame());
        CHECK(fixture.models->IsLoaded(only_a));
    }
    REQUIRE(operation);
    const uint32_t only_b = fixture.IndexOf(ONLY_B);
    const uint32_t reads = fixture.models->GetFileReadCount();

    // A を作ったあとに、only_b だけを捨てる。A のファイルはワーカーが読むので、掛かるフレームの数は決まらない。
    operation->SetSceneActivationAllowed(true);
    bool released = false;
    for (uint32_t frame = 0; frame < FRAME_LIMIT && !operation->IsDone(); ++frame)
    {
        released = fixture.Frame();
        std::this_thread::yield();
    }
    CHECK(released);
    CHECK(operation->IsDone());
    CHECK_FALSE(fixture.models->IsLoaded(only_b));
    CHECK(fixture.models->IsLoaded(only_a));
    CHECK(fixture.models->GetFileReadCount() == reads);
}

TEST_CASE("unused assets: a model loaded for an inactive entity is kept")
{
    ReleaseFixture fixture({.configure_b =
                                [](SDEngine::Scene::Scene& scene) {
                                    AddMesh(scene, B_EXTRA, ONLY_INACTIVE);
                                    scene.FindEntity(TestGuid(B_EXTRA))->Get<SDEngine::Scene::EntityInfo>().is_active =
                                        false;
                                },
                            .write_assets =
                                [](const std::filesystem::path& assets) {
                                    WriteFile(assets / "only_inactive.gltf", MakeGltf());
                                    WriteFile(assets / "only_inactive.gltf.meta",
                                              ReplaceAll(ReadFile(assets / "only_a.gltf.meta"), ONLY_A, ONLY_INACTIVE));
                                }});
    SDEngine::SceneAssetLoader loader(fixture.registry, fixture.directory.GetPath(), *fixture.models, fixture.textures,
                                      fixture.uploader);
    loader.SetMaterials(fixture.materials.get(), fixture.particle_materials.get());
    fixture.scenes.manager.SetAssetPreloader(&loader);
    (void)fixture.DrawFrame(&loader);
    const uint32_t only_a = fixture.IndexOf(ONLY_A);
    const uint32_t reads = fixture.models->GetFileReadCount();

    std::shared_ptr<SDEngine::Scene::SceneLoadOperation> operation;
    fixture.scenes.on_stage[static_cast<size_t>(SDEngine::FrameTiming::Simulation)] =
        [&operation](SDEngine::Scene::SystemContext& context) {
            if (!operation)
            {
                operation = context.scene_manager->LoadSceneAsync("B");
            }
        };
    bool released = false;
    for (uint32_t frame = 0; frame < FRAME_LIMIT && !(operation && operation->IsDone()); ++frame)
    {
        released = fixture.DrawFrame(&loader);
        std::this_thread::yield();
    }
    REQUIRE(operation);
    REQUIRE(operation->IsDone());
    // IsDone が真になったフレームで捨てる。
    CHECK(released);
    CHECK_FALSE(fixture.models->IsLoaded(only_a));
    // 非アクティブのエンティティだけが使うモデルは、裏で読んだまま残る。
    CHECK(fixture.models->IsKnown("Assets/only_inactive.gltf"));

    fixture.scenes.scene.FindEntity(TestGuid(B_EXTRA))->Get<SDEngine::Scene::EntityInfo>().is_active = true;
    (void)fixture.DrawFrame(&loader);
    CHECK(fixture.models->FindMesh(MeshRef(ONLY_INACTIVE)).has_value());
    CHECK(fixture.models->GetFileReadCount() == reads);
    CHECK(fixture.gpu.GetDevice().GetDebugMessageCount() == 0);
    fixture.scenes.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("unused assets: textures and materials follow their users")
{
    namespace Scene = SDEngine::Scene;
    namespace RenderPipeline = SDEngine::RenderPipeline;
    ReleaseFixture fixture(
        {.configure_a =
             [](Scene::Scene& scene) {
                 scene.FindEntity(TestGuid(A_ONLY))->Get<Scene::MeshRenderer>().materials = {MaterialRef(MATERIAL_A)};
                 scene.FindEntity(TestGuid(A_SHARED))->Get<Scene::MeshRenderer>().materials = {
                     MaterialRef(SHARED_MATERIAL_A)};
             },
         .configure_b =
             [](Scene::Scene& scene) {
                 scene.FindEntity(TestGuid(B_ONLY))->Get<Scene::MeshRenderer>().materials = {
                     MaterialRef(SHARED_MATERIAL_B)};
                 Scene::Entity canvas = *scene.FindEntity(TestGuid(B_EXTRA));
                 canvas.Add(Scene::Canvas{});
                 AddImage(scene, B_IMAGE, canvas, IMAGE_UI);
                 Scene::Entity world = *scene.CreateEntity(TestGuid(205));
                 world.Add(Scene::EntityInfo{});
                 world.Add(Scene::Transform{});
                 world.Add(Scene::Canvas{.render_mode = Scene::CanvasRenderMode::WorldSpace});
                 world.Add(Scene::RectTransform{.size_delta = {100.0f, 100.0f}});
                 AddImage(scene, 206, world, IMAGE_WORLD);
                 Scene::Entity particles = *scene.CreateEntity(TestGuid(207));
                 particles.Add(Scene::EntityInfo{});
                 particles.Add(Scene::Transform{});
                 particles.Add(Scene::ParticleSystemRenderer{.material = MaterialRef(PARTICLE_MATERIAL)});
                 Scene::Entity volume = *scene.CreateEntity(TestGuid(208));
                 volume.Add(Scene::EntityInfo{});
                 volume.Add(Scene::Transform{});
                 volume.Add(Scene::Volume{.enabled = false, .profile = "lookup"});
             },
         .write_assets =
             [](const std::filesystem::path& assets) {
                 for (const auto& [name, guid] :
                      {std::pair{"image_a", IMAGE_A}, std::pair{"image_shared", IMAGE_SHARED},
                       std::pair{"image_ui", IMAGE_UI}, std::pair{"image_world", IMAGE_WORLD},
                       std::pair{"image_particle", IMAGE_PARTICLE}, std::pair{"image_lookup", IMAGE_LOOKUP},
                       std::pair{"image_dirt", IMAGE_DIRT}})
                 {
                     WriteImage(assets, name, guid);
                 }
                 WriteMaterial(assets, "paint_a", MATERIAL_A, IMAGE_A);
                 WriteMaterial(assets, "shared_a", SHARED_MATERIAL_A, IMAGE_SHARED);
                 WriteMaterial(assets, "shared_b", SHARED_MATERIAL_B, IMAGE_SHARED);
                 WriteMaterial(assets, "sparks", PARTICLE_MATERIAL, IMAGE_PARTICLE, "Particles/unlit_alpha.mat");
             }});
    fixture.scenes.scene.SetUiScreenSize({1920, 1080});
    RenderPipeline::VolumeProfile lookup_profile;
    lookup_profile.Add<RenderPipeline::ColorLookup>().texture.value = TextureRef(IMAGE_LOOKUP);
    RenderPipeline::VolumeProfile default_profile;
    default_profile.Add<RenderPipeline::Bloom>().dirt_texture.value = TextureRef(IMAGE_DIRT);
    SDEngine::GetRenderExtractContext().volume_profiles = [&lookup_profile](std::string_view) {
        return &lookup_profile;
    };
    fixture.default_profile = &default_profile;
    (void)fixture.DrawFrame();

    // 切り替えたあとも残る画像と、読み方（sRGB か）。
    struct Kept
    {
        std::string_view guid;
        bool is_srgb = true;
        uint32_t index = 0;
    };
    std::array<Kept, 6> kept = {{{.guid = IMAGE_SHARED},
                                 {.guid = IMAGE_UI},
                                 {.guid = IMAGE_WORLD},
                                 {.guid = IMAGE_PARTICLE},
                                 {.guid = IMAGE_LOOKUP, .is_srgb = false},
                                 {.guid = IMAGE_DIRT}}};
    RenderPipeline::MaterialCache& materials = *fixture.materials;
    uint32_t white = 0;
    fixture.InFrame([&]() {
        CHECK(materials.Find(MaterialRef(MATERIAL_A)) != nullptr);
        CHECK(materials.Find(MaterialRef(SHARED_MATERIAL_A)) != nullptr);
        for (Kept& row : kept)
        {
            row.index = materials.LoadTexture(TextureRef(row.guid), row.is_srgb);
        }
        white = materials.GetWhiteTextureIndex();
    });
    REQUIRE(materials.GetTextureInfo(TextureRef(IMAGE_A), true).has_value());

    fixture.scenes.manager.LoadScene("B");
    CHECK(fixture.DrawFrame());

    // A だけの物が消える。
    CHECK_FALSE(materials.GetTextureInfo(TextureRef(IMAGE_A), true).has_value());
    CHECK_FALSE(materials.Contains(MaterialRef(MATERIAL_A)));
    CHECK_FALSE(materials.Contains(MaterialRef(SHARED_MATERIAL_A)));
    CHECK(materials.Contains(MaterialRef(SHARED_MATERIAL_B)));
    CHECK(fixture.particle_materials->Contains(MaterialRef(PARTICLE_MATERIAL)));
    const uint32_t reads = materials.GetFileReadCount();
    fixture.InFrame([&]() {
        for (const Kept& row : kept)
        {
            CAPTURE(row.guid);
            CHECK(materials.GetTextureInfo(TextureRef(row.guid), row.is_srgb).has_value());
            CHECK(materials.LoadTexture(TextureRef(row.guid), row.is_srgb) == row.index);
        }
        CHECK(materials.GetWhiteTextureIndex() == white);
    });
    CHECK(materials.GetFileReadCount() == reads);
    CHECK(fixture.gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("unused assets: a released material is read in the background again")
{
    namespace Scene = SDEngine::Scene;
    ReleaseFixture fixture(
        {.configure_b =
             [](Scene::Scene& scene) {
                 scene.FindEntity(TestGuid(B_ONLY))->Get<Scene::MeshRenderer>().materials = {MaterialRef(MATERIAL_B)};
                 Scene::Entity particles = *scene.CreateEntity(TestGuid(207));
                 particles.Add(Scene::EntityInfo{});
                 particles.Add(Scene::Transform{});
                 particles.Add(Scene::ParticleSystemRenderer{.material = MaterialRef(PARTICLE_MATERIAL)});
             },
         .write_assets =
             [](const std::filesystem::path& assets) {
                 WriteImage(assets, "image_b", IMAGE_B);
                 WriteImage(assets, "image_particle", IMAGE_PARTICLE);
                 WriteMaterial(assets, "paint_b", MATERIAL_B, IMAGE_B);
                 WriteMaterial(assets, "sparks", PARTICLE_MATERIAL, IMAGE_PARTICLE, "Particles/unlit_alpha.mat");
             }});
    SDEngine::SceneAssetLoader loader(fixture.registry, fixture.directory.GetPath(), *fixture.models, fixture.textures,
                                      fixture.uploader);
    loader.SetMaterials(fixture.materials.get(), fixture.particle_materials.get());
    fixture.scenes.manager.SetAssetPreloader(&loader);
    (void)fixture.DrawFrame(&loader);

    auto& stage = fixture.scenes.on_stage[static_cast<size_t>(SDEngine::FrameTiming::Simulation)];
    const auto switch_to = [&](std::string_view name) {
        std::shared_ptr<Scene::SceneLoadOperation> operation;
        stage = [&operation, name](Scene::SystemContext& context) {
            if (!operation)
            {
                operation = context.scene_manager->LoadSceneAsync(name);
            }
        };
        for (uint32_t frame = 0; frame < FRAME_LIMIT && !(operation && operation->IsDone()); ++frame)
        {
            (void)fixture.DrawFrame(&loader);
            std::this_thread::yield();
        }
        stage = nullptr;
        REQUIRE(operation);
        REQUIRE(operation->IsDone());
    };
    SDEngine::RenderPipeline::MaterialCache& materials = *fixture.materials;
    SDEngine::RenderPipeline::ParticleMaterialCache& particle_materials = *fixture.particle_materials;
    const auto find_both = [&]() {
        fixture.InFrame([&]() {
            CHECK(materials.Find(MaterialRef(MATERIAL_B)) != nullptr);
            CHECK(particle_materials.Find(MaterialRef(PARTICLE_MATERIAL)) != nullptr);
        });
    };

    switch_to("B");
    const uint32_t reads = materials.GetFileReadCount();
    const uint32_t particle_reads = particle_materials.GetFileReadCount();
    find_both();
    REQUIRE(materials.GetFileReadCount() == reads);
    REQUIRE(particle_materials.GetFileReadCount() == particle_reads);

    switch_to("A");
    CHECK_FALSE(materials.Contains(MaterialRef(MATERIAL_B)));
    CHECK_FALSE(particle_materials.Contains(MaterialRef(PARTICLE_MATERIAL)));
    CHECK_FALSE(materials.GetTextureInfo(TextureRef(IMAGE_B), true).has_value());

    // .mat は、メッシュ用と粒用の両方の表に渡る。使わない方の表に控えが残ると、2 回目は裏で読まれない。
    switch_to("B");
    find_both();
    CHECK(materials.GetFileReadCount() == reads);
    CHECK(particle_materials.GetFileReadCount() == particle_reads);
    CHECK(fixture.gpu.GetDevice().GetDebugMessageCount() == 0);
    fixture.scenes.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("unused assets: an image destroyed after extraction is kept")
{
    namespace Scene = SDEngine::Scene;
    ReleaseFixture fixture({.configure_b =
                                [](Scene::Scene& scene) {
                                    Scene::Entity canvas = *scene.FindEntity(TestGuid(B_EXTRA));
                                    canvas.Add(Scene::Canvas{});
                                    AddImage(scene, B_IMAGE, canvas, IMAGE_UI);
                                },
                            .write_assets =
                                [](const std::filesystem::path& assets) {
                                    WriteImage(assets, "image_a", IMAGE_A);
                                    WriteImage(assets, "image_ui", IMAGE_UI);
                                }});
    fixture.scenes.scene.SetUiScreenSize({1920, 1080});
    (void)fixture.DrawFrame();
    SDEngine::RenderPipeline::MaterialCache& materials = *fixture.materials;
    uint32_t index = 0;
    fixture.InFrame([&]() {
        index = materials.LoadTexture(TextureRef(IMAGE_UI), true);
        (void)materials.LoadTexture(TextureRef(IMAGE_A), true);
    });

    fixture.scenes.manager.LoadScene("B");
    fixture.scenes.RunFrame();
    REQUIRE(SDEngine::GetRenderExtractContext().ui.images.size() == 1);
    // 抽出のあとに消えた Image も、このフレームではまだ描かれる。
    fixture.scenes.scene.DestroyEntity(*fixture.scenes.scene.FindEntity(TestGuid(B_IMAGE)));
    CHECK(fixture.Record());

    CHECK(materials.GetTextureInfo(TextureRef(IMAGE_UI), true).has_value());
    // 誰も使わない画像は消える（捨てる処理が動いていること）。
    CHECK_FALSE(materials.GetTextureInfo(TextureRef(IMAGE_A), true).has_value());
    const uint32_t reads = materials.GetFileReadCount();
    fixture.InFrame([&]() { CHECK(materials.LoadTexture(TextureRef(IMAGE_UI), true) == index); });
    CHECK(materials.GetFileReadCount() == reads);
}

TEST_CASE("unused assets: unsaved edits survive a release")
{
    namespace Scene = SDEngine::Scene;
    ReleaseFixture fixture({.configure_a =
                                [](Scene::Scene& scene) {
                                    Scene::Entity entity = *scene.FindEntity(TestGuid(A_ONLY));
                                    entity.Get<Scene::MeshFilter>().mesh = MeshRef(VRM_GUID);
                                    entity.Get<Scene::MeshRenderer>().materials = {MaterialRef(MATERIAL_A)};
                                },
                            .write_assets =
                                [](const std::filesystem::path& assets) {
                                    WriteVrm(assets);
                                    WriteImage(assets, "image_a", IMAGE_A);
                                    WriteMaterial(assets, "paint_a", MATERIAL_A, IMAGE_A);
                                }});
    (void)fixture.DrawFrame();
    const uint32_t vrm = fixture.IndexOf(VRM_GUID);
    const SDEngine::Asset::AssetGuid material(*SDEngine::Guid::Parse(MATERIAL_A));
    const std::string vrm_path = "Assets/toon.vrm";

    // 保存していない編集: .mat の Alpha Cutoff（ファイルは 0.4）と、.vrm の Alpha Cutoff。
    const std::string edited_yaml =
        ReplaceAll(ReadFile(fixture.directory.GetPath() / "Assets" / "paint_a.mat"), "_Cutoff: 0.4", "_Cutoff: 0.9");
    REQUIRE(fixture.materials->SetDocument(material, edited_yaml));
    REQUIRE(fixture.models->ApplyVrmMaterialPatch(vrm_path, "vrmMaterialOverrides/0/alphaCutoff", nlohmann::json(0.3)));
    fixture.InFrame([&fixture]() { CHECK(fixture.materials->Find(MaterialRef(MATERIAL_A)) != nullptr); });

    fixture.scenes.manager.LoadScene("B");
    CHECK(fixture.DrawFrame());
    REQUIRE_FALSE(fixture.models->IsLoaded(vrm));
    // 捨てているあいだに届いた編集。
    CHECK(fixture.models->ApplyVrmMaterialPatch(vrm_path, "vrmMaterialOverrides/0/shadeColorFactor",
                                                nlohmann::json{{"r", 0.1}, {"g", 0.2}, {"b", 0.3}, {"a", 1.0}}));

    fixture.scenes.manager.LoadScene("A");
    (void)fixture.DrawFrame();
    REQUIRE(fixture.models->IsLoaded(vrm));
    const auto toon = fixture.models->GetMToonMaterials(vrm);
    REQUIRE_FALSE(toon.empty());
    CHECK(toon[0].alpha_cutoff == doctest::Approx(0.3f));
    CHECK(toon[0].shade_color_factor.z == doctest::Approx(0.3f));
    const SDEngine::Asset::LitMaterialDesc* edited = fixture.materials->FindEditedDesc(material);
    REQUIRE(edited != nullptr);
    CHECK(edited->alpha_cutoff == doctest::Approx(0.9f));
    CHECK(fixture.gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("unused assets: one hundred switches do not grow GPU memory")
{
    const auto use = [](uint32_t id, std::string_view model, std::string_view material) {
        return [id, model, material](SDEngine::Scene::Scene& scene) {
            SDEngine::Scene::Entity entity = *scene.FindEntity(TestGuid(id));
            entity.Get<SDEngine::Scene::MeshFilter>().mesh = MeshRef(model);
            entity.Get<SDEngine::Scene::MeshRenderer>().materials = {MaterialRef(material)};
        };
    };
    ReleaseFixture fixture({.configure_a = use(A_ONLY, BARREL_A, MATERIAL_A),
                            .configure_b = use(B_ONLY, BARREL_B, MATERIAL_B),
                            .write_assets = [](const std::filesystem::path& assets) {
                                WriteBarrel(assets / "BarrelA", BARREL_A);
                                WriteBarrel(assets / "BarrelB", BARREL_B);
                                WriteImage(assets, "image_a", IMAGE_A);
                                WriteImage(assets, "image_b", IMAGE_B);
                                WriteMaterial(assets, "paint_a", MATERIAL_A, IMAGE_A);
                                WriteMaterial(assets, "paint_b", MATERIAL_B, IMAGE_B);
                            }});
    struct Measured
    {
        Rhi::MemoryStatistics memory;
        size_t models = 0;
        uint32_t descriptors = 0;
    };
    const auto measure = [&fixture]() {
        fixture.CollectAll();
        return Measured{.memory = fixture.gpu.GetDevice().GetMemoryAllocator().GetStatistics(),
                        .models = fixture.models->GetGpuModels().size(),
                        .descriptors = fixture.gpu.GetHeap().GetLiveResourceIndexCount()};
    };
    constexpr uint32_t SWITCHES = 100;
    constexpr uint32_t FRAMES_PER_SWITCH = 3;
    Measured second;
    uint32_t releases = 0;
    for (uint32_t index = 1; index <= SWITCHES; ++index)
    {
        // 奇数回は B、偶数回は A。測る 2 回目と 100 回目は、どちらも A。
        fixture.scenes.manager.LoadScene(index % 2 == 1 ? "B" : "A");
        for (uint32_t frame = 0; frame < FRAMES_PER_SWITCH; ++frame)
        {
            releases += fixture.DrawFrame() ? 1 : 0;
        }
        if (index == 2)
        {
            second = measure();
        }
    }
    const Measured last = measure();
    CHECK(releases == SWITCHES);
    // 樽と .mat が載っている（捨てるだけで、載せ直していなければ、ここで落ちる）。
    CHECK(fixture.models->IsUploaded(fixture.IndexOf(BARREL_A)));
    CHECK(fixture.materials->HasTexture({.guid = *SDEngine::Guid::Parse(IMAGE_A)}, true));
    CHECK_FALSE(fixture.models->FindLoadedModel(MeshRef(BARREL_B)).has_value());
    CHECK(last.memory.allocation_count <= second.memory.allocation_count);
    CHECK(last.memory.allocation_bytes <= second.memory.allocation_bytes);
    CHECK(last.models == second.models);
    CHECK(last.descriptors <= second.descriptors);
    CHECK(fixture.gpu.GetDevice().GetDebugMessageCount() == 0);
}

namespace
{
    constexpr uint32_t IMAGE_SIZE = 128;
    constexpr uint32_t FRAMES_PER_SCENE = 3;
    constexpr std::string_view BARREL_FLOOR = "a1a1000000000000000000000000000c";
    constexpr std::string_view SKINNED_GUID = "a1a1000000000000000000000000000d";

    // ボーン 1 本のスキンを付けた三角形。裏からも見えるように、両方の向きの三角形を持つ。
    void WriteSkinned(const std::filesystem::path& assets)
    {
        std::vector<uint8_t> buffer(120, 0);
        const std::array<float, 9> positions = {-0.6f, 0.0f, 0.0f, 0.6f, 0.0f, 0.0f, 0.0f, 1.5f, 0.0f};
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        const std::array<uint16_t, 6> indices = {0, 1, 2, 0, 2, 1};
        std::memcpy(buffer.data() + 36, indices.data(), sizeof(indices));
        const std::array<float, 12> weights = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
        std::memcpy(buffer.data() + 72, weights.data(), sizeof(weights));
        WriteFile(
            assets / "skinned.gltf",
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
            R"("nodes":[{"mesh":0,"skin":0},{"name":"bone"}],"skins":[{"joints":[1]}],)"
            R"("meshes":[{"name":"Body","primitives":[{"attributes":{"POSITION":0,"JOINTS_0":2,"WEIGHTS_0":3},"indices":1}]}],)"
            R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-0.6,0,0],"max":[0.6,1.5,0]},)"
            R"({"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"},)"
            R"({"bufferView":2,"componentType":5123,"count":3,"type":"VEC4"},)"
            R"({"bufferView":3,"componentType":5126,"count":3,"type":"VEC4"}],)"
            R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12},)"
            R"({"buffer":0,"byteOffset":48,"byteLength":24},{"buffer":0,"byteOffset":72,"byteLength":48}],)"
            R"("buffers":[{"byteLength":120,"uri":"data:application/octet-stream;base64,)" +
                Base64(buffer) + R"("}]})");
        WriteFile(assets / "skinned.gltf.meta",
                  MakeMeta(SKINNED_GUID) +
                      "ModelImporter:\n  subAssets:\n  - type: Mesh\n    name: Body\n    fileID: 4300000\n");
    }

    // 床（平たくした樽）、点光源、カメラ。model があれば、中央に、Y 軸まわりに半回転して置く（.vrm の表を
    // カメラに向けるため）。is_skinned なら、model を SkinnedMeshRenderer で置き、動かしたボーン 1 本を結ぶ。
    std::string MakeImageSceneYaml(const std::optional<AssetRef>& model, bool has_shadow, bool is_skinned)
    {
        namespace Scene = SDEngine::Scene;
        Scene::Scene scene;
        Scene::Entity camera = *scene.CreateEntity(TestGuid(601));
        camera.Add(Scene::Transform{.local_position = {0.0f, 1.0f, -4.0f}});
        Scene::Camera camera_data;
        camera_data.antialiasing = Scene::CameraAntialiasing::None;
        camera.Add(camera_data);

        const auto add_mesh = [&scene](uint32_t id, const AssetRef& mesh, SDEngine::Vector3 position,
                                       SDEngine::Vector3 scale, SDEngine::Quaternion rotation) {
            Scene::Entity entity = *scene.CreateEntity(TestGuid(id));
            entity.Add(Scene::Transform{.local_position = position, .local_rotation = rotation, .local_scale = scale});
            entity.Add(Scene::MeshFilter{.mesh = mesh});
            entity.Add(Scene::MeshRenderer{});
        };
        add_mesh(602, MeshRef(BARREL_FLOOR), {0.0f, -0.4f, 0.0f}, {6.0f, 0.2f, 6.0f}, {0.0f, 0.0f, 0.0f, 1.0f});
        if (model && is_skinned)
        {
            Scene::Entity bone = *scene.CreateEntity(TestGuid(604));
            bone.Add(Scene::Transform{.local_position = {0.0f, 0.5f, 0.0f}});
            Scene::Entity entity = *scene.CreateEntity(TestGuid(603));
            entity.Add(Scene::Transform{});
            entity.Add(Scene::SkinnedMeshRenderer{.mesh = *model, .bones = {SDEngine::EntityRef{bone.GetGuid()}}});
        }
        else if (model)
        {
            add_mesh(603, *model, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 0.0f});
        }

        Scene::Entity lamp = *scene.CreateEntity(TestGuid(605));
        lamp.Add(Scene::Transform{.local_position = {-1.5f, 2.5f, -1.5f}});
        Scene::Light lamp_data;
        lamp_data.type = Scene::LightType::Point;
        lamp_data.range = 10.0f;
        lamp_data.intensity = 1000.0f;
        if (has_shadow)
        {
            lamp_data.shadow_type = Scene::ShadowType::SoftShadows;
        }
        lamp.Add(lamp_data);
        const auto text = Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }

    // 固定の露出。Surface Cache は使わない。
    struct FixedExposureVolume
    {
        SDEngine::RenderPipeline::VolumeProfile profile;
        SDEngine::RenderPipeline::VolumeStack stack;

        FixedExposureVolume()
        {
            using namespace SDEngine::RenderPipeline;
            auto& exposure = this->profile.Add<Exposure>();
            exposure.mode.override_state = true;
            exposure.mode.value = ExposureMode::Fixed;
            exposure.fixed_exposure.value = 3.0f;
            exposure.fixed_exposure.override_state = true;
            auto& gi = this->profile.Add<SurfaceCacheGlobalIllumination>();
            gi.state.value = SurfaceCacheState::Disabled;
            gi.state.override_state = true;
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            VolumeManager manager;
            manager.Update(this->stack, std::span<const VolumeInput>(&input, 1), SDEngine::Vector3{0.0f, 0.0f, 0.0f},
                           SDEngine::LayerMask{});
        }
    };

    // 差の最大（1/255 の単位）。
    double MaxDifference(const SDEngine::Tests::FloatImage& left, const SDEngine::Tests::FloatImage& right)
    {
        REQUIRE(left.values.size() == right.values.size());
        REQUIRE_FALSE(left.values.empty());
        double worst = 0.0;
        for (size_t index = 0; index < left.values.size(); ++index)
        {
            worst = std::max(worst, std::abs(static_cast<double>(left.values[index]) - right.values[index]) * 255.0);
        }
        return worst;
    }

    // A（model を置く）を描き、B（model が無い）に切り替えて model を捨て、A に戻して描く。A の 2 枚が同じこと。
    // write_model は、Assets に model のファイルを書く。
    void CheckReturnImage(std::string_view model_guid,
                          const std::function<void(const std::filesystem::path&)>& write_model, bool has_shadow,
                          bool is_skinned = false)
    {
        using SDEngine::Tests::DeferredFrame;
        const SDEngine::Tests::TemporaryDirectory directory;
        const std::filesystem::path assets = directory.GetPath() / "Assets";
        WriteBarrel(assets / "Floor", BARREL_FLOOR);
        write_model(assets);
        SDEngine::Asset::AssetRegistry registry;
        registry.Scan(directory.GetPath());
        SDEngine::ModelLibrary models(registry, directory.GetPath());
        SDEngine::RenderExtractContext& extract = SDEngine::GetRenderExtractContext();
        extract.models = &models;
        extract.volume_profiles = nullptr;
        extract.selection.clear();
        extract.scene = {};
        {
            SDEngine::Tests::DeferredFixture gpu(IMAGE_SIZE, IMAGE_SIZE);
            if (!has_shadow || !gpu.SkipWithoutRaytracing())
            {
                const FixedExposureVolume volume;
                gpu.volume_stack = &volume.stack;
                SDEngine::Tests::SceneSwitchFixture scenes(true);
                SDEngine::UnusedAssetRelease release;
                uint32_t releases = 0;
                // ランタイムの描画の記録と同じ順: 捨ててから、載せる。
                gpu.on_frame_begin = [&]() {
                    releases += release.Update(scenes.manager, scenes.scene, extract,
                                               {.models = models,
                                                .uploader = gpu.GetModelUploader(),
                                                .materials = &gpu.GetMaterialCache(),
                                                .particle_materials = gpu.particle_materials.get()})
                                    ? 1
                                    : 0;
                    REQUIRE(models.UploadPending(gpu.GetModelUploader()).has_value());
                };
                gpu.model_source = [&models]() { return models.GetGpuModels(); };
                scenes.AddScene("A", MakeImageSceneYaml(MeshRef(model_guid), has_shadow, is_skinned));
                scenes.AddScene("B", MakeImageSceneYaml(std::nullopt, has_shadow, false));
                scenes.Start("A");
                const auto draw = [&]() {
                    DeferredFrame frame;
                    for (uint32_t index = 0; index < FRAMES_PER_SCENE; ++index)
                    {
                        scenes.RunFrame();
                        // 抽出の結果は、次のフレームの抽出が使い回す。写しに、テスト用の環境だけを足す。
                        SDEngine::RenderPipeline::RenderScene scene = extract.scene;
                        REQUIRE(scene.camera.has_value());
                        scene.uniform_environment = SDEngine::Float3{0.0f, 0.0f, 0.0f};
                        frame = gpu.Render(scene);
                    }
                    return frame;
                };

                const DeferredFrame first = draw();
                const auto model = models.FindLoadedModel(MeshRef(model_guid));
                REQUIRE(model.has_value());
                CHECK(models.IsUploaded(*model));

                scenes.manager.LoadScene("B");
                gpu.DiscardHistory();
                const DeferredFrame other = draw();
                CHECK(releases == 1);
                CHECK_FALSE(models.IsLoaded(*model));
                CHECK(models.GetGpuModels()[*model].meshes.empty());

                scenes.manager.LoadScene("A");
                gpu.DiscardHistory();
                const DeferredFrame again = draw();
                CHECK(releases == 2);
                CHECK(models.IsUploaded(*model));
                CHECK(models.FindLoadedModel(MeshRef(model_guid)) == model);

                CHECK(MaxDifference(first.output, again.output) == 0.0);
                // model が絵に出ていること。
                CHECK(MaxDifference(first.output, other.output) > 0.0);
                CHECK(gpu.GetDebugMessageCount() == 0);
                gpu.on_frame_begin = {};
                gpu.model_source = {};
            }
            models.ReleaseAll(gpu.GetModelUploader());
        }
        extract.models = nullptr;
        extract.scene = {};
    }

    // A（model_a を置く）と B（樽を置く）を 100 回切り替え、1 回ごとに 3 フレームを描く。2 回目と 100 回目のあとで、
    // GPU のメモリが増えていないこと。描画器の持ち物（BLAS、変形後の頂点）の残りも、ここで見える。
    void CheckDrawnSwitches(std::string_view model_a, const std::function<void(const std::filesystem::path&)>& write_a,
                            bool has_shadow, bool is_skinned)
    {
        namespace Rhi = SDEngine::RenderHardwareInterface;
        const SDEngine::Tests::TemporaryDirectory directory;
        const std::filesystem::path assets = directory.GetPath() / "Assets";
        WriteBarrel(assets / "Floor", BARREL_FLOOR);
        WriteBarrel(assets / "BarrelB", BARREL_B);
        write_a(assets);
        SDEngine::Asset::AssetRegistry registry;
        registry.Scan(directory.GetPath());
        SDEngine::ModelLibrary models(registry, directory.GetPath());
        SDEngine::RenderExtractContext& extract = SDEngine::GetRenderExtractContext();
        extract.models = &models;
        extract.volume_profiles = nullptr;
        extract.selection.clear();
        extract.scene = {};
        {
            SDEngine::Tests::DeferredFixture gpu(IMAGE_SIZE, IMAGE_SIZE);
            if (!has_shadow || !gpu.SkipWithoutRaytracing())
            {
                const FixedExposureVolume volume;
                gpu.volume_stack = &volume.stack;
                SDEngine::Tests::SceneSwitchFixture scenes(true);
                SDEngine::UnusedAssetRelease release;
                uint32_t releases = 0;
                gpu.on_frame_begin = [&]() {
                    releases += release.Update(scenes.manager, scenes.scene, extract,
                                               {.models = models,
                                                .uploader = gpu.GetModelUploader(),
                                                .materials = &gpu.GetMaterialCache(),
                                                .particle_materials = gpu.particle_materials.get()})
                                    ? 1
                                    : 0;
                    REQUIRE(models.UploadPending(gpu.GetModelUploader()).has_value());
                };
                gpu.model_source = [&models]() { return models.GetGpuModels(); };
                scenes.AddScene("A", MakeImageSceneYaml(MeshRef(model_a), has_shadow, is_skinned));
                scenes.AddScene("B", MakeImageSceneYaml(MeshRef(BARREL_B), has_shadow, false));
                scenes.Start("A");

                struct Measured
                {
                    Rhi::MemoryStatistics memory;
                    size_t models = 0;
                    uint32_t descriptors = 0;
                };
                const auto measure = [&]() {
                    gpu.CollectAll();
                    return Measured{.memory = gpu.GetDevice().GetMemoryAllocator().GetStatistics(),
                                    .models = models.GetGpuModels().size(),
                                    .descriptors = gpu.GetHeap().GetLiveResourceIndexCount()};
                };
                const auto draw = [&]() {
                    for (uint32_t frame = 0; frame < FRAMES_PER_SCENE; ++frame)
                    {
                        scenes.RunFrame();
                        SDEngine::RenderPipeline::RenderScene scene = extract.scene;
                        REQUIRE(scene.camera.has_value());
                        scene.uniform_environment = SDEngine::Float3{0.0f, 0.0f, 0.0f};
                        (void)gpu.Render(scene);
                    }
                };
                // 最初の A を描いて、model_a を載せておく（1 回目の切り替えで捨てる物を作る）。
                draw();
                constexpr uint32_t SWITCHES = 100;
                Measured second;
                for (uint32_t index = 1; index <= SWITCHES; ++index)
                {
                    // 奇数回は B、偶数回は A。測る 2 回目と 100 回目は、どちらも A。
                    scenes.manager.LoadScene(index % 2 == 1 ? "B" : "A");
                    draw();
                    if (index == 2)
                    {
                        second = measure();
                    }
                }
                const Measured last = measure();
                CHECK(releases == SWITCHES);
                const auto loaded = models.FindLoadedModel(MeshRef(model_a));
                REQUIRE(loaded.has_value());
                CHECK(models.IsUploaded(*loaded));
                CHECK_FALSE(models.FindLoadedModel(MeshRef(BARREL_B)).has_value());
                CHECK(last.memory.allocation_count <= second.memory.allocation_count);
                CHECK(last.memory.allocation_bytes <= second.memory.allocation_bytes);
                CHECK(last.models == second.models);
                CHECK(last.descriptors <= second.descriptors);
                CHECK(gpu.GetDebugMessageCount() == 0);
                gpu.on_frame_begin = {};
                gpu.model_source = {};
            }
            models.ReleaseAll(gpu.GetModelUploader());
        }
        extract.models = nullptr;
        extract.scene = {};
    }
}

TEST_CASE("unused assets: one hundred drawn switches do not grow GPU memory")
{
    const auto write_barrel = [](const std::filesystem::path& assets) { WriteBarrel(assets / "BarrelA", BARREL_A); };
    SUBCASE("a glTF model")
    {
        CheckDrawnSwitches(BARREL_A, write_barrel, false, false);
    }
    SUBCASE("a skinned model")
    {
        CheckDrawnSwitches(SKINNED_GUID, WriteSkinned, false, true);
    }
    SUBCASE("ray traced shadows")
    {
        CheckDrawnSwitches(BARREL_A, write_barrel, true, false);
    }
}

TEST_CASE("unused assets: returning to a released scene gives the same image")
{
    const auto write_barrel = [](const std::filesystem::path& assets) { WriteBarrel(assets / "BarrelA", BARREL_A); };
    SUBCASE("a glTF model")
    {
        CheckReturnImage(BARREL_A, write_barrel, false);
    }
    SUBCASE("a skinned model")
    {
        CheckReturnImage(SKINNED_GUID, WriteSkinned, false, true);
    }
    SUBCASE("ray traced shadows")
    {
        CheckReturnImage(BARREL_A, write_barrel, true);
    }
    SUBCASE("a VRM model")
    {
        CheckReturnImage(VRM_GUID, WriteVrm, false);
    }
}
