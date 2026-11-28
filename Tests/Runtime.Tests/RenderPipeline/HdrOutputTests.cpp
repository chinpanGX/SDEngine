// FR-PP-07 の受け入れ条件 2 〜 4: Final の HDR10（PQ）と scRGB の符号化、スワップチェーンの色空間の切り替え。
// 許容値は docs/仕様書/品質/40_検証.md の表の値（PQ は 10 ビットで ±1 コード、scRGB は相対誤差 1e-3）。
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Core/Window.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/ColorGradingTestUtilities.h"
#include "RenderPipeline/PostProcess/PostProcessEffects.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::RenderPipeline::FinalConstants;
    using SDEngine::RenderPipeline::OutputEncoding;
    using SDEngine::Tests::GpuTestContext;

    constexpr uint32_t SIZE = 4;
    constexpr int PQ_CODE_TOLERANCE = 1;          // 10 ビットの符号で ±1（40_検証）
    constexpr double SCRGB_RELATIVE_ERROR = 1e-3; // 相対誤差（40_検証）

    // Scene の線形の色（half で正確に表せる値）と、Tonemapping の HDR 出力の項目。
    struct HdrCase
    {
        std::array<float, 3> color;
        float paper_white;
        float min_nits;
        float max_nits;
    };

    constexpr HdrCase CASES[] = {
        {{0.0f, 0.0f, 0.0f}, 300.0f, 0.005f, 1000.0f}, // Min Nits で切る
        {{0.125f, 0.125f, 0.125f}, 300.0f, 0.005f, 1000.0f},
        {{0.5f, 0.5f, 0.5f}, 200.0f, 0.005f, 1000.0f}, // 100 nit
        {{1.0f, 1.0f, 1.0f}, 300.0f, 0.005f, 1000.0f}, // Paper White
        {{1.0f, 1.0f, 1.0f}, 80.0f, 0.005f, 1000.0f},  // scRGB の 1.0
        {{2.0f, 2.0f, 2.0f}, 300.0f, 0.005f, 1000.0f},
        {{4.0f, 4.0f, 4.0f}, 300.0f, 0.005f, 1000.0f},  // Max Nits で切る
        {{1.0f, 0.25f, 0.0f}, 300.0f, 0.005f, 1000.0f}, // 色が付いた値（Rec.2020 への変換を通る）
        {{0.25f, 0.5f, 2.0f}, 200.0f, 0.05f, 600.0f},
    };

    // SMPTE ST 2084 の逆 EOTF（nit から 0 〜 1 の符号の値）。定数は規格の値。
    double EncodePq(double nits)
    {
        constexpr double M1 = 2610.0 / 16384.0;
        constexpr double M2 = 2523.0 / 4096.0 * 128.0;
        constexpr double C1 = 3424.0 / 4096.0;
        constexpr double C2 = 2413.0 / 4096.0 * 32.0;
        constexpr double C3 = 2392.0 / 4096.0 * 32.0;
        const double y = std::pow(std::clamp(nits / 10000.0, 0.0, 1.0), M1);
        return std::pow((C1 + C2 * y) / (1.0 + C3 * y), M2);
    }

    // Paper White で nit にして、Min / Max Nits で切る（Final.hlsl と同じ順）。
    std::array<double, 3> ToNits(const HdrCase& hdr_case)
    {
        std::array<double, 3> nits{};
        for (size_t channel = 0; channel < 3; ++channel)
        {
            nits[channel] = std::clamp(static_cast<double>(hdr_case.color[channel]) * hdr_case.paper_white,
                                       static_cast<double>(hdr_case.min_nits), static_cast<double>(hdr_case.max_nits));
        }
        return nits;
    }

    // Rec.709 の原色から Rec.2020 の原色へ（ITU-R BT.2087）。
    std::array<double, 3> Rec709ToRec2020(const std::array<double, 3>& c)
    {
        return {0.627404 * c[0] + 0.329283 * c[1] + 0.043313 * c[2],
                0.069097 * c[0] + 0.919540 * c[1] + 0.011362 * c[2],
                0.016391 * c[0] + 0.088013 * c[1] + 0.895595 * c[2]};
    }

    // Final.hlsl だけを、1 色の入力で描いて、出力の左上の画素のバイト列を読む。
    std::vector<uint8_t> RunFinal(GpuTestContext& gpu, const Rhi::GraphicsPipelineState& pipeline, Rhi::Format format,
                                  OutputEncoding encoding, const HdrCase& hdr_case)
    {
        Rhi::Device& device = gpu.GetDevice();
        const std::array<float, 4> input_color = {hdr_case.color[0], hdr_case.color[1], hdr_case.color[2], 1.0f};
        const std::array<float, 4> black = {0.0f, 0.0f, 0.0f, 1.0f};
        const auto input = Rhi::Texture::CreateRenderTarget(device, SIZE, SIZE, Rhi::Format::Rgba16Float, input_color);
        REQUIRE(input.has_value());
        REQUIRE((*input)->CreateSrv(gpu.GetHeap()).has_value());
        const auto target = Rhi::Texture::CreateRenderTarget(device, SIZE, SIZE, format, black);
        REQUIRE(target.has_value());
        const auto readback = Rhi::ReadbackBuffer::Create(device, **target);
        REQUIRE(readback.has_value());

        FinalConstants constants;
        constants.input_index = (*input)->GetSrvIndex();
        constants.output_encoding = static_cast<uint32_t>(encoding);
        constants.paper_white = hdr_case.paper_white;
        constants.min_nits = hdr_case.min_nits;
        constants.max_nits = hdr_case.max_nits;
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
        std::memcpy(values.data(), &constants, sizeof(constants));

        const auto commands = Rhi::CommandList::Create(device);
        REQUIRE(commands.has_value());
        REQUIRE((*commands)->Begin().has_value());
        (*commands)->ClearRenderTarget(**input, input_color); // 作ったときと同じ色（Debug Layer の警告を出さない）
        (*commands)->TransitionToShaderResource(**input);
        (*commands)->ClearRenderTarget(**target, black);
        (*commands)->SetDescriptorHeaps(gpu.GetHeap());
        (*commands)->SetPipeline(gpu.GetRootSignature(), pipeline, **target);
        (*commands)->SetViewportAndScissor(SIZE, SIZE);
        (*commands)->SetRootConstants(std::span<const uint32_t>(values));
        (*commands)->Draw(3);
        (*commands)->CopyTextureToReadback(**target, **readback);
        REQUIRE((*commands)->End().has_value());
        REQUIRE(device.ExecuteAndWait(**commands).has_value());

        const auto bytes = (*readback)->Read();
        REQUIRE(bytes.has_value());
        return *bytes;
    }
}

