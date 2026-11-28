#include "pch.h"

#include "RenderHardwareInterface/SwapChain.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        struct OutputMode
        {
            Format format;
            DXGI_COLOR_SPACE_TYPE color_space;
        };

        OutputMode GetOutputMode(OutputColorSpace space) noexcept
        {
            switch (space)
            {
            case OutputColorSpace::Sdr:
                return {SwapChain::FORMAT, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709};
            case OutputColorSpace::Hdr10:
                return {Format::Rgb10A2Unorm, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020};
            case OutputColorSpace::ScRgb:
                return {Format::Rgba16Float, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709};
            }
            Check(false, "知らない出力の色空間");
            return {SwapChain::FORMAT, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709};
        }
    }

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
                Texture::WrapRenderTarget(*this->device, std::move(buffer), this->format, D3D12_RESOURCE_STATE_PRESENT);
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

    bool SwapChain::IsHdrDisplay() const
    {
        Microsoft::WRL::ComPtr<IDXGIOutput> output;
        if (FAILED(this->swap_chain->GetContainingOutput(&output)))
        {
            return false;
        }
        Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
        if (FAILED(output.As(&output6)))
        {
            return false;
        }
        DXGI_OUTPUT_DESC1 desc = {};
        if (FAILED(output6->GetDesc1(&desc)))
        {
            return false;
        }
        return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    }

    Result<void> SwapChain::SetOutputColorSpace(OutputColorSpace space)
    {
        if (space == this->color_space)
        {
            return {};
        }
        // Resize と同じく、バックバッファを GPU が使い終えてから放す。
        if (const auto idle = this->device->WaitForIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        for (auto& buffer : this->back_buffers)
        {
            buffer.reset();
        }
        const OutputMode next = GetOutputMode(space);
        // 色空間に対応しているかは、バックバッファの形式で変わるので、先に形式を変えてから確かめる。
        HRESULT hr =
            this->swap_chain->ResizeBuffers(0, this->width, this->height, Detail::ToDxgiFormat(next.format), 0);
        if (SUCCEEDED(hr))
        {
            UINT support = 0;
            hr = this->swap_chain->CheckColorSpaceSupport(next.color_space, &support);
            if (SUCCEEDED(hr) && (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) == 0)
            {
                hr = DXGI_ERROR_UNSUPPORTED;
            }
        }
        if (SUCCEEDED(hr))
        {
            hr = this->swap_chain->SetColorSpace1(next.color_space);
        }
        if (FAILED(hr))
        {
            // 色空間は変わっていない。バックバッファを元の形式に戻す。
            const HRESULT restored =
                this->swap_chain->ResizeBuffers(0, this->width, this->height, Detail::ToDxgiFormat(this->format), 0);
            if (FAILED(restored))
            {
                return std::unexpected(restored);
            }
            if (const auto created = this->CreateBackBuffers(); !created)
            {
                return std::unexpected(created.error());
            }
            return std::unexpected(hr);
        }
        this->format = next.format;
        this->color_space = space;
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
