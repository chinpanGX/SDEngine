#include "pch.h"

#include "RenderHardwareInterface/CommandList.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderHardwareInterface
{
    CommandList::~CommandList() = default;

    Result<std::unique_ptr<CommandList>> CommandList::Create(Device& device)
    {
        std::unique_ptr<CommandList> commands(new CommandList());
        ID3D12Device* d3d12_device = device.GetD3D12Device();
        HRESULT hr =
            d3d12_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commands->allocator));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        hr = d3d12_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, commands->allocator.Get(), nullptr,
                                             IID_PPV_ARGS(&commands->list));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        // 作った直後は記録中なので、閉じて Begin から使う形にそろえる。
        hr = commands->list->Close();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return commands;
    }

    Result<void> CommandList::Begin()
    {
        HRESULT hr = this->allocator->Reset();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        hr = this->list->Reset(this->allocator.Get(), nullptr);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }

    Result<void> CommandList::End()
    {
        const HRESULT hr = this->list->Close();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }

    void CommandList::Transition(Texture& texture, uint32_t state)
    {
        if (texture.GetState() == state)
        {
            return;
        }
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture.GetResource();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(texture.GetState());
        barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(state);
        this->list->ResourceBarrier(1, &barrier);
        texture.SetState(state);
    }

    void CommandList::ClearRenderTarget(Texture& texture, const std::array<float, 4>& color)
    {
        this->Transition(texture, D3D12_RESOURCE_STATE_RENDER_TARGET);
        this->list->ClearRenderTargetView(texture.GetRtv(), color.data(), 0, nullptr);
    }

    void CommandList::CopyTextureToReadback(Texture& texture, const ReadbackBuffer& readback)
    {
        Check(texture.GetWidth() == readback.GetWidth() && texture.GetHeight() == readback.GetHeight(),
              "読み戻しのバッファとテクスチャの大きさが違う");
        this->Transition(texture, D3D12_RESOURCE_STATE_COPY_SOURCE);

        D3D12_TEXTURE_COPY_LOCATION destination = {};
        destination.pResource = readback.GetResource();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        destination.PlacedFootprint.Footprint.Format = Detail::ToDxgiFormat(texture.GetFormat());
        destination.PlacedFootprint.Footprint.Width = texture.GetWidth();
        destination.PlacedFootprint.Footprint.Height = texture.GetHeight();
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = readback.GetRowPitch();

        D3D12_TEXTURE_COPY_LOCATION source = {};
        source.pResource = texture.GetResource();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;

        this->list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }

    ID3D12GraphicsCommandList* CommandList::GetD3D12CommandList() const noexcept
    {
        return this->list.Get();
    }
}