TEST_CASE("the CPU ST 2084 encoder returns the known code values")
{
    // 規格の表にある値: 100 nit は 0.508078、1000 nit は 0.751827、10000 nit は 1。
    CHECK(std::abs(EncodePq(100.0) - 0.508078) < 1e-5);
    CHECK(std::abs(EncodePq(1000.0) - 0.751827) < 1e-5);
    CHECK(std::abs(EncodePq(10000.0) - 1.0) < 1e-12);
    CHECK(EncodePq(0.0) < 1e-6);
}

TEST_CASE("HDR10 output of the Final pass matches the CPU ST 2084 encoder within one 10 bit code")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const Rhi::Format format = Rhi::Format::Rgb10A2Unorm;
    const auto pipeline = SDEngine::RenderPipeline::MakeFullscreenPipeline(
        gpu.GetDevice(), gpu.GetRootSignature(), gpu.GetCompiler(), gpu.GetShaderPath(""), "Final.hlsl", format);
    REQUIRE(pipeline.has_value());

    for (const HdrCase& hdr_case : CASES)
    {
        CAPTURE(hdr_case.color[0]);
        CAPTURE(hdr_case.color[1]);
        CAPTURE(hdr_case.color[2]);
        CAPTURE(hdr_case.paper_white);
        const std::vector<uint8_t> bytes = RunFinal(gpu, **pipeline, format, OutputEncoding::Pq, hdr_case);
        REQUIRE(bytes.size() >= sizeof(uint32_t));
        uint32_t packed = 0;
        std::memcpy(&packed, bytes.data(), sizeof(packed)); // R が下位 10 ビット、G、B、上位 2 ビットがアルファ
        const std::array<double, 3> rec2020 = Rec709ToRec2020(ToNits(hdr_case));
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            const int actual = static_cast<int>((packed >> (channel * 10)) & 0x3ffu);
            const int expected = static_cast<int>(std::lround(EncodePq(rec2020[channel]) * 1023.0));
            CAPTURE(actual);
            CAPTURE(expected);
            CHECK(std::abs(actual - expected) <= PQ_CODE_TOLERANCE);
        }
        CHECK((packed >> 30) == 3u);
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("scRGB output of the Final pass maps Paper White with 1.0 = 80 nit")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const Rhi::Format format = Rhi::Format::Rgba16Float;
    const auto pipeline = SDEngine::RenderPipeline::MakeFullscreenPipeline(
        gpu.GetDevice(), gpu.GetRootSignature(), gpu.GetCompiler(), gpu.GetShaderPath(""), "Final.hlsl", format);
    REQUIRE(pipeline.has_value());

    for (const HdrCase& hdr_case : CASES)
    {
        CAPTURE(hdr_case.color[0]);
        CAPTURE(hdr_case.color[1]);
        CAPTURE(hdr_case.color[2]);
        CAPTURE(hdr_case.paper_white);
        const std::vector<uint8_t> bytes = RunFinal(gpu, **pipeline, format, OutputEncoding::ScRgb, hdr_case);
        REQUIRE(bytes.size() >= 4 * sizeof(uint16_t));
        const std::array<double, 3> nits = ToNits(hdr_case);
        for (size_t channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            uint16_t half = 0;
            std::memcpy(&half, bytes.data() + channel * sizeof(half), sizeof(half));
            const double actual = SDEngine::Tests::HalfToFloatValue(half);
            const double expected = nits[channel] / 80.0; // scRGB の 1.0 = 80 nit
            CAPTURE(actual);
            CAPTURE(expected);
            CHECK(std::abs(actual - expected) <= SCRGB_RELATIVE_ERROR * expected);
        }
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

// 受け入れ条件 4。HDR の表示が無い環境では「HDR-SKIP:」の行を出す。RunTests.bat は、この行があれば SKIP と書き、
// PASS に数えない（PIX のキャプチャと同じ形）。SDR の表示でも、切り替えの成否に合った状態になることは確かめる。
TEST_SUITE("RequiresHdrOutput")
{
    TEST_CASE("swap chain switches to the HDR10 and scRGB color spaces")
    {
        auto device = Rhi::Device::Create({.enable_debug_layer = true});
        REQUIRE(device.has_value());
        auto parent = SDEngine::Window::Create("parent", 640, 360, false);
        REQUIRE(parent.has_value());
        auto child = SDEngine::Window::CreateChild((*parent)->GetHandleValue(), 320, 180);
        REQUIRE(child.has_value());
        auto created = Rhi::SwapChain::Create(**device, (*child)->GetHandle(), 320, 180);
        REQUIRE(created.has_value());
        Rhi::SwapChain& swap_chain = **created;
        CHECK(swap_chain.GetFormat() == Rhi::SwapChain::FORMAT);
        CHECK(swap_chain.GetOutputColorSpace() == Rhi::OutputColorSpace::Sdr);

        const bool hdr_display = swap_chain.IsHdrDisplay();
        if (!hdr_display)
        {
            std::fputs("HDR-SKIP: no HDR display is attached (CheckColorSpaceSupport and SetColorSpace1 on an HDR "
                       "output are not verified)\n",
                       stdout);
        }

        struct SpaceCase
        {
            Rhi::OutputColorSpace space;
            Rhi::Format format;
        };
        const SpaceCase spaces[] = {{Rhi::OutputColorSpace::Hdr10, Rhi::Format::Rgb10A2Unorm},
                                    {Rhi::OutputColorSpace::ScRgb, Rhi::Format::Rgba16Float}};
        for (const SpaceCase& space_case : spaces)
        {
            CAPTURE(static_cast<uint32_t>(space_case.space));
            const auto switched = swap_chain.SetOutputColorSpace(space_case.space);
            if (hdr_display)
            {
                // HDR の表示では、CheckColorSpaceSupport と SetColorSpace1 が成功する。
                CHECK(switched.has_value());
            }
            if (switched)
            {
                CHECK(swap_chain.GetOutputColorSpace() == space_case.space);
                CHECK(swap_chain.GetFormat() == space_case.format);
                CHECK(swap_chain.GetCurrentBackBuffer().GetFormat() == space_case.format);
            }
            else
            {
                // 失敗したら、SDR のまま。
                CHECK(swap_chain.GetOutputColorSpace() == Rhi::OutputColorSpace::Sdr);
                CHECK(swap_chain.GetFormat() == Rhi::SwapChain::FORMAT);
            }
            CHECK(swap_chain.Present().has_value());
            CHECK(swap_chain.SetOutputColorSpace(Rhi::OutputColorSpace::Sdr).has_value());
            CHECK(swap_chain.GetFormat() == Rhi::SwapChain::FORMAT);
            CHECK(swap_chain.GetOutputColorSpace() == Rhi::OutputColorSpace::Sdr);
        }
        CHECK(swap_chain.Resize(160, 90).has_value());
        CHECK(swap_chain.Present().has_value());
        // Present を GPU が終えてから放す（SwapChainResizeTests と同じ）。
        REQUIRE((*device)->WaitForIdle().has_value());
        CHECK((*device)->GetDebugMessageCount() == 0);
    }
}
