#include "pch.h"

#include "RenderPipeline/PostProcess/ExposureState.h"

#include <array>
#include <bit>
#include <cstring>

#include "Core/Log.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        using Constants = std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT>;

        uint32_t Bits(float value) noexcept
        {
            return std::bit_cast<uint32_t>(value);
        }

        Result<std::unique_ptr<Rhi::ComputePipelineState>> CreateCompute(Rhi::Device& device,
                                                                         const Rhi::RootSignature& root,
                                                                         Rhi::ShaderCompiler& compiler,
                                                                         const std::filesystem::path& file)
        {
            auto shader = compiler.Compile(file, "CSMain", Rhi::ShaderStage::Compute);
            if (!shader)
            {
                LogError(shader.error().message);
                return std::unexpected(E_FAIL);
            }
            return Rhi::ComputePipelineState::Create(device, root, *shader);
        }
    }

    ExposureSettings MakeExposureSettings(const VolumeStack& stack, float camera_ev100, float delta_seconds,
                                          float post_exposure_scale, bool& unimplemented_warned)
    {
        const Exposure& exposure = stack.Get<Exposure>();
        if (exposure.IsActive() && !unimplemented_warned &&
            (exposure.use_mask.value || exposure.use_procedural_mask.value || exposure.use_curve_remapping.value ||
             exposure.luminance_source.value != ExposureLuminanceSource::ColorBuffer))
        {
            unimplemented_warned = true;
            LogWarning("Exposure の Mask、Procedural、Luminance Source（Color Buffer 以外）、Curve Remapping は未実装。"
                       "無視する");
        }
        ExposureSettings settings;
        settings.mode = exposure.IsActive() ? static_cast<int32_t>(exposure.mode.value)
                                            : static_cast<int32_t>(ExposureMode::PhysicalCamera);
        settings.metering_mode = static_cast<int32_t>(exposure.metering_mode.value);
        settings.direct_ev =
            settings.mode == static_cast<int32_t>(ExposureMode::Fixed) ? exposure.fixed_exposure.value : camera_ev100;
        settings.compensation = exposure.compensation.value;
        settings.limit_min = exposure.limit_min.value;
        settings.limit_max = exposure.limit_max.value;
        settings.low_percent = exposure.histogram_percentage_low.value;
        settings.high_percent = exposure.histogram_percentage_high.value;
        settings.adaptation_mode = static_cast<int32_t>(exposure.adaptation_mode.value);
        settings.speed_dark_to_light = exposure.adaptation_speed_dark_to_light.value;
        settings.speed_light_to_dark = exposure.adaptation_speed_light_to_dark.value;
        settings.delta_seconds = delta_seconds;
        settings.post_exposure_scale = post_exposure_scale;
        return settings;
    }

    ExposureState::ExposureState() = default;
    ExposureState::~ExposureState() = default;

    Result<std::unique_ptr<ExposureState>> ExposureState::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                 const Rhi::RootSignature& root)
    {
        std::unique_ptr<ExposureState> result(new ExposureState());
        auto buffer = Rhi::Buffer::Create(
            device,
            {.size_bytes = EXPOSURE_BUFFER_SIZE, .heap = Rhi::BufferHeap::Default, .allow_unordered_access = true});
        if (!buffer)
        {
            return std::unexpected(buffer.error());
        }
        result->buffer = std::move(*buffer);
        if (const auto srv = result->buffer->CreateSrv(heap); !srv)
        {
            return std::unexpected(srv.error());
        }
        if (const auto uav = result->buffer->CreateUav(heap); !uav)
        {
            return std::unexpected(uav.error());
        }
        const auto directory = Rhi::GetShaderDirectory();
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        auto histogram = CreateCompute(device, root, compiler, *directory / "PostProcess" / "ExposureHistogram.hlsl");
        if (!histogram)
        {
            return std::unexpected(histogram.error());
        }
        result->histogram_pipeline = std::move(*histogram);
        auto adapt = CreateCompute(device, root, compiler, *directory / "PostProcess" / "ExposureAdapt.hlsl");
        if (!adapt)
        {
            return std::unexpected(adapt.error());
        }
        result->adapt_pipeline = std::move(*adapt);
        for (auto& readback : result->ev_readbacks)
        {
            auto created = Rhi::ReadbackBuffer::CreateForBuffer(device, EXPOSURE_OFFSET_EV + sizeof(float));
            if (!created)
            {
                return std::unexpected(created.error());
            }
            readback = std::move(*created);
        }
        auto zero = Rhi::Buffer::Create(device, {.size_bytes = EXPOSURE_BUFFER_SIZE, .heap = Rhi::BufferHeap::Upload});
        if (!zero)
        {
            return std::unexpected(zero.error());
        }
        result->zero_upload = std::move(*zero);
        std::ranges::fill(result->zero_upload->Map(), std::byte{0});
        return result;
    }

    void ExposureState::SetFrame(const ExposureSettings& new_settings, uint32_t new_width, uint32_t new_height)
    {
        this->frame_settings = new_settings;
        this->frame_width = new_width;
        this->frame_height = new_height;
    }

    Rhi::DescriptorIndex ExposureState::GetSrvIndex() const noexcept
    {
        return this->buffer->GetSrvIndex();
    }

    Rhi::Buffer& ExposureState::GetBuffer() noexcept
    {
        return *this->buffer;
    }

    void ExposureState::Transition(Rhi::CommandList& commands, Rhi::ResourceState after)
    {
        if (this->state != after)
        {
            commands.TransitionBuffer(*this->buffer, this->state, after);
            this->state = after;
        }
    }

    void ExposureState::RequestReset() noexcept
    {
        this->reset_requested = true;
        // 輪に残る読み戻しは、前のシーンの EV。1 周するまで読まない。
        this->ev_readback_count = 0;
    }

    void ExposureState::RecordReset(Rhi::CommandList& commands)
    {
        if (!this->reset_requested)
        {
            return;
        }
        // CopyBufferToDefaultBuffer は、Common からの遷移を出し、写したあとを読む状態にする。
        this->Transition(commands, Rhi::ResourceState::Common);
        commands.CopyBufferToDefaultBuffer(*this->zero_upload, 0, *this->buffer, EXPOSURE_BUFFER_SIZE);
        this->state = Rhi::ResourceState::AllShaderResource;
        this->reset_requested = false;
    }

    void ExposureState::RecordPrepare(Rhi::CommandList& commands)
    {
        this->Transition(commands, Rhi::ResourceState::AllShaderResource);
    }

    void ExposureState::RecordHistogram(Rhi::CommandList& commands, const Rhi::RootSignature& root,
                                        Rhi::DescriptorIndex scene_color_srv, uint32_t width, uint32_t height,
                                        const ExposureSettings& settings,
                                        std::optional<Rhi::DescriptorIndex> background_depth_srv)
    {
        this->Transition(commands, Rhi::ResourceState::UnorderedAccess);
        Constants values = {};
        values[0] = this->buffer->GetUavIndex();
        values[1] = scene_color_srv;
        values[2] = width;
        values[3] = height;
        values[4] = Bits(EXPOSURE_HISTOGRAM_EV_MIN);
        values[5] = Bits(EXPOSURE_HISTOGRAM_EV_MAX);
        values[6] = static_cast<uint32_t>(settings.metering_mode);
        values[7] = background_depth_srv.value_or(0);
        values[8] = background_depth_srv.has_value() ? 1u : 0u;
        commands.SetComputePipeline(root, *this->histogram_pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch((width + 15) / 16, (height + 15) / 16, 1);
        commands.UavBarrier(*this->buffer);
    }

    void ExposureState::RecordAdapt(Rhi::CommandList& commands, const Rhi::RootSignature& root,
                                    const ExposureSettings& settings)
    {
        this->Transition(commands, Rhi::ResourceState::UnorderedAccess);
        Constants values = {};
        values[0] = this->buffer->GetUavIndex();
        values[1] = static_cast<uint32_t>(settings.mode);
        values[2] = Bits(settings.direct_ev);
        values[3] = Bits(EXPOSURE_HISTOGRAM_EV_MIN);
        values[4] = Bits(EXPOSURE_HISTOGRAM_EV_MAX);
        values[5] = Bits(settings.low_percent);
        values[6] = Bits(settings.high_percent);
        values[7] = Bits(settings.limit_min);
        values[8] = Bits(settings.limit_max);
        values[9] = Bits(settings.compensation);
        values[10] = Bits(settings.delta_seconds);
        values[11] = Bits(settings.speed_dark_to_light);
        values[12] = Bits(settings.speed_light_to_dark);
        values[13] = static_cast<uint32_t>(settings.adaptation_mode);
        values[14] = Bits(settings.post_exposure_scale);
        values[15] = Bits(settings.background_color[0]);
        values[16] = Bits(settings.background_color[1]);
        values[17] = Bits(settings.background_color[2]);
        commands.SetComputePipeline(root, *this->adapt_pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch(1, 1, 1);
        commands.UavBarrier(*this->buffer);
        this->Transition(commands, Rhi::ResourceState::AllShaderResource);
    }

    void ExposureState::RecordCopyToReadback(Rhi::CommandList& commands, const Rhi::ReadbackBuffer& readback)
    {
        this->Transition(commands, Rhi::ResourceState::UnorderedAccess);
        commands.CopyBufferToReadback(*this->buffer, readback);
        this->Transition(commands, Rhi::ResourceState::AllShaderResource);
    }

    std::optional<float> ExposureState::RecordEvReadback(Rhi::CommandList& commands)
    {
        const Rhi::ReadbackBuffer& slot = *this->ev_readbacks[this->ev_readback_count % this->ev_readbacks.size()];
        std::optional<float> ev;
        if (this->ev_readback_count >= this->ev_readbacks.size())
        {
            // 毎フレーム通るので、確保しないようにメンバのバッファへ読む（NFR-11）。
            if (const auto read = slot.ReadInto(this->ev_readback_bytes); read)
            {
                float value = 0.0f;
                std::memcpy(&value, this->ev_readback_bytes.data() + EXPOSURE_OFFSET_EV, sizeof(float));
                ev = value;
            }
        }
        this->RecordCopyToReadback(commands, slot);
        ++this->ev_readback_count;
        return ev;
    }

    void AddExposureEvReadbackPass(RenderGraph::RenderGraph& graph, ExposureState& exposure, float& ev100)
    {
        ExposureState* state = &exposure;
        float* ev_pointer = &ev100;
        graph.AddPass(
            "Exposure EV Readback", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [state, ev_pointer](RenderGraph::RenderGraphContext& context) {
                if (const auto ev = state->RecordEvReadback(context.GetCommandList()))
                {
                    *ev_pointer = *ev;
                }
            });
    }

    void AddExposurePreparePass(RenderGraph::RenderGraph& graph, ExposureState& exposure, Rhi::DescriptorHeap& heap,
                                const Rhi::RootSignature& root)
    {
        ExposureState* state = &exposure;
        Rhi::DescriptorHeap* heap_pointer = &heap;
        const Rhi::RootSignature* root_pointer = &root;
        // 露出のバッファは、フレームの定数を通して、色を出すほとんどのパスが読む。読むパスの全部に宣言を足す
        // 代わりに、パスの外ではいつも読む状態のバッファとして取り込む。UAV にして書く遷移と、読む状態に戻す
        // 遷移は、このパスの中の RecordAdapt と RecordPrepare が出す（最初のフレームの遷移も同じ）。
        const RenderGraph::BufferHandle buffer =
            graph.ImportBuffer("Exposure", {.initial_state = Rhi::ResourceState::AllShaderResource,
                                            .final_state = Rhi::ResourceState::AllShaderResource});
        graph.SetImportedBuffer(buffer, exposure.GetBuffer());
        graph.AddPass(
            "Exposure Prepare",
            [buffer](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                // 書く宣言で、このバッファを読むと宣言したパスがこのパスを待つ。状態はパスの前後で変わらない。
                builder.Write(buffer, RenderGraph::Access::ComputeShaderRead);
            },
            [state, heap_pointer, root_pointer](RenderGraph::RenderGraphContext& context) {
                context.GetCommandList().SetDescriptorHeaps(*heap_pointer);
                state->RecordReset(context.GetCommandList());
                // Fixed と Physical Camera の露出は、シーンの色を見ずに決まる。照明の前に書かないと、露出を変えた
                // フレーム（最初のフレームを含む）で、露出を掛けずに書く項（MToon の GI、Emission、MatCap、Rim）だけが
                // Uber の倍率を受けて、明るさが変わる。設定は、このグラフに適応のパスを足したときの値。
                if (state->GetSettings().mode != static_cast<int32_t>(ExposureMode::Automatic))
                {
                    state->RecordAdapt(context.GetCommandList(), *root_pointer, state->GetSettings());
                }
                state->RecordPrepare(context.GetCommandList());
            });
    }

    void AddExposurePasses(RenderGraph::RenderGraph& graph, ExposureState& exposure, Rhi::DescriptorHeap& heap,
                           const Rhi::RootSignature& root, const ExposureSettings& settings, uint32_t width,
                           uint32_t height, RenderGraph::TextureHandle scene_color,
                           RenderGraph::TextureHandle background_depth)
    {
        ExposureState* state = &exposure;
        Rhi::DescriptorHeap* heap_pointer = &heap;
        const Rhi::RootSignature* root_pointer = &root;
        state->SetFrame(settings, width, height);
        if (settings.mode == static_cast<int32_t>(ExposureMode::Automatic))
        {
            graph.AddPass(
                "Exposure Histogram",
                [scene_color, background_depth](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(scene_color, RenderGraph::Access::ComputeShaderRead);
                    if (background_depth.IsValid())
                    {
                        builder.Read(background_depth, RenderGraph::Access::ComputeShaderRead);
                    }
                    builder.AllowPassCulling(false);
                },
                [state, heap_pointer, root_pointer, scene_color,
                 background_depth](RenderGraph::RenderGraphContext& context) {
                    context.GetCommandList().SetDescriptorHeaps(*heap_pointer);
                    const std::optional<Rhi::DescriptorIndex> background_depth_srv =
                        background_depth.IsValid() ? std::optional(context.GetSrvIndex(background_depth))
                                                   : std::nullopt;
                    state->RecordHistogram(context.GetCommandList(), *root_pointer, context.GetSrvIndex(scene_color),
                                           state->GetWidth(), state->GetHeight(), state->GetSettings(),
                                           background_depth_srv);
                });
        }
        graph.AddPass(
            "Exposure Adapt", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [state, heap_pointer, root_pointer](RenderGraph::RenderGraphContext& context) {
                context.GetCommandList().SetDescriptorHeaps(*heap_pointer);
                state->RecordAdapt(context.GetCommandList(), *root_pointer, state->GetSettings());
            });
    }
}
