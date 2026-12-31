#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuiltinPrimitives.h"
#include "Asset/ModelData.h"
#include "Common/TestGuid.h"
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
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/UiExtractSystem.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutSystem.h"

// クリック選択（ID バッファ）の GPU の部分。メッシュとアイコンの番号、深度での前後、読み戻し。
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
            auto created_renderer =
                RenderPipeline::EditorMeshRenderer::Create(*this->device, *this->heap, *this->frames);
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
        // ui があれば、World Space の UI も描く。depths があれば、同じ画素の深度も読み戻して入れる。
        std::vector<uint32_t> Probe(const Asset::ModelData& model, const RenderPipeline::RenderScene& scene,
                                    uint32_t width, uint32_t height, std::span<const IdPoint> points,
                                    const RenderPipeline::UiDrawList* ui = nullptr,
                                    std::vector<float>* depths = nullptr)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->models->Collect();
            auto uploaded = this->models->Upload(model);
            REQUIRE(uploaded.has_value());
            const std::span<const RenderPipeline::GpuModel> gpu_models(&*uploaded, 1);
            REQUIRE(this->pass->Render(scene, gpu_models, *this->renderer, width, height, true, ui));
            REQUIRE(this->pass->GetTexture() != nullptr);
            CHECK(this->pass->GetTexture()->GetWidth() == width);
            CHECK(this->pass->GetTexture()->GetHeight() == height);
            CHECK(this->pass->GetTexture()->GetFormat() == Rhi::Format::R32Uint);
            uint64_t tag = 0;
            for (const IdPoint& point : points)
            {
                REQUIRE(this->readback->Request(*this->pass->GetTexture(), point.x, point.y, tag++, SCENE_ID));
            }
            if (depths != nullptr)
            {
                for (const IdPoint& point : points)
                {
                    REQUIRE(this->readback->RequestDepth(*this->pass->GetDepthTexture(), point.x, point.y, tag++));
                }
            }
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            std::vector<uint32_t> values;
            while (const auto result = this->readback->Poll())
            {
                if (result->is_depth)
                {
                    REQUIRE(depths != nullptr);
                    depths->push_back(result->depth);
                    continue;
                }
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
        std::unique_ptr<RenderPipeline::EditorMeshRenderer> renderer;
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

// World Space の UI。UiDrawList は、本番と同じに、ECS のシーンから UiExtractSystem で作る。
namespace
{
    namespace Scene = SDEngine::Scene;
    using SDEngine::Float2;
    using SDEngine::Float4;

    constexpr uint32_t VIEW_SIZE = 800;
    // UI の GetPickId と重ならない、物の番号。
    constexpr uint32_t CUBE_ID = 0x00F00000;
    // Y に 60 度。
    constexpr Float4 TURNED_60{0.0f, 0.5f, 0.0f, 0.8660254f};
    // Y に 240 度。Canvas の裏がカメラを向く。
    constexpr Float4 TURNED_240{0.0f, 0.8660254f, 0.0f, -0.5f};
    constexpr Float4 NOT_TURNED{0.0f, 0.0f, 0.0f, 1.0f};

    struct WorldUiScene
    {
        WorldUiScene()
        {
            this->scene.SetUiScreenSize({VIEW_SIZE, VIEW_SIZE});
        }

        ~WorldUiScene()
        {
            SDEngine::GetRenderExtractContext().ui.Clear();
        }

        WorldUiScene(const WorldUiScene&) = delete;
        WorldUiScene& operator=(const WorldUiScene&) = delete;

        Scene::Entity Make(const Scene::Entity* parent = nullptr)
        {
            Scene::Entity entity = *this->scene.CreateEntity(SDEngine::Tests::TestGuid(this->next_id++));
            entity.Add(Scene::EntityInfo{});
            entity.Add(Scene::Transform{});
            if (parent != nullptr)
            {
                const uint32_t index = parent->Has<Scene::Children>()
                                           ? static_cast<uint32_t>(parent->Read<Scene::Children>().children.size())
                                           : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        // 400 x 200、pivot は中央、拡大 0.02（8 m x 4 m）。
        Scene::Entity MakeCanvas(const Float3& position, const Float4& rotation, int32_t sorting_order = 0)
        {
            Scene::Entity canvas = this->Make();
            canvas.Get<Scene::Transform>() = {.local_position = {position.x, position.y, position.z},
                                              .local_rotation = {rotation.x, rotation.y, rotation.z, rotation.w},
                                              .local_scale = {0.02f, 0.02f, 0.02f}};
            canvas.Add(Scene::RectTransform{.size_delta = {400.0f, 200.0f}});
            canvas.Add(
                Scene::Canvas{.render_mode = Scene::CanvasRenderMode::WorldSpace, .sorting_order = sorting_order});
            return canvas;
        }

        // アンカーも pivot も中央。
        Scene::Entity MakeRect(const Scene::Entity& parent, Float2 position, Float2 size)
        {
            Scene::Entity entity = this->Make(&parent);
            entity.Add(Scene::RectTransform{.anchor_min = {0.5f, 0.5f},
                                            .anchor_max = {0.5f, 0.5f},
                                            .anchored_position = {position.x, position.y},
                                            .size_delta = {size.x, size.y}});
            return entity;
        }

        Scene::Entity MakeImage(const Scene::Entity& parent, Float2 position, Float2 size)
        {
            Scene::Entity entity = this->MakeRect(parent, position, size);
            entity.Add(Scene::Image{});
            return entity;
        }

        const RenderPipeline::UiDrawList& Update()
        {
            // World Space の Canvas の配置は LocalToWorld を読む。
            Scene::UpdateTransforms(this->scene);
            this->layout.Update(this->scene);
            Scene::SystemContext context{this->scene, {}};
            this->extract.Update(context);
            return SDEngine::GetRenderExtractContext().ui;
        }

        Scene::Scene scene;
        Scene::UiLayoutSystem layout;
        SDEngine::UiExtractSystem extract;
        uint32_t next_id = 1;
    };

    // 準備 S。Canvas は位置 (0, 0, 4)、Y に 60 度。要素は 100 x 50 で、Canvas の中心から横に 50。
    // 画面の (x, 400) の、Canvas の中心からの横の位置は 4r / (0.5 + 0.8660254r) / 0.02、r = (x - 400) / 400。
    // 要素は横の位置 0 から 100 なので、x が 400 から 576 に出る。
    Scene::Entity MakeTurnedSetup(WorldUiScene& world, const Float4& rotation = TURNED_60,
                                  Float2 position = {50.0f, 0.0f})
    {
        const Scene::Entity canvas = world.MakeCanvas({0.0f, 0.0f, 4.0f}, rotation);
        return world.MakeImage(canvas, position, {100.0f, 50.0f});
    }

    // 原点から +Z を見る、縦の画角 90 度のカメラ。meshes は空。
    RenderPipeline::RenderScene MakeFrontScene()
    {
        RenderPipeline::Camera camera;
        camera.fov_y = 1.5707963f;
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera};
        return scene;
    }

    // 1 辺 1 の立方体。
    Asset::ModelData MakeCubeModel()
    {
        Asset::ModelData model;
        model.materials.push_back({});
        model.meshes.push_back(Asset::CreateCubeMesh());
        model.nodes.push_back({.parent = -1, .local = {}, .mesh = 0});
        return model;
    }

    RenderPipeline::RenderMeshItem MakeCube(const Float3& center, float scale)
    {
        return {.world = Multiply(MakeScaling({scale, scale, scale}), MakeTranslation(center)),
                .model = 0,
                .mesh = 0,
                .entity_index = CUBE_ID};
    }
}

TEST_CASE("id buffer: world ui is picked where it is drawn")
{
    IdFixture fixture;
    WorldUiScene world;
    const Scene::Entity element = MakeTurnedSetup(world);
    const std::array<IdPoint, 2> points = {{{560, 400}, {590, 400}}};

    const std::vector<uint32_t> ids =
        fixture.Probe(MakeCubeModel(), MakeFrontScene(), VIEW_SIZE, VIEW_SIZE, points, &world.Update());

    REQUIRE(ids.size() == 2);
    CHECK(ids[0] == element.GetPickId());
    CHECK(ids[1] == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: object in front hides world ui")
{
    IdFixture fixture;
    WorldUiScene world;
    const Scene::Entity element = MakeTurnedSetup(world);
    REQUIRE(element.GetPickId() != CUBE_ID);
    RenderPipeline::RenderScene scene = MakeFrontScene();
    // x が 533 から 622 に出る。
    scene.meshes.push_back(MakeCube({0.4f, 0.0f, 1.0f}, 0.2f));
    const std::array<IdPoint, 2> points = {{{560, 400}, {480, 400}}};

    const std::vector<uint32_t> ids =
        fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, &world.Update());

    REQUIRE(ids.size() == 2);
    CHECK(ids[0] == CUBE_ID);
    CHECK(ids[1] == element.GetPickId());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: world ui in front hides the object")
{
    IdFixture fixture;
    WorldUiScene world;
    const Scene::Entity element = MakeTurnedSetup(world);
    REQUIRE(element.GetPickId() != CUBE_ID);
    RenderPipeline::RenderScene scene = MakeFrontScene();
    // UI の奥行きは 2.363、立方体の手前の面は 3。
    scene.meshes.push_back(MakeCube({1.4f, 0.0f, 3.5f}, 1.0f));
    const std::array<IdPoint, 1> points = {{{560, 400}}};

    const std::vector<uint32_t> ids =
        fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, &world.Update());

    REQUIRE(ids.size() == 1);
    CHECK(ids[0] == element.GetPickId());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: hidden front canvas gives way to a visible one")
{
    IdFixture fixture;
    WorldUiScene world;
    // A は奥で Sort Order が大きい（あとに描く）。B は手前で Sort Order が小さい。
    const Scene::Entity canvas_a = world.MakeCanvas({0.0f, 0.0f, 4.0f}, NOT_TURNED, 10);
    const Scene::Entity canvas_b = world.MakeCanvas({0.0f, 0.0f, 2.0f}, NOT_TURNED, 0);
    const Scene::Entity a = world.MakeImage(canvas_a, {0.0f, 0.0f}, {100.0f, 50.0f});
    const Scene::Entity b = world.MakeImage(canvas_b, {0.0f, 0.0f}, {100.0f, 50.0f});
    REQUIRE(a.GetPickId() != CUBE_ID);
    REQUIRE(b.GetPickId() != CUBE_ID);
    const RenderPipeline::UiDrawList& ui = world.Update();
    RenderPipeline::RenderScene scene = MakeFrontScene();
    // 手前の面は z = 2.5。B の後ろ、A の前。
    scene.meshes.push_back(MakeCube({0.0f, 0.0f, 3.0f}, 1.0f));
    const std::array<IdPoint, 1> points = {{{400, 400}}};

    const std::vector<uint32_t> covered = fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, &ui);
    scene.meshes.clear();
    const std::vector<uint32_t> open = fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, &ui);

    REQUIRE(covered.size() == 1);
    CHECK(covered[0] == b.GetPickId());
    REQUIRE(open.size() == 1);
    CHECK(open[0] == a.GetPickId());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: no ui list leaves the object behind pickable")
{
    IdFixture fixture;
    WorldUiScene world;
    MakeTurnedSetup(world);
    world.Update();
    RenderPipeline::RenderScene scene = MakeFrontScene();
    scene.meshes.push_back(MakeCube({1.4f, 0.0f, 3.5f}, 1.0f));
    const std::array<IdPoint, 1> points = {{{560, 400}}};

    const std::vector<uint32_t> ids = fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, nullptr);

    REQUIRE(ids.size() == 1);
    CHECK(ids[0] == CUBE_ID);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: clipped world ui is not picked")
{
    IdFixture fixture;
    WorldUiScene world;
    const Scene::Entity canvas = world.MakeCanvas({0.0f, 0.0f, 4.0f}, NOT_TURNED);
    // 枠は高さ 60（画面で中心から上下に 60 px）。子は高さ 200 で、枠の外にはみ出す。
    const Scene::Entity mask = world.MakeRect(canvas, {0.0f, 0.0f}, {100.0f, 60.0f});
    mask.Add(Scene::RectMask2D{});
    const Scene::Entity child = world.MakeImage(mask, {0.0f, 0.0f}, {100.0f, 200.0f});
    const std::array<IdPoint, 2> points = {{{400, 300}, {400, 400}}};

    const std::vector<uint32_t> ids =
        fixture.Probe(MakeCubeModel(), MakeFrontScene(), VIEW_SIZE, VIEW_SIZE, points, &world.Update());

    REQUIRE(ids.size() == 2);
    CHECK(ids[0] == 0);
    CHECK(ids[1] == child.GetPickId());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: world ui keeps the depth")
{
    IdFixture fixture;
    WorldUiScene world;
    const Scene::Entity element = MakeTurnedSetup(world);
    const RenderPipeline::UiDrawList& ui = world.Update();
    RenderPipeline::RenderScene scene = MakeFrontScene();
    // UI の後ろ。x = 480 には出ない。
    scene.meshes.push_back(MakeCube({1.4f, 0.0f, 3.5f}, 1.0f));
    const std::array<IdPoint, 2> points = {{{560, 400}, {480, 400}}};

    std::vector<float> with_ui;
    std::vector<float> without_ui;
    const std::vector<uint32_t> ids =
        fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, &ui, &with_ui);
    static_cast<void>(fixture.Probe(MakeCubeModel(), scene, VIEW_SIZE, VIEW_SIZE, points, nullptr, &without_ui));

    REQUIRE(ids.size() == 2);
    CHECK(ids[0] == element.GetPickId());
    CHECK(ids[1] == element.GetPickId());
    REQUIRE(with_ui.size() == 2);
    REQUIRE(without_ui.size() == 2);
    CHECK(with_ui[0] == without_ui[0]);
    CHECK(with_ui[1] == without_ui[1]);
    CHECK(with_ui[0] > 0.0f);
    CHECK(with_ui[1] == 0.0f);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: world ui is picked from behind")
{
    IdFixture fixture;
    WorldUiScene world;
    const Scene::Entity element = MakeTurnedSetup(world, TURNED_240, {0.0f, 0.0f});
    const std::array<IdPoint, 1> points = {{{400, 400}}};

    const std::vector<uint32_t> ids =
        fixture.Probe(MakeCubeModel(), MakeFrontScene(), VIEW_SIZE, VIEW_SIZE, points, &world.Update());

    REQUIRE(ids.size() == 1);
    CHECK(ids[0] == element.GetPickId());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

// 音の部品のアイコン。
namespace
{
    struct CameraListenerScenes
    {
        RenderPipeline::RenderScene camera_only;
        RenderPipeline::RenderScene with_listener;
        uint32_t pick_id = 0;
    };

    // 1 つのエンティティに Camera を付けて集めた RenderScene と、Audio Listener を足して集めた RenderScene。
    CameraListenerScenes MakeCameraListenerScenes()
    {
        auto& context = SDEngine::GetRenderExtractContext();
        context.models = nullptr;
        context.volume_profiles = nullptr;
        context.selection.clear();
        Scene::Scene scene;
        const Scene::Entity entity = *scene.CreateEntity(SDEngine::Tests::TestGuid(1));
        entity.Add(Scene::EntityInfo{});
        entity.Add(Scene::Transform{});
        entity.Add(Scene::Camera{});
        SDEngine::RenderExtractSystem system;
        // 集めたままだと、シーンの Camera が視点になる。視点と同じ位置のアイコンは描かれないので、視点を差し替える。
        RenderPipeline::Camera view = RenderPipeline::Camera::LookAt({0, 0, -5}, {0, 0, 0}, {0, 1, 0});
        view.fov_y = 1.0471975511965976f;
        const auto collect = [&]() {
            Scene::UpdateTransforms(scene);
            Scene::SystemContext system_context{scene, {}};
            system.Update(system_context);
            RenderPipeline::RenderScene copy = context.scene;
            copy.camera = RenderPipeline::RenderCamera{.camera = view};
            return copy;
        };
        CameraListenerScenes scenes;
        scenes.pick_id = entity.GetPickId();
        scenes.camera_only = collect();
        entity.Add(Scene::AudioListener{});
        scenes.with_listener = collect();
        // ほかのテストに値を残さない。
        context.scene = {};
        return scenes;
    }
}

TEST_CASE("id buffer: camera and listener share an icon")
{
    IdFixture fixture;
    const Asset::ModelData model = MakePlaneModel();
    const CameraListenerScenes scenes = MakeCameraListenerScenes();
    REQUIRE(scenes.pick_id != 0);

    for (const RenderPipeline::RenderScene* scene : {&scenes.camera_only, &scenes.with_listener})
    {
        CAPTURE(scene == &scenes.with_listener);
        REQUIRE(scene->meshes.empty());
        CHECK(scene->cameras.size() == 1);
        CHECK(scene->audio_icons.empty());
        const IdPoint center = PixelOf(*scene, {0, 0, 0}, TARGET_SIZE, TARGET_SIZE);
        const std::array<IdPoint, 5> points = {
            center,
            IdPoint{center.x + 8, center.y},
            IdPoint{center.x - 8, center.y},
            IdPoint{center.x + 12, center.y},
            IdPoint{center.x, center.y + 12},
        };
        const std::vector<uint32_t> values = fixture.Probe(model, *scene, TARGET_SIZE, TARGET_SIZE, points);

        REQUIRE(values.size() == points.size());
        CHECK(values[0] == scenes.pick_id);
        CHECK(values[1] == scenes.pick_id);
        CHECK(values[2] == scenes.pick_id);
        CHECK(values[3] == 0u);
        CHECK(values[4] == 0u);
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("id buffer: audio icons are pickable")
{
    IdFixture fixture;
    const Asset::ModelData model = MakePlaneModel();

    // 画面の幅が 5 m になる、真上からのカメラ。y が大きいほど手前。
    RenderPipeline::RenderScene scene;
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    // 番号 2: 左の小さな平面（手前。y = 1）。番号 3: 右の平面（奥）。
    scene.meshes.push_back(MakeItem({-1.2f, 1, 0}, 0.5f, 2));
    scene.meshes.push_back(MakeItem({1.5f, 0, 0}, 0.8f, 3));
    // 番号 4 の Audio Source（y = 3。手前）は、番号 3 の平面の中心の画素に写る。番号 5 の Audio Listener（y =
    // -1。奥）は、 番号 2 の平面の中心の画素に写る。番号 6 の Audio Listener は、何も無い所。
    scene.audio_icons.push_back(
        {.kind = RenderPipeline::RenderAudioIconKind::Source, .position = {0.6f, 3, 0}, .entity_index = 4});
    scene.audio_icons.push_back(
        {.kind = RenderPipeline::RenderAudioIconKind::Listener, .position = {-1.8f, -1, 0}, .entity_index = 5});
    scene.audio_icons.push_back(
        {.kind = RenderPipeline::RenderAudioIconKind::Listener, .position = {0.2f, 0, 1.8f}, .entity_index = 6});

    const std::array<IdPoint, 4> points = {
        PixelOf(scene, {0.6f, 3, 0}, TARGET_SIZE, TARGET_SIZE),    // 番号 4 のアイコン（番号 3 の平面より手前）
        PixelOf(scene, {-1.2f, 1, 0}, TARGET_SIZE, TARGET_SIZE),   // 番号 2 の平面（奥の番号 5 のアイコンに勝つ）
        PixelOf(scene, {0.2f, 0, 1.8f}, TARGET_SIZE, TARGET_SIZE), // 番号 6 のアイコン
        {TARGET_SIZE - 1, TARGET_SIZE - 1},                        // 何も無い所
    };
    const std::vector<uint32_t> values = fixture.Probe(model, scene, TARGET_SIZE, TARGET_SIZE, points);

    REQUIRE(values.size() == points.size());
    CHECK(values[0] == 4u);
    CHECK(values[1] == 2u);
    CHECK(values[2] == 6u);
    CHECK(values[3] == 0u);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}
