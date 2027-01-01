#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Common/RaytracingSupport.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/ModelData.h"
#include "Common/AllocationCounter.h"
#include "Common/GpuTestContext.h"
#include "Common/ReferenceRaycaster.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Passes/BlasUpdatePass.h"
#include "RenderPipeline/Passes/RayTracedShadowPass.h"
#include "RenderPipeline/PathTracerTestScene.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// スキニングしたメッシュの BLAS の更新（FR-GI-06）の確かめ。スキンのモデルは、SkinningTests と同じ作り方の
// 三角形 333 個（頂点 1000 個、ボーン 5 本）。影の確かめは、平面（20 m）の上にスキンのメッシュを浮かせ、
// 高さ 6 m から真下を向くカメラの画素ごとに、平面の上の点から太陽へのレイを飛ばす。

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::Tests::ReferenceRaycaster;

    constexpr uint32_t BONE_COUNT = 5;
    constexpr uint32_t VERTEX_COUNT = 1000;
    constexpr uint32_t IMAGE_SIZE = 256;
    constexpr float CAMERA_HEIGHT = 6.0f;
    constexpr float FOV_Y = 1.0471976f;
    // 内蔵のモデルのメッシュの番号（Cube、Sphere、Plane の順）。
    constexpr uint32_t PLANE = 2;
    // 影のレイの TMax（m）。
    constexpr double SHADOW_T_MAX = 1000.0;

    float NextRandom(uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    }

    // 頂点 1000 個、影響ボーンが 1〜4 本のモデル（SkinningTests と同じ。範囲の外の JOINTS も混ぜる）。
    Asset::ModelData MakeSkinnedModel()
    {
        Asset::MeshPrimitive primitive;
        uint32_t state = 20261124;
        for (uint32_t index = 0; index < VERTEX_COUNT; ++index)
        {
            Asset::Vertex vertex;
            vertex.position = {NextRandom(state) * 2.0f - 1.0f, NextRandom(state) * 2.0f, NextRandom(state) - 0.5f};
            vertex.normal = {0.0f, 1.0f, 0.0f};
            vertex.uv = {NextRandom(state), NextRandom(state)};
            primitive.vertices.push_back(vertex);

            Asset::SkinVertex skin;
            const uint32_t influences = 1 + index % 4;
            float sum = 0.0f;
            for (uint32_t slot = 0; slot < influences; ++slot)
            {
                skin.joints[slot] = static_cast<uint16_t>(NextRandom(state) * BONE_COUNT);
                skin.weights[slot] = 0.1f + NextRandom(state);
                sum += skin.weights[slot];
            }
            for (uint32_t slot = 0; slot < influences; ++slot)
            {
                skin.weights[slot] /= sum;
            }
            if (index % 97 == 0)
            {
                skin.joints[0] = static_cast<uint16_t>(BONE_COUNT + 3);
            }
            primitive.skin_vertices.push_back(skin);
        }
        for (uint32_t index = 0; index + 2 < VERTEX_COUNT; index += 3)
        {
            primitive.indices.insert(primitive.indices.end(), {index, index + 1, index + 2});
        }
        Asset::ModelData model;
        model.meshes.emplace_back().primitives.push_back(std::move(primitive));
        return model;
    }

    // ボーンごとに違う、拡縮、回転、移動の行列。angle でポーズを変える。
    std::vector<Matrix4x4> MakeBones(float angle)
    {
        std::vector<Matrix4x4> bones;
        for (uint32_t bone = 0; bone < BONE_COUNT; ++bone)
        {
            const float step = static_cast<float>(bone);
            const float theta = angle + 0.4f * step;
            const Float4 rotation = {0.0f, std::sin(theta * 0.5f), 0.0f, std::cos(theta * 0.5f)};
            Matrix4x4 matrix = Multiply(MakeScaling({1.0f + 0.1f * step, 1.0f, 1.0f}), MakeRotation(rotation));
            matrix = Multiply(matrix, MakeTranslation({0.3f * step, -0.2f * step, 0.1f}));
            bones.push_back(matrix);
        }
        return bones;
    }

    [[nodiscard]] Float3 MakeSunDirection()
    {
        // 仰角 40 度、方位 30 度。面から光源へ向かう向き。
        const float elevation = 40.0f * 3.14159265f / 180.0f;
        const float azimuth = 30.0f * 3.14159265f / 180.0f;
        return {std::cos(elevation) * std::sin(azimuth), std::sin(elevation), std::cos(elevation) * std::cos(azimuth)};
    }

    // 画素 (x, y) の中心を通る、真下を向くカメラのレイの向き（単位。画像の右が +X、上が +Z）。
    [[nodiscard]] Float3 PixelDirection(uint32_t x, uint32_t y)
    {
        const float tangent = std::tan(FOV_Y * 0.5f);
        const float ndc_x = (static_cast<float>(x) + 0.5f) / static_cast<float>(IMAGE_SIZE) * 2.0f - 1.0f;
        const float ndc_y = 1.0f - (static_cast<float>(y) + 0.5f) / static_cast<float>(IMAGE_SIZE) * 2.0f;
        const Float3 direction = {ndc_x * tangent, -1.0f, ndc_y * tangent};
        const float length =
            std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
        return {direction.x / length, direction.y / length, direction.z / length};
    }

    // シェーダ（RayTracedShadow.hlsl）と同じ、レイの始点のずらし方。
    [[nodiscard]] Float3 OffsetOrigin(const RayTracedShadowSample& sample)
    {
        const float offset = std::max(0.001f, 0.01f * sample.distance / 10.0f);
        return {sample.position.x + sample.normal.x * offset, sample.position.y + sample.normal.y * offset,
                sample.position.z + sample.normal.z * offset};
    }

    template <typename T> [[nodiscard]] T Unwrap(Result<T> result)
    {
        REQUIRE(result.has_value());
        return std::move(*result);
    }

    // フレームを回すのに要るもの一式。壊すときは、GPU を使い終えてからモデルを返す。
    struct Rig
    {
        Rig(SDEngine::Tests::GpuTestContext& gpu, uint32_t max_instances)
            : frames(Unwrap(Rhi::FrameResources::Create(gpu.GetDevice()))),
              textures(gpu.GetDevice(), gpu.GetHeap(), *frames),
              uploader(gpu.GetDevice(), gpu.GetHeap(), *frames, textures),
              skinning(Unwrap(SkinningPass::Create(gpu.GetDevice(), gpu.GetHeap(), *frames, gpu.GetRootSignature()))),
              raytracing(Unwrap(RaytracingScene::Create(gpu.GetDevice(), gpu.GetHeap(), 1, max_instances))),
              pool(Unwrap(RenderGraph::TransientResourcePool::Create(gpu.GetDevice(), gpu.GetHeap()))),
              timer(Unwrap(RenderGraph::GpuTimer::Create(gpu.GetDevice(), frames->GetFrameCount())))
        {
        }
        ~Rig()
        {
            (void)this->frames->WaitIdle();
            for (GpuModel& model : this->models)
            {
                this->uploader.Release(std::move(model));
            }
        }
        Rig(const Rig&) = delete;
        Rig& operator=(const Rig&) = delete;

        // モデルを 1 つ送る（models の末尾に足す）。フレームを回す前に呼ぶ。
        void Upload(const Asset::ModelData& source)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            auto uploaded = this->uploader.Upload(source);
            REQUIRE(uploaded.has_value());
            this->models.push_back(std::move(*uploaded));
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }

        // 1 フレーム: 変形（骨が変わったときだけ）、BLAS の更新（要るときだけ）、TLAS の構築。record
        // は、そのあとに足すコマンド。 戻り値は、BlasUpdate のパスを登録したか。
        template <typename Record> bool Frame(const RenderScene& scene, Record&& record)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            const std::span<const GpuModel> span(this->models);
            this->skinning->Prepare(scene, span);
            RenderGraph::RenderGraph graph;
            this->skinning->AddPass(graph);
            const uint32_t before = graph.GetPassCount();
            this->blas_update.AddPass(graph, *this->raytracing, scene, span, nullptr, *this->skinning,
                                      this->raytracing->ImportAccelerationStructures(graph));
            const bool registered = graph.GetPassCount() != before;
            Rhi::CommandList& commands = this->frames->GetCommandList();
            REQUIRE(this->timer->BeginFrame(commands).has_value());
            if (graph.GetPassCount() > 0)
            {
                graph.Compile();
                REQUIRE(graph.Execute(*this->pool, commands, this->markers, *this->timer).has_value());
            }
            REQUIRE(this->raytracing->Update(commands, scene, span, nullptr, 0).has_value());
            record(commands);
            this->timer->EndFrame(commands);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            return registered;
        }

        std::unique_ptr<Rhi::FrameResources> frames;
        TextureUploader textures;
        ModelUploader uploader;
        std::unique_ptr<SkinningPass> skinning;
        std::unique_ptr<RaytracingScene> raytracing;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        Rhi::GpuMarkers markers;
        BlasUpdatePass blas_update;
        std::vector<GpuModel> models;
    };

    const auto RECORD_NOTHING = [](Rhi::CommandList&) {};
}

