#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>

#include <wrl/client.h>

#include "Core/Result.h"

struct ID3D12CommandAllocator;
struct ID3D12GraphicsCommandList;

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class RootSignature;
    class GraphicsPipelineState;
    class Device;
    class Texture;
    class ReadbackBuffer;

    // アロケータを 1 つしか持たないので、Begin は前の記録を GPU が終えてから呼ぶ（プールは FR-RHI-03）。
    // 各コマンドは、テクスチャを要る状態へ自動で遷移させる（呼び出し側が状態を覚えなくてよいように）。
    class CommandList
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<CommandList>> Create(Device& device);

        ~CommandList();
        CommandList(const CommandList&) = delete;
        CommandList& operator=(const CommandList&) = delete;

        [[nodiscard]] Result<void> Begin();
        [[nodiscard]] Result<void> End();

        // state は D3D12_RESOURCE_STATES。
        void Transition(Texture& texture, uint32_t state);
        void ClearRenderTarget(Texture& texture, const std::array<float, 4>& color);
        // DIRECTLY_INDEXED のルートシグネチャは、結びつけたヒープを求めるので SetPipeline より先に呼ぶ。
        void SetDescriptorHeaps(const DescriptorHeap& heap);
        void SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& target);
        void SetRootConstants(std::span<const float> values);
        void SetViewportAndScissor(uint32_t width, uint32_t height);
        void Draw(uint32_t vertex_count);
        void CopyTextureToReadback(Texture& texture, const ReadbackBuffer& readback);

        [[nodiscard]] ID3D12GraphicsCommandList* GetD3D12CommandList() const noexcept;

      private:
        CommandList() = default;

        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    };
}
