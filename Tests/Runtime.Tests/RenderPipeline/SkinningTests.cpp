#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ModelData.h"
#include "Common/AllocationCounter.h"
#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Math.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/TextureUploader.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;

    constexpr uint32_t BONE_COUNT = 5;
    constexpr uint32_t VERTEX_COUNT = 1000;

    float NextRandom(uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    }

    // 固定のシードの頂点。JOINTS は 1 〜 4 本（重みの和は 1）。範囲の外の JOINTS（BONE_COUNT 以上）も混ぜる。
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
                // 重みはあるが、骨が足りない（GPU も CPU も無視する）。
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

    // 回転、平行移動、スケールを混ぜた骨の行列。
    std::vector<Matrix4x4> MakeBones(float angle)
    {
        std::vector<Matrix4x4> bones;
        for (uint32_t bone = 0; bone < BONE_COUNT; ++bone)
        {
            const float theta = angle + 0.4f * static_cast<float>(bone);
            const Float4 rotation = {0.0f, std::sin(theta * 0.5f), 0.0f, std::cos(theta * 0.5f)};
            Matrix4x4 matrix = Multiply(MakeScaling({1.0f + 0.1f * bone, 1.0f, 1.0f}), MakeRotation(rotation));
            matrix = Multiply(matrix, MakeTranslation({0.3f * bone, -0.2f * bone, 0.1f}));
            bones.push_back(matrix);
        }
        return bones;
    }

    // 描く並びの 1 項目。has_bones が偽なら、骨の無いメッシュ。
    struct SkinnedItem
    {
        uint32_t entity_index = 0;
        float angle = 0.0f;
        bool has_bones = true;
    };

    RenderScene MakeSkinnedScene(std::initializer_list<SkinnedItem> items)
    {
        RenderScene scene;
        for (const SkinnedItem& source : items)
        {
            RenderMeshItem item;
            item.entity_index = source.entity_index;
            if (source.has_bones)
            {
                const std::vector<Matrix4x4> bones = MakeBones(source.angle);
                item.bone_first = static_cast<uint32_t>(scene.bone_matrices.size());
                item.bone_count = BONE_COUNT;
                scene.bone_matrices.insert(scene.bone_matrices.end(), bones.begin(), bones.end());
            }
            scene.meshes.push_back(item);
        }
        return scene;
    }

    // MakeSkinnedModel のモデル 1 つを載せて、body(pass, frame) を呼ぶ。frame(items) は、1 フレーム分の Prepare
    // を行い、変形の数を返す。
    template <typename Body> void RunSkinningFrames(Body&& body)
    {
        SDEngine::Tests::GpuTestContext gpu({});
        Rhi::Device& device = gpu.GetDevice();
        auto frames = Rhi::FrameResources::Create(device);
        REQUIRE(frames.has_value());
        TextureUploader textures(device, gpu.GetHeap(), **frames);
        ModelUploader uploader(device, gpu.GetHeap(), **frames, textures);
        auto pass = SkinningPass::Create(device, gpu.GetHeap(), **frames, gpu.GetRootSignature());
        REQUIRE(pass.has_value());

        std::optional<GpuModel> model;
        const auto frame = [&](std::initializer_list<SkinnedItem> items) -> uint32_t {
            const RenderScene scene = MakeSkinnedScene(items);
            REQUIRE((*frames)->BeginFrame().has_value());
            if (!model.has_value())
            {
                auto uploaded = uploader.Upload(MakeSkinnedModel());
                REQUIRE(uploaded.has_value());
                model = std::move(*uploaded);
            }
            (*pass)->Prepare(scene, std::span<const GpuModel>(&*model, 1));
            const uint32_t count = (*pass)->GetDispatchCount();
            REQUIRE((*frames)->EndFrame().has_value());
            return count;
        };
        body(**pass, frame);
        REQUIRE((*frames)->WaitIdle().has_value());
        if (model.has_value())
        {
            uploader.Release(std::move(*model));
        }
    }

    [[nodiscard]] bool HasDeformed(const SkinningPass& pass, uint32_t item_index)
    {
        Rhi::DescriptorIndex srv = 0;
        return pass.FindDeformed(item_index, 0, srv);
    }
}