TEST_CASE("the skinned BLAS is updated exactly once per pose change" * doctest::test_suite("RequiresRaytracing"))
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    if (SDEngine::Tests::SkipWithoutRaytracing(device))
    {
        return;
    }
    Rig rig(gpu, 16);
    rig.Upload(MakeSkinnedModel());

    RenderScene scene;
    scene.bone_matrices = MakeBones(0.7f);
    RenderMeshItem item;
    item.bone_first = 0;
    item.bone_count = BONE_COUNT;
    scene.meshes.push_back(item);
    const uint32_t instance = 0;

    // 最初のフレームは、変形後の頂点から BLAS を作る（1 回と数える）。
    CHECK(rig.Frame(scene, RECORD_NOTHING));
    const uint64_t before = rig.raytracing->GetBlasUpdateCount(instance);
    CHECK(before == 1);
    CHECK(rig.raytracing->GetInstanceCount(0) == 1);

    // 同じポーズのフレームは、パスを登録せず、回数も増えない。
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        CHECK_FALSE(rig.Frame(scene, RECORD_NOTHING));
        CHECK(rig.raytracing->GetBlasUpdateCount(instance) == before);
    }

    // ポーズを変えたフレームで、ちょうど 1 増える。
    scene.bone_matrices = MakeBones(0.9f);
    CHECK(rig.Frame(scene, RECORD_NOTHING));
    CHECK(rig.raytracing->GetBlasUpdateCount(instance) == before + 1);
    CHECK_FALSE(rig.Frame(scene, RECORD_NOTHING));
    CHECK(rig.raytracing->GetBlasUpdateCount(instance) == before + 1);

    // 毎フレームのポーズの変更（アニメーションの再生に当たる）を 300 フレーム続ける。毎フレーム refit する。
    constexpr uint32_t ANIMATED_FRAMES = 300;
    for (uint32_t frame = 0; frame < ANIMATED_FRAMES; ++frame)
    {
        scene.bone_matrices = MakeBones(1.0f + 0.01f * static_cast<float>(frame));
        REQUIRE(rig.Frame(scene, RECORD_NOTHING));
    }
    CHECK(rig.raytracing->GetBlasUpdateCount(instance) == before + 1 + ANIMATED_FRAMES);
    CHECK(device.GetDebugMessageCount() == 0);
}

