#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ModelData.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/EditorOverlay/IconRenderer.h"
#include "RenderPipeline/EditorPasses/IdBufferPass.h"
#include "RenderPipeline/EditorPasses/PickReadback.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/SimpleMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"

// FR-SV-04 クリック選択（ID バッファ）の GPU の部分。メッシュとアイコンの番号、深度での前後、読み戻し。
namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    namespace RenderPipeline = SDEngine::RenderPipeline;
    namespace Asset = SDEngine::Asset;
    using SDEngine::Float3;
    using SDEngine::MakeScaling;
    using SDEngine::MakeTranslation;
    using SDEngine::Multiply;
    constexpr uint64_t SCENE_ID = 3;

    struct IdPoint
    {
        uint32_t x = 0;
        uint32_t y = 0;
    };

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    struct IdFixture
    {
        IdFixture()
        {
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
            this->textures =
                std::make_unique<RenderPipeline::TextureUploader>(*this->device, *this->heap, *this->frames);
            this->models = std::make_unique<RenderPipeline::ModelUploader>(*this->device, *this->heap, *this->frames,
                                                                           *this->textures);
            auto created_renderer = RenderPipeline::SimpleMeshRenderer::Create(*this->device, *this->heap,
                                                                               *this->frames, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_renderer.has_value());
            this->renderer = std::move(*created_renderer);
            auto created_pass = RenderPipeline::IdBufferPass::Create(*this->device, *this->heap, *this->frames);
            REQUIRE(created_pass.has_value());
            this->pass = std::move(*created_pass);
            this->readback = std::make_unique<RenderPipeline::PickReadback>(*this->device, *this->frames);
        }

        ~IdFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
        }

        // 1 フレームで、model を載せ、scene の ID バッファを width x height で描き、points
        // の画素を読み戻して、値を返す。
        std::vector<uint32_t> Probe(const Asset::ModelData& model, const RenderPipeline::RenderScene& scene,
                                    uint32_t width, uint32_t height, std::span<const IdPoint> points)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->models->Collect();
            auto uploaded = this->models->Upload(model);
            REQUIRE(uploaded.has_value());
            const std::span<const RenderPipeline::GpuModel> gpu_models(&*uploaded, 1);
            REQUIRE(this->pass->Render(scene, gpu_models, *this->renderer, width, height));
            REQUIRE(this->pass->GetTexture() != nullptr);
            CHECK(this->pass->GetTexture()->GetWidth() == width);
            CHECK(this->pass->GetTexture()->GetHeight() == height);
            CHECK(this->pass->GetTexture()->GetFormat() == Rhi::Format::R32Uint);
            uint64_t tag = 0;
            for (const IdPoint& point : points)
            {
                REQUIRE(this->readback->Request(*this->pass->GetTexture(), point.x, point.y, tag++, SCENE_ID));
            }
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            std::vector<uint32_t> values;
            while (const auto result = this->readback->Poll())
            {
                CHECK(result->tag == values.size());
                values.push_back(result->value);
            }
            this->models->Release(std::move(*uploaded));
            return values;
        }

        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<RenderPipeline::TextureUploader> textures;
        std::unique_ptr<RenderPipeline::ModelUploader> models;
        std::unique_ptr<RenderPipeline::SimpleMeshRenderer> renderer;
        std::unique_ptr<RenderPipeline::IdBufferPass> pass;
        std::unique_ptr<RenderPipeline::PickReadback> readback;
    };

    // 2 x 2 の平面（y = 0、法線は +Y）。
    Asset::MeshPrimitive MakePlane()
    {
        Asset::MeshPrimitive plane;
        plane.vertices = {{{-1, 0, -1}, {0, 1, 0}, {0, 1}},
                          {{-1, 0, 1}, {0, 1, 0}, {0, 0}},
                          {{1, 0, 1}, {0, 1, 0}, {1, 0}},
                          {{1, 0, -1}, {0, 1, 0}, {1, 1}}};
        plane.indices = {0, 1, 2, 0, 2, 3};
        plane.material = 0;
        return plane;
    }

    Asset::ModelData MakePlaneModel()
    {
        Asset::ModelData model;
        model.materials.push_back({});
        model.meshes.push_back({{MakePlane()}});
        model.nodes.push_back({.parent = -1, .local = {}, .mesh = 0});
        return model;
    }

    // 真上から見るカメラ。y = 0 の面の、幅 2 * half_width（m）が画面の幅になる。
    RenderPipeline::Camera MakeTopDownCamera(float height, float half_width)
    {
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, height, 0}, {0, 0, 0}, {0, 0, 1});
        camera.fov_y = 2 * std::atan(half_width / height);
        return camera;
    }

    // ワールドの位置が写る画素。
    IdPoint PixelOf(const RenderPipeline::RenderScene& scene, const Float3& world, uint32_t width, uint32_t height)
    {
        float x = 0;
        float y = 0;
        REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, world, width, height, x, y));
        return {static_cast<uint32_t>(std::floor(x)), static_cast<uint32_t>(std::floor(y))};
    }

    RenderPipeline::RenderMeshItem MakeItem(const Float3& position, float scale, uint32_t entity_index)
    {
        return {.world = Multiply(MakeScaling({scale, 1, scale}), MakeTranslation(position)),
                .model = 0,
                .mesh = 0,
                .entity_index = entity_index};
    }

    constexpr uint32_t TARGET_SIZE = 128;
}

