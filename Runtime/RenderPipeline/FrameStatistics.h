#pragma once

#include <cstdint>
#include <memory>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/DescriptorHeap.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class ComputePipelineState;
    class Device;
    class ReadbackBuffer;
    class RootSignature;
}

namespace SDEngine::RenderPipeline
{
    struct FrameStatisticsResult
    {
        uint32_t nan_count = 0;
        uint32_t inf_count = 0;
        // NaN と Inf の画素を除いた Rec.709 輝度の和を、全画素数で割った値。
        float mean_luminance = 0.0f;
    };

    // 色のテクスチャの NaN と Inf の画素の数と平均輝度を GPU で数え、読み戻す（通し再生の検証用）。
    class FrameStatistics
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<FrameStatistics>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root);
        ~FrameStatistics();
        FrameStatistics(const FrameStatistics&) = delete;
        FrameStatistics& operator=(const FrameStatistics&) = delete;

        // color_srv の width x height 画素を数え、読み戻しのバッファへ写す。記録の前に記述子ヒープを設定しておく。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::RootSignature& root,
                    RenderHardwareInterface::DescriptorIndex color_srv, uint32_t width, uint32_t height);
        // Record を GPU が終えてから呼ぶ。確保しない。
        [[nodiscard]] Result<FrameStatisticsResult> Read() const;

      private:
        FrameStatistics();

        std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> readback;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
        bool is_unordered_access = false;
    };

    // color（width x height）を数えるパスを足す。カリングしない。
    void AddFrameStatisticsPass(RenderGraph::RenderGraph& graph, FrameStatistics& statistics,
                                RenderHardwareInterface::DescriptorHeap& heap,
                                const RenderHardwareInterface::RootSignature& root, RenderGraph::TextureHandle color,
                                uint32_t width, uint32_t height);
}