TEST_CASE("skinned BLAS: a model uploaded again rebuilds" * doctest::test_suite("RequiresRaytracing"))
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    if (SDEngine::Tests::SkipWithoutRaytracing(device))
    {
        return;
    }
    Rig rig(gpu, 16);
    rig.Upload(MakeSkinnedModel());

    RenderScene scene;
    scene.bone_matrices = MakeBones(0.7f);
    RenderMeshItem item;
    item.bone_first = 0;
    item.bone_count = BONE_COUNT;
    scene.meshes.push_back(item);

    CHECK(rig.Frame(scene, RECORD_NOTHING));
    CHECK_FALSE(rig.Frame(scene, RECORD_NOTHING));
    CHECK(rig.raytracing->GetRetiredBlasCount() == 0);

    // refit では、古い BLAS が出ない。
    scene.bone_matrices = MakeBones(0.9f);
    CHECK(rig.Frame(scene, RECORD_NOTHING));
    CHECK(rig.raytracing->GetRetiredBlasCount() == 0);
    const uint64_t before = rig.raytracing->GetBlasUpdateCount(0);

    // 解放して載せ直したモデルが、同じ番号と同じアドレスになった形。姿勢は変えない。
    for (GpuPrimitive& primitive : rig.models[0].meshes[0].primitives)
    {
        primitive.upload_id += 1000;
    }
    CHECK(rig.Frame(scene, RECORD_NOTHING));
    CHECK(rig.raytracing->GetBlasUpdateCount(0) == before + 1);
    CHECK(rig.raytracing->GetRetiredBlasCount() == 1);
    CHECK(device.GetDebugMessageCount() == 0);
}