TEST_CASE("GPU skinning equals the CPU reference within skinning_position")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    auto frames = Rhi::FrameResources::Create(device);
    REQUIRE(frames.has_value());
    TextureUploader textures(device, gpu.GetHeap(), **frames);
    ModelUploader uploader(device, gpu.GetHeap(), **frames, textures);
    auto pass = SkinningPass::Create(device, gpu.GetHeap(), **frames, gpu.GetRootSignature());
    REQUIRE(pass.has_value());
    auto pool = RenderGraph::TransientResourcePool::Create(device, gpu.GetHeap());
    REQUIRE(pool.has_value());
    auto timer = RenderGraph::GpuTimer::Create(device, (*frames)->GetFrameCount());
    REQUIRE(timer.has_value());
    Rhi::GpuMarkers markers;

    const Asset::ModelData source = MakeSkinnedModel();
    const Asset::MeshPrimitive& primitive = source.meshes[0].primitives[0];

    RenderScene scene;
    scene.bone_matrices = MakeBones(0.7f);
    RenderMeshItem item;
    item.bone_first = 0;
    item.bone_count = BONE_COUNT;
    scene.meshes.push_back(item);

    const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, uint64_t{VERTEX_COUNT} * sizeof(Asset::Vertex));
    REQUIRE(readback.has_value());

    REQUIRE((*frames)->BeginFrame().has_value());
    auto model = uploader.Upload(source);
    REQUIRE(model.has_value());
    REQUIRE(model->meshes[0].primitives[0].skin != nullptr);
    (*pass)->Prepare(scene, std::span<const GpuModel>(&*model, 1));
    REQUIRE((*pass)->GetDispatchCount() == 1);
    RenderGraph::RenderGraph graph;
    (*pass)->AddPass(graph);
    graph.Compile();
    Rhi::CommandList& commands = (*frames)->GetCommandList();
    REQUIRE((*timer)->BeginFrame(commands).has_value());
    REQUIRE(graph.Execute(**pool, commands, markers, **timer).has_value());
    (*timer)->EndFrame(commands);
    Rhi::Buffer* deformed = (*pass)->GetDeformedBuffer(0, 0);
    REQUIRE(deformed != nullptr);
    // 変形のパスは、描画で読めるように AllShaderResource にして終わる。読み戻しの前に UAV へ戻す。
    commands.TransitionBuffer(*deformed, Rhi::ResourceState::AllShaderResource, Rhi::ResourceState::UnorderedAccess);
    commands.CopyBufferToReadback(*deformed, **readback);
    REQUIRE((*frames)->EndFrame().has_value());
    REQUIRE((*frames)->WaitIdle().has_value());

    const auto bytes = (*readback)->Read();
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() >= VERTEX_COUNT * sizeof(Asset::Vertex));
    std::vector<Asset::Vertex> gpu_vertices(VERTEX_COUNT);
    std::memcpy(gpu_vertices.data(), bytes->data(), gpu_vertices.size() * sizeof(Asset::Vertex));

    const std::vector<Float3> cpu = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, scene.bone_matrices);
    REQUIRE(cpu.size() == VERTEX_COUNT);
    double max_error = 0.0;
    double max_uv_error = 0.0;
    for (uint32_t index = 0; index < VERTEX_COUNT; ++index)
    {
        max_error = std::max({max_error, std::abs(double{gpu_vertices[index].position.x} - cpu[index].x),
                              std::abs(double{gpu_vertices[index].position.y} - cpu[index].y),
                              std::abs(double{gpu_vertices[index].position.z} - cpu[index].z)});
        max_uv_error =
            std::max(max_uv_error, std::abs(double{gpu_vertices[index].uv.x} - primitive.vertices[index].uv.x));
    }
    CAPTURE(max_error);
    CHECK(max_error <= SDEngine::Tests::GetTolerance("skinning_position"));
    // 位置が実際に動いている（変形が空振りしていない）。
    CHECK(std::abs(double{gpu_vertices[1].position.x} - primitive.vertices[1].position.x) > 1e-3);
    CHECK(max_uv_error == 0.0);
    CHECK(device.GetDebugMessageCount() == 0);

    uploader.Release(std::move(*model));
}

