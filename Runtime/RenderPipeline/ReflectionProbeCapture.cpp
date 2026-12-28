#include "pch.h"
#include "RenderPipeline/ReflectionProbeCapture.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>

#include "Core/Log.h"
#include "RenderPipeline/AtmosphereLuts.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // 1 つ目の float4 に、数と、プローブのプリフィルタの UAV の番号。続けてプローブごとに 3 つ。
        constexpr size_t PROBE_FLOATS = (1 + 3 * MAX_REFLECTION_PROBES) * 4;

        Result<std::unique_ptr<Rhi::ComputePipelineState>> CreatePipeline(Rhi::Device& device,
                                                                          const Rhi::RootSignature& root,
                                                                          Rhi::ShaderCompiler& compiler,
                                                                          const std::filesystem::path& file,
                                                                          const char* entry)
        {
            auto shader = compiler.Compile(file, entry, Rhi::ShaderStage::Compute);
            if (!shader)
            {
                LogError(shader.error().message);
                return std::unexpected(E_FAIL);
            }
            return Rhi::ComputePipelineState::Create(device, root, *shader);
        }

        Result<std::unique_ptr<Rhi::Buffer>> CreateUavBuffer(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                             uint64_t texels)
        {
            auto buffer = Rhi::Buffer::Create(device, {.size_bytes = texels * HALF4_STRIDE,
                                                       .heap = Rhi::BufferHeap::Default,
                                                       .stride = HALF4_STRIDE,
                                                       .allow_unordered_access = true});
            if (!buffer)
            {
                return std::unexpected(buffer.error());
            }
            if (auto uav = (*buffer)->CreateUav(heap); !uav)
            {
                return std::unexpected(uav.error());
            }
            return buffer;
        }
    }

    ReflectionProbeCapture::ReflectionProbeCapture() = default;
    ReflectionProbeCapture::~ReflectionProbeCapture() = default;

    Result<std::unique_ptr<ReflectionProbeCapture>> ReflectionProbeCapture::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& heap, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        std::unique_ptr<ReflectionProbeCapture> capture(new ReflectionProbeCapture());
        auto probe_buffer = Rhi::Buffer::Create(
            device, {.size_bytes = PROBE_FLOATS * sizeof(float), .heap = Rhi::BufferHeap::Upload, .stride = 16});
        if (!probe_buffer)
        {
            return std::unexpected(probe_buffer.error());
        }
        if (auto srv = (*probe_buffer)->CreateSrv(heap); !srv)
        {
            return std::unexpected(srv.error());
        }
        capture->probe_buffer = std::move(*probe_buffer);
        auto cube = CreateUavBuffer(device, heap, uint64_t{MAX_REFLECTION_PROBES} * EnvironmentSizes::CUBE_TEXELS);
        auto prefilter =
            CreateUavBuffer(device, heap, uint64_t{MAX_REFLECTION_PROBES} * EnvironmentSizes::PrefilterTexels());
        if (!cube || !prefilter)
        {
            return std::unexpected(E_FAIL);
        }
        capture->cube = std::move(*cube);
        capture->prefilter = std::move(*prefilter);
        auto zero =
            Rhi::Buffer::Create(device, {.size_bytes = capture->prefilter->GetSize(), .heap = Rhi::BufferHeap::Upload});
        if (!zero)
        {
            return std::unexpected(zero.error());
        }
        capture->zero_upload = std::move(*zero);
        std::ranges::fill(capture->zero_upload->Map(), std::byte{0});
        const auto file = shader_directory / "Environment.hlsl";
        auto p0 = CreatePipeline(device, root, compiler, file, "ProbeFaceCopyMain");
        auto p1 = CreatePipeline(device, root, compiler, file, "PrefilterMain");
        if (!p0 || !p1)
        {
            return std::unexpected(E_FAIL);
        }
        capture->face_pipeline = std::move(*p0);
        capture->prefilter_pipeline = std::move(*p1);
        return capture;
    }

    void ReflectionProbeCapture::Update(std::span<const ReflectionProbeData> probes)
    {
        const uint32_t count = static_cast<uint32_t>(std::min<size_t>(probes.size(), MAX_REFLECTION_PROBES));
        if (probes.size() > MAX_REFLECTION_PROBES && !this->warned_overflow)
        {
            LogWarning(
                std::format("Reflection Probe が {} 個を超えています。超えた分は使いません。", MAX_REFLECTION_PROBES));
            this->warned_overflow = true;
        }
        std::array<float, PROBE_FLOATS> data = {};
        const uint32_t header[2] = {count, this->prefilter->GetUavIndex()};
        std::memcpy(data.data(), header, sizeof(header));
        for (uint32_t i = 0; i < count; ++i)
        {
            const ReflectionProbeData& p = probes[i];
            const float values[12] = {
                p.box_center.x,       p.box_center.y,       p.box_center.z,       p.box_projection ? 1.0f : 0.0f,
                p.box_size.x,         p.box_size.y,         p.box_size.z,         0.0f,
                p.capture_position.x, p.capture_position.y, p.capture_position.z, 0.0f};
            std::memcpy(data.data() + (1 + 3 * i) * 4, values, sizeof(values));
        }
        std::memcpy(this->probe_buffer->Map().data(), data.data(), sizeof(data));
    }

    bool ReflectionProbeCapture::BeginCapture(Rhi::CommandList& commands, std::span<const ReflectionProbeData> probes,
                                              const std::array<float, 32>& atmosphere_params)
    {
        const uint32_t count = static_cast<uint32_t>(std::min<size_t>(probes.size(), MAX_REFLECTION_PROBES));
        bool changed = !this->captured_valid || this->captured_atmosphere != atmosphere_params ||
                       this->captured_positions.size() != count;
        for (uint32_t i = 0; !changed && i < count; ++i)
        {
            const Float3& a = this->captured_positions[i];
            const Float3& b = probes[i].capture_position;
            changed = a.x != b.x || a.y != b.y || a.z != b.z;
        }
        if (!changed)
        {
            return false;
        }
        // 作ったままのバッファは 0 なので、最初の撮影では消さない。
        if (this->clear_requested && this->transitioned)
        {
            // CopyBufferToDefaultBuffer は、Common からの遷移を出し、写したあとを読む状態にする。
            commands.TransitionBuffer(*this->prefilter, Rhi::ResourceState::UnorderedAccess,
                                      Rhi::ResourceState::Common);
            commands.CopyBufferToDefaultBuffer(*this->zero_upload, 0, *this->prefilter, this->prefilter->GetSize());
            commands.TransitionBuffer(*this->prefilter, Rhi::ResourceState::AllShaderResource,
                                      Rhi::ResourceState::UnorderedAccess);
        }
        this->clear_requested = false;
        this->captured_valid = true;
        this->captured_atmosphere = atmosphere_params;
        this->captured_positions.clear();
        for (uint32_t i = 0; i < count; ++i)
        {
            this->captured_positions.push_back(probes[i].capture_position);
        }
        if (!this->transitioned)
        {
            commands.TransitionBuffer(*this->cube, Rhi::ResourceState::Common, Rhi::ResourceState::UnorderedAccess);
            commands.TransitionBuffer(*this->prefilter, Rhi::ResourceState::Common,
                                      Rhi::ResourceState::UnorderedAccess);
            this->transitioned = true;
        }
        return count > 0;
    }

    void ReflectionProbeCapture::CopyFace(Rhi::CommandList& commands, const Rhi::RootSignature& root, uint32_t probe,
                                          uint32_t face, uint32_t scene_color_srv)
    {
        // Environment.hlsl のルート定数: 1 キューブ 6 キューブの先頭 8 コピー元の Scene Color 9 面の番号。
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> env = {};
        env[1] = this->cube->GetUavIndex();
        env[6] = probe * EnvironmentSizes::CUBE_TEXELS;
        env[8] = scene_color_srv;
        env[9] = face;
        commands.SetComputePipeline(root, *this->face_pipeline);
        commands.SetComputeRootConstants(env);
        commands.Dispatch((EnvironmentSizes::CUBE * EnvironmentSizes::CUBE + 63) / 64, 1, 1);
        commands.UavBarrier(*this->cube);
    }

    void ReflectionProbeCapture::Prefilter(Rhi::CommandList& commands, const Rhi::RootSignature& root, uint32_t probe)
    {
        // Environment.hlsl のルート定数: 1 キューブ 4 プリフィルタ 6 キューブの先頭 7 プリフィルタの先頭。
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> env = {};
        env[1] = this->cube->GetUavIndex();
        env[4] = this->prefilter->GetUavIndex();
        env[6] = probe * EnvironmentSizes::CUBE_TEXELS;
        env[7] = probe * EnvironmentSizes::PrefilterTexels();
        commands.SetComputePipeline(root, *this->prefilter_pipeline);
        commands.SetComputeRootConstants(env);
        commands.Dispatch((EnvironmentSizes::PrefilterTexels() + 63) / 64, 1, 1);
        commands.UavBarrier(*this->prefilter);
    }
}
