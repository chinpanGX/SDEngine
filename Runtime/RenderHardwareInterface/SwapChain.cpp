#include "pch.h"

#include "RenderHardwareInterface/SwapChain.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderHardwareInterface
{
    SwapChain::~SwapChain() = default;

    Result<std::unique_ptr<SwapChain>> SwapChain::Create(Device& device, HWND__* window, uint32_t width,
                                                         uint32_t height)
    {
        Check(window != nullptr, "スワップチェーンを作るウィンドウが null");

        DXGI_SWAP_CHAIN_DESC1 desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.Format = Detail::ToDxgiFormat(FORMAT);
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = BUFFER_COUNT;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

        Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain1;
        HRESULT hr = device.GetFactory()->CreateSwapChainForHwnd(device.GetDirectQueue(), window, &desc, nullptr,
                                                                 nullptr, &swap_chain1);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        // Alt+Enter の全画面切り替えは使わない（全画面の扱いは決めていない）。
        hr = device.GetFactory()->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }

        std::unique_ptr<SwapChain> swap_chain(new SwapChain());
        swap_chain->device = &device;
        swap_chain->width = width;
        swap_chain->height = height;
        hr = swap_chain1.As(&swap_chain->swap_chain);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        if (const auto created = swap_chain->CreateBackBuffers(); !created)
        {
            return std::unexpected(created.error());
        }
        return swap_chain;
    }

    Result<void> SwapChain::CreateBackBuffers()
    {
        for (uint32_t index = 0; index < BUFFER_COUNT; ++index)
        {
            Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
            const HRESULT hr = this->swap_chain->GetBuffer(index, IID_PPV_ARGS(&buffer));
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            auto texture =
                Texture::WrapRenderTarget(*this->device, std::move(buffer), FORMAT, D3D12_RESOURCE_STATE_PRESENT);
            if (!texture)
            {
                return std::unexpected(texture.error());
            }
            this->back_buffers[index] = std::move(*texture);
        }
        return {};
    }

    Result<void> SwapChain::Resize(uint32_t new_width, uint32_t new_height)
    {
        Check(new_width > 0 && new_height > 0, "スワップチェーンの大きさが 0");
        // バックバッファを GPU が使い終えてから放す（ResizeBuffers は、参照が残っていると失敗する）。
        if (const auto idle = this->device->WaitForIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        for (auto& buffer : this->back_buffers)
        {
            buffer.reset();
        }
        const HRESULT hr = this->swap_chain->ResizeBuffers(0, new_width, new_height, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        this->width = new_width;
        this->height = new_height;
        return this->CreateBackBuffers();
    }
    Texture& SwapChain::GetCurrentBackBuffer() noexcept
    {
        return *this->back_buffers[this->swap_chain->GetCurrentBackBufferIndex()];
    }

    Result<void> SwapChain::Present()
    {
        const HRESULT hr = this->swap_chain->Present(1, 0);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }
}