TEST_CASE("skinning does not dispatch again while the bone matrices stay the same")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    auto frames = Rhi::FrameResources::Create(device);
    REQUIRE(frames.has_value());
    TextureUploader textures(device, gpu.GetHeap(), **frames);
    ModelUploader uploader(device, gpu.GetHeap(), **frames, textures);
    auto pass = SkinningPass::Create(device, gpu.GetHeap(), **frames, gpu.GetRootSignature());
    REQUIRE(pass.has_value());

    RenderScene scene;
    scene.bone_matrices = MakeBones(0.7f);
    RenderMeshItem item;
    item.bone_count = BONE_COUNT;
    scene.meshes.push_back(item);

    std::optional<GpuModel> model;
    const auto frame = [&](bool upload) {
        REQUIRE((*frames)->BeginFrame().has_value());
        if (upload)
        {
            auto uploaded = uploader.Upload(MakeSkinnedModel());
            REQUIRE(uploaded.has_value());
            model = std::move(*uploaded);
        }
        (*pass)->Prepare(scene, std::span<const GpuModel>(&*model, 1));
        const uint32_t count = (*pass)->GetDispatchCount();
        // 変形する項目が無いフレームは、パスを登録しない。
        RenderGraph::RenderGraph graph;
        (*pass)->AddPass(graph);
        CHECK(graph.GetPassCount() == (count == 0 ? 0u : 1u));
        REQUIRE((*frames)->EndFrame().has_value());
        return count;
    };
    CHECK(frame(true) == 1);
    CHECK(frame(false) == 0);
    scene.bone_matrices = MakeBones(0.9f);
    CHECK(frame(false) == 1);
    // 解放して載せ直したモデルが、同じ番号になった形。姿勢が同じでも、中身が別なので変形し直す。
    for (GpuPrimitive& primitive : model->meshes[0].primitives)
    {
        primitive.upload_id += 1000;
    }
    CHECK(frame(false) == 1);
    CHECK(frame(false) == 0);
    REQUIRE((*frames)->WaitIdle().has_value());
    uploader.Release(std::move(*model));
}

TEST_CASE("SkinningPass::Prepare does not allocate in the steady state")
{
    SDEngine::Tests::GpuTestContext gpu({});
    Rhi::Device& device = gpu.GetDevice();
    auto frames = Rhi::FrameResources::Create(device);
    REQUIRE(frames.has_value());
    TextureUploader textures(device, gpu.GetHeap(), **frames);
    ModelUploader uploader(device, gpu.GetHeap(), **frames, textures);
    auto pass = SkinningPass::Create(device, gpu.GetHeap(), **frames, gpu.GetRootSignature());
    REQUIRE(pass.has_value());

    RenderScene scene;
    scene.bone_matrices = MakeBones(0.7f);
    RenderMeshItem item;
    item.bone_count = BONE_COUNT;
    scene.meshes.push_back(item);

    std::optional<GpuModel> model;
    uint64_t allocations = 0;
    // 骨が同じフレームと、変わるフレームの両方を測る。
    const auto frame = [&](bool upload, float angle, bool measure) {
        REQUIRE((*frames)->BeginFrame().has_value());
        if (upload)
        {
            auto uploaded = uploader.Upload(MakeSkinnedModel());
            REQUIRE(uploaded.has_value());
            model = std::move(*uploaded);
        }
        scene.bone_matrices = MakeBones(angle);
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        (*pass)->Prepare(scene, std::span<const GpuModel>(&*model, 1));
        const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
        if (measure)
        {
            allocations += after - before;
        }
        REQUIRE((*frames)->EndFrame().has_value());
    };
    frame(true, 0.7f, false);
    frame(false, 0.9f, false);
    frame(false, 0.9f, false);
    for (int32_t index = 0; index < 8; ++index)
    {
        frame(false, index % 2 == 0 ? 0.9f : 1.1f, true);
        frame(false, index % 2 == 0 ? 0.9f : 1.1f, true);
    }
    CHECK(allocations == 0);
    REQUIRE((*frames)->WaitIdle().has_value());
    uploader.Release(std::move(*model));
}

