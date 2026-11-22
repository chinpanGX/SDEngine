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

        constexpr Format FORMAT = Format::Rgba8Unorm;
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
        hr = swap_chain1.As(&swap_chain->swap_chain);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        for (uint32_t index = 0; index < BUFFER_COUNT; ++index)
        {
            Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
            hr = swap_chain->swap_chain->GetBuffer(index, IID_PPV_ARGS(&buffer));
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            auto texture = Texture::WrapRenderTarget(device, std::move(buffer), FORMAT, D3D12_RESOURCE_STATE_PRESENT);
            if (!texture)
            {
                return std::unexpected(texture.error());
            }
            swap_chain->back_buffers[index] = std::move(*texture);
        }
        return swap_chain;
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