TEST_CASE("static BLAS: a model uploaded again rebuilds" * doctest::test_suite("RequiresRaytracing"))
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    if (SDEngine::Tests::SkipWithoutRaytracing(device))
    {
        return;
    }
    Rig rig(gpu, 16);
    rig.Upload(Asset::BuiltinAssets::CreateModelData());

    // 内蔵の Cube（メッシュ 0）を 1 つ。
    RenderScene scene;
    scene.meshes.push_back(RenderMeshItem{});

    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        (void)rig.Frame(scene, RECORD_NOTHING);
        CHECK(rig.raytracing->GetStaticBlasBuildCount() == 1);
        CHECK(rig.raytracing->GetBlasCount() == 1);
        CHECK(rig.raytracing->GetRetiredBlasCount() == 0);
    }

    // 同じバッファのまま、載せ直した印だけを変える。
    for (GpuPrimitive& primitive : rig.models[0].meshes[0].primitives)
    {
        primitive.upload_id += 1000;
    }
    // 古い BLAS は、飛行中のフレームが使い終えるまで残り、そのあと消える。
    const size_t expected_retired[] = {1, 1, 1, 0};
    for (const size_t retired : expected_retired)
    {
        (void)rig.Frame(scene, RECORD_NOTHING);
        CHECK(rig.raytracing->GetStaticBlasBuildCount() == 2);
        CHECK(rig.raytracing->GetBlasCount() == 1);
        CHECK(rig.raytracing->GetRetiredBlasCount() == retired);
    }
    CHECK(device.GetDebugMessageCount() == 0);
}