TEST_CASE("the id buffer returns the nearest entity at the requested pixel, icons included")
{
    IdFixture fixture;
    const Asset::ModelData model = MakePlaneModel();

    // 画面の幅が 5 m（1 m が 25.6 画素）になる、真上からのカメラ。y が大きいほど手前。
    RenderPipeline::RenderScene scene;
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    // 番号 1: 左の大きな平面（奥）。番号 2: その上の小さな平面（手前。y = 1）。番号 3: 右の平面。
    scene.meshes.push_back(MakeItem({-1.2f, 0, 0}, 1.2f, 1));
    scene.meshes.push_back(MakeItem({-1.2f, 1, 0}, 0.5f, 2));
    scene.meshes.push_back(MakeItem({1.5f, 0, 0}, 0.8f, 3));
    // 番号 0 は無し。何より手前（y = 2）に置いても、描かれない。
    scene.meshes.push_back(MakeItem({0.2f, 2, 0}, 0.5f, 0));
    // アイコン。遠近で見える位置が動くので、画素が重なるように置く（画面の位置は x / (5 - y) に比例）。
    // 番号 4 のライト（y = 3。手前）は、番号 3 の平面の中心の画素に。番号 5 のカメラ（y = -1。奥）は、番号 2 の平面の
    // 中心の画素に。番号 6 の Volume は、何も無い所（x = 0.2、z = 1.8）。
    scene.lights.push_back({.position = {0.6f, 3, 0}, .entity_index = 4});
    scene.cameras.push_back({.position = {-1.8f, -1, 0}, .entity_index = 5});
    RenderPipeline::VolumeInput volume;
    volume.entity_index = 6;
    volume.local_to_world.m[3][0] = 0.2f;
    volume.local_to_world.m[3][1] = 0;
    volume.local_to_world.m[3][2] = 1.8f;
    scene.volumes.push_back(volume);

    const std::array<IdPoint, 7> points = {
        PixelOf(scene, {-2.3f, 0, 0}, TARGET_SIZE, TARGET_SIZE), // 番号 1 だけ
        PixelOf(scene, {-1.2f, 1, 0}, TARGET_SIZE,
                TARGET_SIZE),                                   // 番号 2（奥の 1 と、さらに奥のカメラのアイコンに勝つ）
        PixelOf(scene, {2.2f, 0, 0}, TARGET_SIZE, TARGET_SIZE), // 番号 3（アイコンの四角の外）
        PixelOf(scene, {0.6f, 3, 0}, TARGET_SIZE, TARGET_SIZE), // 番号 4 のライトのアイコン（番号 3 の平面より手前）
        PixelOf(scene, {0.2f, 2, 0}, TARGET_SIZE, TARGET_SIZE), // 番号 0 の平面の所は、何も無い
        PixelOf(scene, {0.2f, 0, 1.8f}, TARGET_SIZE, TARGET_SIZE), // 番号 6 の Volume のアイコン
        {TARGET_SIZE - 1, TARGET_SIZE - 1},                        // 何も無い所
    };
    const std::vector<uint32_t> values = fixture.Probe(model, scene, TARGET_SIZE, TARGET_SIZE, points);

    REQUIRE(values.size() == points.size());
    CHECK(values[0] == 1u);
    CHECK(values[1] == 2u);
    CHECK(values[2] == 3u);
    CHECK(values[3] == 4u);
    CHECK(values[4] == 0u);
    CHECK(values[5] == 6u);
    CHECK(values[6] == 0u);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("an icon is a square of the icon size, the same as the drawn icon")
{
    IdFixture fixture;
    const Asset::ModelData model = MakePlaneModel();
    RenderPipeline::RenderScene scene;
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    scene.lights.push_back({.position = {0, 0, 0}, .entity_index = 9});

    // 画面の真ん中。アイコンの大きさ（20 画素）の半分（10 画素）の内側は番号、外は 0。
    const IdPoint center = PixelOf(scene, {0, 0, 0}, TARGET_SIZE, TARGET_SIZE);
    const uint32_t half = static_cast<uint32_t>(RenderPipeline::IconRenderer::ICON_SIZE / 2);
    const std::array<IdPoint, 6> points = {
        center,
        IdPoint{center.x + half - 2, center.y},
        IdPoint{center.x - half + 1, center.y},
        IdPoint{center.x, center.y + half - 2},
        IdPoint{center.x + half + 2, center.y},
        IdPoint{center.x, center.y - half - 2},
    };
    const std::vector<uint32_t> values = fixture.Probe(model, scene, TARGET_SIZE, TARGET_SIZE, points);

    REQUIRE(values.size() == points.size());
    CHECK(values[0] == 9u);
    CHECK(values[1] == 9u);
    CHECK(values[2] == 9u);
    CHECK(values[3] == 9u);
    CHECK(values[4] == 0u);
    CHECK(values[5] == 0u);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the id buffer is all zero without a camera, and follows the size of the target")
{
    IdFixture fixture;
    const Asset::ModelData model = MakePlaneModel();
    RenderPipeline::RenderScene scene;
    scene.meshes.push_back(MakeItem({0, 0, 0}, 1.0f, 1));

    // カメラが無いときは、クリアだけ。
    const std::array<IdPoint, 1> center = {IdPoint{TARGET_SIZE / 2, TARGET_SIZE / 2}};
    CHECK(fixture.Probe(model, scene, TARGET_SIZE, TARGET_SIZE, center) == std::vector<uint32_t>{0u});

    // 大きさが変わったら、ID バッファも変わる（描く先の大きさに合わせる）。
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    const std::array<IdPoint, 1> small_center = {IdPoint{TARGET_SIZE / 4, TARGET_SIZE / 4}};
    CHECK(fixture.Probe(model, scene, TARGET_SIZE / 2, TARGET_SIZE / 2, small_center) == std::vector<uint32_t>{1u});
    CHECK(fixture.Probe(model, scene, TARGET_SIZE, TARGET_SIZE, center) == std::vector<uint32_t>{1u});
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("a readback outside the id buffer is refused, and results come back in the order they were requested")
{
    IdFixture fixture;
    const Asset::ModelData model = MakePlaneModel();
    RenderPipeline::RenderScene scene;
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    scene.meshes.push_back(MakeItem({0, 0, 0}, 1.0f, 7));

    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.textures->Collect();
    auto uploaded = fixture.models->Upload(model);
    REQUIRE(uploaded.has_value());
    const std::span<const RenderPipeline::GpuModel> gpu_models(&*uploaded, 1);
    REQUIRE(fixture.pass->Render(scene, gpu_models, *fixture.renderer, TARGET_SIZE, TARGET_SIZE));
    CHECK_FALSE(fixture.readback->Request(*fixture.pass->GetTexture(), TARGET_SIZE, 0, 100, SCENE_ID));
    CHECK_FALSE(fixture.readback->Request(*fixture.pass->GetTexture(), 0, TARGET_SIZE, 101, SCENE_ID));
    CHECK(fixture.readback->GetPendingCount() == 0);
    REQUIRE(fixture.readback->Request(*fixture.pass->GetTexture(), TARGET_SIZE / 2, TARGET_SIZE / 2, 11, SCENE_ID));
    REQUIRE(fixture.readback->Request(*fixture.pass->GetTexture(), 0, 0, 12, SCENE_ID));
    CHECK(fixture.readback->GetPendingCount() == 2);
    // GPU が終えるまで（EndFrame の前）は、受け取れない。
    CHECK_FALSE(fixture.readback->Poll().has_value());
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());

    const auto first = fixture.readback->Poll();
    const auto second = fixture.readback->Poll();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->tag == 11);
    CHECK(first->value == 7u);
    CHECK(first->succeeded);
    CHECK(first->scene_id == SCENE_ID);
    CHECK(second->tag == 12);
    CHECK(second->value == 0u);
    CHECK_FALSE(fixture.readback->Poll().has_value());
    CHECK(fixture.readback->GetPendingCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
    fixture.models->Release(std::move(*uploaded));
}
