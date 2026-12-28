#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ModelData.h"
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

    constexpr uint32_t BONE_COUNT = 3;
    constexpr uint32_t VERTEX_COUNT = 300;

    float NextRandom(uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    }

    // 固定のシードの頂点。1 本の骨に 100% の重みを乗せ、骨ごとに動きが違うようにする。
    Asset::ModelData MakeModel()
    {
        Asset::MeshPrimitive primitive;
        uint32_t state = 20261125;
        for (uint32_t index = 0; index < VERTEX_COUNT; ++index)
        {
            Asset::Vertex vertex;
            vertex.position = {NextRandom(state) * 2.0f - 1.0f, NextRandom(state) * 2.0f, NextRandom(state) - 0.5f};
            vertex.normal = {0.0f, 1.0f, 0.0f};
            vertex.uv = {NextRandom(state), NextRandom(state)};
            primitive.vertices.push_back(vertex);
            Asset::SkinVertex skin;
            skin.joints[0] = static_cast<uint16_t>(index % BONE_COUNT);
            skin.weights[0] = 1.0f;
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

    std::vector<Matrix4x4> MakeBones(float angle)
    {
        std::vector<Matrix4x4> bones;
        for (uint32_t bone = 0; bone < BONE_COUNT; ++bone)
        {
            const float theta = angle + 0.4f * static_cast<float>(bone);
            const Float4 rotation = {0.0f, std::sin(theta * 0.5f), 0.0f, std::cos(theta * 0.5f)};
            bones.push_back(Multiply(MakeRotation(rotation), MakeTranslation({0.3f * bone, 0.0f, 0.1f})));
        }
        return bones;
    }

    struct RunResult
    {
        std::vector<Asset::Vertex> current;
        std::vector<Asset::Vertex> previous;
        std::vector<uint32_t> dispatch_counts;
        uint64_t debug_messages = 0;
    };

    // 角度の並びを 1 フレームずつ流し、最後のフレームで今と前のバッファを読み戻す。
    // discard_frame があれば、その番号（0 始まり）のフレームの Prepare の前に、履歴を捨てる。
    RunResult Run(const std::vector<float>& angles, std::optional<size_t> discard_frame = std::nullopt)
    {
        RunResult result;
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
        const auto read_current = Rhi::ReadbackBuffer::CreateForBuffer(device, VERTEX_COUNT * sizeof(Asset::Vertex));
        const auto read_previous = Rhi::ReadbackBuffer::CreateForBuffer(device, VERTEX_COUNT * sizeof(Asset::Vertex));
        REQUIRE(read_current.has_value());
        REQUIRE(read_previous.has_value());

        RenderScene scene;
        RenderMeshItem item;
        item.bone_first = 0;
        item.bone_count = BONE_COUNT;
        scene.meshes.push_back(item);
        std::optional<GpuModel> model;

        for (size_t frame = 0; frame < angles.size(); ++frame)
        {
            scene.bone_matrices = MakeBones(angles[frame]);
            REQUIRE((*frames)->BeginFrame().has_value());
            if (frame == 0)
            {
                auto uploaded = uploader.Upload(MakeModel());
                REQUIRE(uploaded.has_value());
                model = std::move(*uploaded);
            }
            if (discard_frame == frame)
            {
                (*pass)->DiscardHistory();
            }
            (*pass)->Prepare(scene, std::span<const GpuModel>(&*model, 1));
            result.dispatch_counts.push_back((*pass)->GetDispatchCount());
            RenderGraph::RenderGraph graph;
            (*pass)->AddPass(graph);
            graph.Compile();
            Rhi::CommandList& commands = (*frames)->GetCommandList();
            REQUIRE((*timer)->BeginFrame(commands).has_value());
            REQUIRE(graph.Execute(**pool, commands, markers, **timer).has_value());
            (*timer)->EndFrame(commands);
            if (frame + 1 == angles.size())
            {
                Rhi::Buffer* current = (*pass)->GetDeformedBuffer(0, 0);
                Rhi::Buffer* previous = (*pass)->GetPreviousDeformedBuffer(0, 0);
                REQUIRE(current != nullptr);
                REQUIRE(previous != nullptr);
                // 2 本とも描画で読める状態（AllShaderResource）で終わっている。読み戻しの前に UAV へ戻す。
                commands.TransitionBuffer(*current, Rhi::ResourceState::AllShaderResource,
                                          Rhi::ResourceState::UnorderedAccess);
                if (previous != current)
                {
                    commands.TransitionBuffer(*previous, Rhi::ResourceState::AllShaderResource,
                                              Rhi::ResourceState::UnorderedAccess);
                }
                commands.CopyBufferToReadback(*current, **read_current);
                commands.CopyBufferToReadback(*previous, **read_previous);
            }
            REQUIRE((*frames)->EndFrame().has_value());
        }
        REQUIRE((*frames)->WaitIdle().has_value());
        const auto current_bytes = (*read_current)->Read();
        const auto previous_bytes = (*read_previous)->Read();
        REQUIRE(current_bytes.has_value());
        REQUIRE(previous_bytes.has_value());
        result.current.resize(VERTEX_COUNT);
        result.previous.resize(VERTEX_COUNT);
        std::memcpy(result.current.data(), current_bytes->data(), VERTEX_COUNT * sizeof(Asset::Vertex));
        std::memcpy(result.previous.data(), previous_bytes->data(), VERTEX_COUNT * sizeof(Asset::Vertex));
        result.debug_messages = device.GetDebugMessageCount();
        uploader.Release(std::move(*model));
        return result;
    }

    double MaxError(const std::vector<Asset::Vertex>& gpu_vertices, const std::vector<Float3>& cpu)
    {
        double max_error = 0.0;
        for (uint32_t index = 0; index < VERTEX_COUNT; ++index)
        {
            max_error = std::max({max_error, std::abs(double{gpu_vertices[index].position.x} - cpu[index].x),
                                  std::abs(double{gpu_vertices[index].position.y} - cpu[index].y),
                                  std::abs(double{gpu_vertices[index].position.z} - cpu[index].z)});
        }
        return max_error;
    }
}

TEST_CASE("SkinnedVertexHistory keeps the previous pose after two deforms")
{
    const RunResult result = Run({0.3f, 0.9f});
    const Asset::ModelData source = MakeModel();
    const Asset::MeshPrimitive& primitive = source.meshes[0].primitives[0];
    const auto pose_a = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(0.3f));
    const auto pose_b = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(0.9f));
    CHECK(result.dispatch_counts == std::vector<uint32_t>{1, 1});
    CHECK(MaxError(result.previous, pose_a) <= SDEngine::Tests::GetTolerance("skinning_position"));
    CHECK(MaxError(result.current, pose_b) <= SDEngine::Tests::GetTolerance("skinning_position"));
    // 2 つのポーズは区別できる（入れ替えが空振りしていない）。
    CHECK(MaxError(result.previous, pose_b) > 1e-3);
    CHECK(result.debug_messages == 0);
}