TEST_CASE("skinning: the history follows the entity when the order changes")
{
    RunSkinningFrames([](SkinningPass& pass, const auto& frame) {
        CHECK(frame({{1, 0.7f}, {2, 0.9f}}) == 2);
        Rhi::Buffer* const first = pass.GetDeformedBuffer(0, 0);
        Rhi::Buffer* const second = pass.GetDeformedBuffer(1, 0);
        REQUIRE(first != nullptr);
        REQUIRE(second != nullptr);

        // 前に 1 つ増えて、並びが入れ替わる。変形し直すのは、新しい 3 と、骨が変わった 2 だけ。
        CHECK(frame({{3, 1.1f}, {2, 1.3f}, {1, 0.7f}}) == 2);
        CHECK(pass.GetDeformedBuffer(2, 0) == first);
        CHECK(pass.GetPreviousDeformedBuffer(1, 0) == second);
        Rhi::Buffer* const moved = pass.GetDeformedBuffer(1, 0);
        REQUIRE(moved != nullptr);
        CHECK(moved != second);
        REQUIRE(pass.GetDeformedBuffer(0, 0) != nullptr);
        CHECK(pass.GetPreviousDeformedBuffer(0, 0) == pass.GetDeformedBuffer(0, 0));

        // 2 だけが残る。縮める前に、2 の結果を 0 番へ移す。
        CHECK(frame({{2, 1.3f}}) == 0);
        CHECK(pass.GetDeformedBuffer(0, 0) == moved);
    });
}

TEST_CASE("skinning: a remade entity does not use the old history")
{
    RunSkinningFrames([](SkinningPass& pass, const auto& frame) {
        CHECK(frame({{1, 0.7f}, {2, 0.9f}}) == 2);
        Rhi::Buffer* const second = pass.GetDeformedBuffer(1, 0);
        REQUIRE(second != nullptr);

        // 0 番が、同じモデルの別のエンティティに替わる。
        CHECK(frame({{4, 1.1f}, {2, 0.9f}}) == 1);
        REQUIRE(pass.GetDeformedBuffer(0, 0) != nullptr);
        CHECK(pass.GetPreviousDeformedBuffer(0, 0) == pass.GetDeformedBuffer(0, 0));
        CHECK(pass.GetDeformedBuffer(1, 0) == second);
    });
}

TEST_CASE("skinning: a static item does not get a removed character's vertices")
{
    RunSkinningFrames([](SkinningPass& pass, const auto& frame) {
        CHECK(frame({{1, 0.7f}}) == 1);
        Rhi::Buffer* const first = pass.GetDeformedBuffer(0, 0);
        REQUIRE(first != nullptr);

        CHECK(frame({{5, 0.0f, false}, {1, 0.7f}}) == 0);
        CHECK_FALSE(HasDeformed(pass, 0));
        CHECK(pass.GetDeformedBuffer(1, 0) == first);

        CHECK(frame({{5, 0.0f, false}, {6, 0.0f, false}}) == 0);
        CHECK_FALSE(HasDeformed(pass, 0));
        CHECK_FALSE(HasDeformed(pass, 1));
    });
}