TEST_CASE("the ray traced shadow follows the new pose within 1% of the CPU skinned mesh (provisional)" *
          doctest::test_suite("RequiresRaytracing"))
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    if (SDEngine::Tests::SkipWithoutRaytracing(device))
    {
        return;
    }

    const Asset::ModelData builtin = Asset::BuiltinAssets::CreateModelData();
    const Asset::ModelData skinned_source = MakeSkinnedModel();
    const Asset::MeshPrimitive& plane = builtin.meshes[PLANE].primitives[0];
    const Asset::MeshPrimitive& skinned = skinned_source.meshes[0].primitives[0];
    const Matrix4x4 plane_world = MakeScaling({2.0f, 1.0f, 2.0f});
    // スキンのメッシュを地面の上へ浮かせる（ボーンが y を最大 0.8 m 下げる）。影が画像に入るように +Z へ寄せる。
    const Matrix4x4 skinned_world = MakeTranslation({0.0f, 1.0f, 1.5f});
    const uint32_t skinned_item = 1;

    // 地面と Directional Light は、テストの中で足す（作業の計画の決めたこと 3）。
    RenderScene scene;
    {
        RenderMeshItem ground;
        ground.world = plane_world;
        ground.previous_world = plane_world;
        ground.model = 0;
        ground.mesh = PLANE;
        scene.meshes.push_back(ground);
        RenderMeshItem character;
        character.world = skinned_world;
        character.previous_world = skinned_world;
        character.model = 1;
        character.mesh = 0;
        character.bone_first = 0;
        character.bone_count = BONE_COUNT;
        scene.meshes.push_back(character);
        RenderLight sun;
        sun.type = RenderLightType::Directional;
        sun.to_light = MakeSunDirection();
        sun.cast_shadows = true;
        scene.lights.push_back(sun);
    }
    const Float3 to_light = scene.lights[0].to_light;
    const Float3 eye = {0.0f, CAMERA_HEIGHT, 0.0f};
    const std::vector<Matrix4x4> first_pose = MakeBones(0.7f);
    const std::vector<Matrix4x4> second_pose = MakeBones(2.3f);

    // --- CPU 側: 2 つめのポーズで CPU スキニングしたメッシュと、平面の上のサンプル ---
    const std::vector<Float3> cpu_positions = SkinVerticesOnCpu(skinned.vertices, skinned.skin_vertices, second_pose);
    std::vector<Asset::Vertex> cpu_vertices = skinned.vertices;
    for (size_t index = 0; index < cpu_vertices.size(); ++index)
    {
        cpu_vertices[index].position = cpu_positions[index];
    }
    ReferenceRaycaster ground_only;
    ground_only.AddMesh(plane.vertices, plane.indices, plane_world, 0);
    ReferenceRaycaster occluders;
    occluders.AddMesh(plane.vertices, plane.indices, plane_world, 0);
    occluders.AddMesh(cpu_vertices, skinned.indices, skinned_world, skinned_item);

    std::vector<RayTracedShadowSample> samples(static_cast<size_t>(IMAGE_SIZE) * IMAGE_SIZE);
    std::vector<uint32_t> expected(samples.size(), 0);
    for (uint32_t y = 0; y < IMAGE_SIZE; ++y)
    {
        for (uint32_t x = 0; x < IMAGE_SIZE; ++x)
        {
            const size_t index = static_cast<size_t>(y) * IMAGE_SIZE + x;
            const Float3 direction = PixelDirection(x, y);
            const auto hit = ground_only.Raycast(eye, direction, 0.0, 1000.0);
            REQUIRE(hit.has_value());
            RayTracedShadowSample& sample = samples[index];
            sample.position = {eye.x + direction.x * static_cast<float>(hit->t),
                               eye.y + direction.y * static_cast<float>(hit->t),
                               eye.z + direction.z * static_cast<float>(hit->t)};
            sample.distance = static_cast<float>(hit->t);
            sample.normal = hit->normal;
            sample.valid = 1;
            expected[index] = occluders.Occluded(OffsetOrigin(sample), to_light, 0.0, SHADOW_T_MAX) ? 0u : 1u;
        }
    }

    // --- GPU ---
    Rig rig(gpu, 16);
    rig.Upload(builtin);
    rig.Upload(skinned_source);
    auto pass = RayTracedShadowPass::Create(device, gpu.GetRootSignature(), gpu.GetCompiler(),
                                            gpu.GetShaderPath("Raytracing/RayTracedShadow.hlsl"));
    if (!pass)
    {
        FAIL("RayTracedShadow.hlsl のコンパイルかパイプラインの作成に失敗した");
    }
    const uint32_t count = static_cast<uint32_t>(samples.size());
    auto sample_buffer = Rhi::Buffer::Create(device, {.size_bytes = count * sizeof(RayTracedShadowSample),
                                                      .heap = Rhi::BufferHeap::Upload,
                                                      .stride = sizeof(RayTracedShadowSample)});
    REQUIRE(sample_buffer.has_value());
    std::memcpy((*sample_buffer)->Map().data(), samples.data(), samples.size() * sizeof(RayTracedShadowSample));
    REQUIRE((*sample_buffer)->CreateSrv(gpu.GetHeap()).has_value());
    auto output = Rhi::Buffer::Create(
        device,
        {.size_bytes = count * 4, .heap = Rhi::BufferHeap::Default, .stride = 4, .allow_unordered_access = true});
    REQUIRE(output.has_value());
    REQUIRE((*output)->CreateUav(gpu.GetHeap()).has_value());
    auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, count * 4);
    REQUIRE(readback.has_value());

    // 1 つめのポーズで BLAS を作る。
    scene.bone_matrices = first_pose;
    CHECK(rig.Frame(scene, RECORD_NOTHING));
    CHECK(rig.raytracing->GetBlasUpdateCount(skinned_item) == 1);
    // 平面と、スキンのメッシュ（BLAS 1 つ）。
    CHECK(rig.raytracing->GetInstanceCount(0) == 2);

    // 2 つめのポーズへ変え、refit したあとの TLAS で影を引く。
    scene.bone_matrices = second_pose;
    const bool refitted = rig.Frame(scene, [&](Rhi::CommandList& commands) {
        (*pass)->Record(commands, gpu.GetHeap(), (*sample_buffer)->GetSrvIndex(), (*output)->GetUavIndex(), count,
                        rig.raytracing->GetTlas().GetSrvIndex(), to_light);
        commands.CopyBufferToReadback(**output, **readback);
    });
    CHECK(refitted);
    CHECK(rig.raytracing->GetBlasUpdateCount(skinned_item) == 2);
    double refit_milliseconds = -1.0;
    if (rig.timer->CollectLatest())
    {
        for (const RenderGraph::PassTiming& timing : rig.timer->GetPassTimings())
        {
            if (timing.name == "BlasUpdate")
            {
                refit_milliseconds = timing.milliseconds;
            }
        }
    }

    const auto bytes = (*readback)->Read();
    REQUIRE(bytes.has_value());
    std::vector<uint32_t> traced(samples.size());
    std::memcpy(traced.data(), bytes->data(), traced.size() * sizeof(uint32_t));

    // 受け入れ条件 2: CPU でスキニングしたメッシュの影と、不一致の画素の割合が許容値以下。
    size_t mismatches = 0;
    size_t shadowed = 0;
    for (size_t index = 0; index < traced.size(); ++index)
    {
        mismatches += traced[index] != expected[index] ? 1 : 0;
        shadowed += expected[index] == 0 ? 1 : 0;
    }
    // 影が 1 つも無い、または全部が影のシーンは、比べる意味が無い。
    CHECK(shadowed > traced.size() / 50);
    CHECK(shadowed < traced.size() / 2);
    const double mismatch = static_cast<double>(mismatches) / static_cast<double>(traced.size());
    LogInfo(std::format("skinned rt shadow vs cpu mismatch: {} / {} ({:.5f})。影の画素 {}。refit {:.3f} ms", mismatches,
                        traced.size(), mismatch, shadowed, refit_milliseconds));
    CHECK(mismatch <= SDEngine::Tests::GetTolerance("rt_shadow_skinned_vs_cpu"));

    // NFR-11: BLAS を作ったあとの毎フレームの refit と TLAS の構築は、ヒープを確保しない。
    {
        scene.bone_matrices = MakeBones(3.1f);
        const std::span<const GpuModel> models(rig.models);
        REQUIRE(rig.frames->BeginFrame().has_value());
        rig.textures.Collect();
        rig.uploader.Collect();
        rig.skinning->Prepare(scene, models);
        RenderGraph::RenderGraph graph;
        rig.skinning->AddPass(graph);
        REQUIRE(graph.GetPassCount() == 1);
        graph.Compile();
        Rhi::CommandList& commands = rig.frames->GetCommandList();
        REQUIRE(rig.timer->BeginFrame(commands).has_value());
        REQUIRE(graph.Execute(*rig.pool, commands, rig.markers, *rig.timer).has_value());
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        const auto updated = rig.raytracing->UpdateSkinnedBlas(commands, scene, models, nullptr, *rig.skinning);
        const auto built = rig.raytracing->Update(commands, scene, models, nullptr, 0);
        const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - before;
        REQUIRE(updated.has_value());
        REQUIRE(built.has_value());
        CHECK(allocations == 0);
        CHECK(rig.raytracing->GetBlasUpdateCount(skinned_item) == 3);
        rig.timer->EndFrame(commands);
        REQUIRE(rig.frames->EndFrame().has_value());
        REQUIRE(rig.frames->WaitIdle().has_value());
    }
    CHECK(device.GetDebugMessageCount() == 0);
}

