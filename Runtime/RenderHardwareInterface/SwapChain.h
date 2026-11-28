#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

struct IDXGISwapChain3;
struct HWND__;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class Texture;

    // スワップチェーンの出力の色空間（FR-PP-07）。バックバッファの形式も、これで決まる。
    enum class OutputColorSpace : uint32_t
    {
        Sdr,   // sRGB（Rec. 709、ガンマ 2.2）。SwapChain::FORMAT
        Hdr10, // Rec. 2020 と PQ（ST 2084）。Rgb10A2Unorm
        ScRgb, // 線形の Rec. 709 で、1.0 = 80 nit。Rgba16Float
    };

    class SwapChain
    {
      public:
        static constexpr uint32_t BUFFER_COUNT = 2;
        // 作った直後（SDR）のバックバッファの形式。
        static constexpr Format FORMAT = Format::Rgba8Unorm;

        [[nodiscard]] static Result<std::unique_ptr<SwapChain>> Create(Device& device, HWND__* window, uint32_t width,
                                                                       uint32_t height);

        ~SwapChain();
        SwapChain(const SwapChain&) = delete;
        SwapChain& operator=(const SwapChain&) = delete;

        // Present の前に、Present の状態へ遷移させておく。
        [[nodiscard]] Texture& GetCurrentBackBuffer() noexcept;
        // 垂直同期を待つ。
        [[nodiscard]] Result<void> Present();

        // GPU の完了を待ち、バックバッファを放してから ResizeBuffers し、作り直す（FR-SV-01）。
        // 呼ぶのは、描画のスレッド 1 本だけ。0 の大きさは受けない。
        [[nodiscard]] Result<void> Resize(uint32_t width, uint32_t height);
        [[nodiscard]] uint32_t GetWidth() const noexcept
        {
            return this->width;
        }
        [[nodiscard]] uint32_t GetHeight() const noexcept
        {
            return this->height;
        }

        // 今のバックバッファの形式と、出力の色空間。SetOutputColorSpace で変わる。
        [[nodiscard]] Format GetFormat() const noexcept
        {
            return this->format;
        }
        [[nodiscard]] OutputColorSpace GetOutputColorSpace() const noexcept
        {
            return this->color_space;
        }
        // ウィンドウが載っているモニタが、HDR（Rec. 2020 と PQ）で動いているか。
        // shortcut: 起動のあとに Windows の HDR を切り替えても、DXGI のファクトリを作り直すまで変わらない,
        // 実行中の切り替えに追従するときに、IsCurrent を見てファクトリを作り直す。
        [[nodiscard]] bool IsHdrDisplay() const;
        // 出力の色空間を切り替える（FR-PP-07）。GPU の完了を待ち、バックバッファを新しい形式で作り直してから、
        // CheckColorSpaceSupport で確かめて SetColorSpace1 を呼ぶ。対応していなければ、元の形式に戻してエラーを
        // 返す（色空間は変わらない）。バックバッファの形式が変わるので、呼んだ側は、その形式の PSO で描く。
        // 呼ぶのは、描画のスレッド 1 本だけ。
        [[nodiscard]] Result<void> SetOutputColorSpace(OutputColorSpace space);

      private:
        SwapChain() = default;

        [[nodiscard]] Result<void> CreateBackBuffers();

        Device* device = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        Format format = FORMAT;
        OutputColorSpace color_space = OutputColorSpace::Sdr;
        Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_chain;
        std::array<std::unique_ptr<Texture>, BUFFER_COUNT> back_buffers;
    };
}
