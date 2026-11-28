#include "pch.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"

#include <array>
#include <bit>
#include <cstddef>
#include <span>

#include <cstring>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    ColorGradingLut::ColorGradingLut() = default;
    ColorGradingLut::~ColorGradingLut() = default;

    Result<std::unique_ptr<ColorGradingLut>> ColorGradingLut::Create(RenderHardwareInterface::Device& device,
                                                                     RenderHardwareInterface::DescriptorHeap& heap,
                                                                     const RenderHardwareInterface::RootSignature& root,
                                                                     RenderHardwareInterface::ShaderCompiler& compiler,
                                                                     const std::filesystem::path& shader_directory)
    {
        auto shader = compiler.Compile(shader_directory / "PostProcess" / "ColorGradingLut.hlsl", "CSMain",
                                       RenderHardwareInterface::ShaderStage::Compute);
        if (!shader)
        {
            return std::unexpected(E_FAIL); // シェーダのコンパイル失敗（詳細はログ）
        }
        auto pipeline = RenderHardwareInterface::ComputePipelineState::Create(device, root, *shader);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        auto texture = RenderHardwareInterface::Texture::Create3D(device, SIZE, SIZE, SIZE,
                                                                  RenderHardwareInterface::Format::Rgba16Float, true);
        if (!texture)
        {
            return std::unexpected(texture.error());
        }
        if (auto uav = (*texture)->CreateUav(heap); !uav)
        {
            return std::unexpected(uav.error());
        }
        if (auto srv = (*texture)->CreateSrv(heap); !srv)
        {
            return std::unexpected(srv.error());
        }
        std::unique_ptr<ColorGradingLut> lut(new ColorGradingLut());
        for (auto& buffer : lut->effect_buffers)
        {
            auto created = RenderHardwareInterface::Buffer::Create(
                device, {.size_bytes = COLOR_GRADING_EFFECT_WORDS * sizeof(uint32_t),
                         .heap = RenderHardwareInterface::BufferHeap::Upload});
            if (!created)
            {
                return std::unexpected(created.error());
            }
            if (auto srv = (*created)->CreateSrv(heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            buffer = std::move(*created);
        }
        lut->texture = std::move(*texture);
        lut->pipeline = std::move(*pipeline);
        return lut;
    }

    bool ColorGradingLut::Bake(RenderHardwareInterface::CommandList& commands,
                               const RenderHardwareInterface::DescriptorHeap& heap,
                               const RenderHardwareInterface::RootSignature& root,
                               const ColorGradingParameters& parameters, uint64_t stack_hash)
    {
        if (this->bake_count > 0 && stack_hash == this->last_hash)
        {
            return false;
        }
        this->last_hash = stack_hash;
        ++this->bake_count;

        std::array<uint32_t, RenderHardwareInterface::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = this->texture->GetUavIndex();
        constants[1] = static_cast<uint32_t>(parameters.tonemapping_mode);
        constants[2] = std::bit_cast<uint32_t>(parameters.lms_balance[0]);
        constants[3] = std::bit_cast<uint32_t>(parameters.lms_balance[1]);
        constants[4] = std::bit_cast<uint32_t>(parameters.lms_balance[2]);
        constants[5] = std::bit_cast<uint32_t>(parameters.contrast);
        constants[6] = std::bit_cast<uint32_t>(parameters.color_filter[0]);
        constants[7] = std::bit_cast<uint32_t>(parameters.color_filter[1]);
        constants[8] = std::bit_cast<uint32_t>(parameters.color_filter[2]);
        constants[9] = std::bit_cast<uint32_t>(parameters.hue_shift);
        constants[10] = std::bit_cast<uint32_t>(parameters.saturation);
        constants[11] = SIZE;

        RenderHardwareInterface::Buffer& effects = *this->effect_buffers[this->effect_buffer_cursor];
        this->effect_buffer_cursor = (this->effect_buffer_cursor + 1) % EFFECT_BUFFER_COUNT;
        std::array<uint32_t, COLOR_GRADING_EFFECT_WORDS> words;
        PackColorGradingEffects(parameters, words.data());
        std::memcpy(effects.Map().data(), words.data(), sizeof(words));
        constants[12] = effects.GetSrvIndex();

        commands.TransitionToUnorderedAccess(*this->texture);
        commands.SetDescriptorHeaps(heap);
        commands.SetComputePipeline(root, *this->pipeline);
        commands.SetComputeRootConstants(constants);
        commands.Dispatch(SIZE / 8, SIZE / 8, SIZE / 8);
        commands.TransitionToShaderResource(*this->texture);
        return true;
    }

    uint32_t ColorGradingLut::GetBakeCount() const noexcept
    {
        return this->bake_count;
    }

    RenderHardwareInterface::Texture& ColorGradingLut::GetTexture() noexcept
    {
        return *this->texture;
    }

    bool ColorGradingLut::NeedsBake(uint64_t stack_hash) const noexcept
    {
        return this->bake_count == 0 || stack_hash != this->last_hash;
    }

    bool AddColorGradingLutPass(RenderGraph::RenderGraph& graph, ColorGradingLut& lut,
                                const RenderHardwareInterface::DescriptorHeap& heap,
                                const RenderHardwareInterface::RootSignature& root,
                                const ColorGradingParameters& parameters, uint64_t stack_hash)
    {
        if (!lut.NeedsBake(stack_hash))
        {
            return false; // 前に焼いた LUT をそのまま読む
        }
        // グラフのリソースを読み書きしない（LUT はグラフの外）ので、消されないようにする。
        graph.AddPass(
            "Color Grading LUT", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [target = &lut, heap_pointer = &heap, root_pointer = &root, source = &parameters,
             stack_hash](RenderGraph::RenderGraphContext& context) {
                target->Bake(context.GetCommandList(), *heap_pointer, *root_pointer, *source, stack_hash);
            });
        return true;
    }
}