// 本番の描画（DeferredRenderer）で SCGI を有効にすると、スキニングしたメッシュの BLAS の更新が、ポーズの変わった
// フレームにだけ登録される。
TEST_CASE("the deferred renderer registers the BlasUpdate pass only on frames where the pose changed" *
          doctest::test_suite("RequiresRaytracing"))
{
    SDEngine::Tests::DeferredFixture fixture(320, 180);
    if (fixture.SkipWithoutRaytracing())
    {
        return;
    }
    VolumeProfile profile;
    auto& gi = profile.Add<SurfaceCacheGlobalIllumination>();
    gi.state.value = SurfaceCacheState::Enabled;
    gi.state.override_state = true;
    VolumeInput input;
    input.mode = VolumeMode::Global;
    input.profile = &profile;
    VolumeStack stack;
    VolumeManager manager;
    manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    fixture.volume_stack = &stack;

    // スキンのメッシュは、内蔵のメッシュの次の番号になる。Cornell Box の中に、小さくして置く。
    fixture.extra_meshes = MakeSkinnedModel().meshes[0].primitives;
    RenderScene scene = PathTracerTestSupport::MakeCornellBox();
    scene.bone_matrices = MakeBones(0.7f);
    RenderMeshItem item;
    item.world = PathTracerTestSupport::MakeWorld({0.3f, 0.3f, 0.3f}, {0, 0, 0, 1}, {0.0f, 2.0f, 2.0f});
    item.previous_world = item.world;
    item.mesh = static_cast<uint32_t>(Asset::BuiltinAssets::CreateModelData().meshes.size());
    item.bone_first = 0;
    item.bone_count = BONE_COUNT;
    scene.meshes.push_back(item);

    const auto updated_blas = [&fixture, &scene] {
        (void)fixture.Render(scene);
        return std::ranges::count(fixture.GetExecutedPassNames(), "BlasUpdate") == 1;
    };
    CHECK(updated_blas());
    CHECK_FALSE(updated_blas());
    scene.bone_matrices = MakeBones(0.9f);
    CHECK(updated_blas());
    CHECK_FALSE(updated_blas());

    // SCGI を無効にしているあいだにポーズが変わっても、有効に戻した最初のフレームで BLAS を今のポーズにする
    // （戻したフレームは骨が動いていないので、変形のパスは無い）。
    const auto set_scgi = [&](SurfaceCacheState state) {
        gi.state.value = state;
        manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    };
    set_scgi(SurfaceCacheState::Disabled);
    scene.bone_matrices = MakeBones(0.5f);
    CHECK_FALSE(updated_blas());
    set_scgi(SurfaceCacheState::Enabled);
    CHECK(updated_blas());
    CHECK(std::ranges::count(fixture.GetExecutedPassNames(), "Skinning") == 0);
    CHECK_FALSE(updated_blas());
    CHECK(fixture.GetDebugMessageCount() == 0);
}