TEST_CASE("SkinnedVertexHistory makes previous equal current on a frame without deform")
{
    // 3 フレーム目は骨が同じ（変形しない）。前 = 今 = ポーズ B になる。
    const RunResult result = Run({0.3f, 0.9f, 0.9f});
    const Asset::ModelData source = MakeModel();
    const Asset::MeshPrimitive& primitive = source.meshes[0].primitives[0];
    const auto pose_b = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(0.9f));
    CHECK(result.dispatch_counts == std::vector<uint32_t>{1, 1, 0});
    CHECK(MaxError(result.current, pose_b) <= SDEngine::Tests::GetTolerance("skinning_position"));
    CHECK(MaxError(result.previous, pose_b) <= SDEngine::Tests::GetTolerance("skinning_position"));
    CHECK(result.debug_messages == 0);
}

TEST_CASE("SkinnedVertexHistory: a discard makes previous equal current on the next deform")
{
    const Asset::ModelData source = MakeModel();
    const Asset::MeshPrimitive& primitive = source.meshes[0].primitives[0];
    const double tolerance = SDEngine::Tests::GetTolerance("skinning_position");
    SUBCASE("the pose changes on the discarded frame")
    {
        const RunResult result = Run({0.3f, 0.9f, 1.5f}, 2);
        const auto pose_c = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(1.5f));
        CHECK(result.dispatch_counts == std::vector<uint32_t>{1, 1, 1});
        CHECK(MaxError(result.current, pose_c) <= tolerance);
        // 捨てる前のポーズ（0.9）が、前に残っていない。
        CHECK(MaxError(result.previous, pose_c) <= tolerance);
        CHECK(result.debug_messages == 0);
    }
    SUBCASE("the pose is the same on the discarded frame")
    {
        // 骨が同じでも、捨てたあとは変形し直す。
        const RunResult result = Run({0.3f, 0.3f}, 1);
        const auto pose_a = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(0.3f));
        CHECK(result.dispatch_counts == std::vector<uint32_t>{1, 1});
        CHECK(MaxError(result.current, pose_a) <= tolerance);
        CHECK(MaxError(result.previous, pose_a) <= tolerance);
        CHECK(result.debug_messages == 0);
    }
}

TEST_CASE("SkinnedVertexHistory: history works again after a discard")
{
    const RunResult result = Run({0.3f, 0.9f, 1.5f}, 1);
    const Asset::ModelData source = MakeModel();
    const Asset::MeshPrimitive& primitive = source.meshes[0].primitives[0];
    const auto pose_b = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(0.9f));
    const auto pose_c = SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, MakeBones(1.5f));
    CHECK(MaxError(result.previous, pose_b) <= SDEngine::Tests::GetTolerance("skinning_position"));
    CHECK(MaxError(result.current, pose_c) <= SDEngine::Tests::GetTolerance("skinning_position"));
    CHECK(result.debug_messages == 0);
}
