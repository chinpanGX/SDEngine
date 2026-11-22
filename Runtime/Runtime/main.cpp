#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <windows.h>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/TerminateHandler.h"
#include "Core/Window.h"
#include "RenderHardwareInterface/AgilitySdk.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"

namespace
{
    constexpr uint32_t WINDOW_WIDTH = 1280;
    constexpr uint32_t WINDOW_HEIGHT = 720;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
    // D3D12_RESOURCE_STATE_PRESENT。Runtime.exe では d3d12.h を読まないため（cpp-runtime.md）。
    constexpr uint32_t RESOURCE_STATE_PRESENT = 0;

    struct Options
    {
        // 0 は、ウィンドウが閉じられるまで描き続ける。
        uint32_t frame_count = 0;
        bool debug_layer = false;
    };

    std::optional<Options> ParseOptions(std::span<char*> arguments)
    {
        Options options;
        for (uint32_t index = 1; index < arguments.size(); ++index)
        {
            const std::string_view argument = arguments[index];
            if (argument == "--debug-layer")
            {
                options.debug_layer = true;
            }
            else if (argument == "--frames" && index + 1 < arguments.size())
            {
                const std::string_view value = arguments[++index];
                const auto [end, error] =
                    std::from_chars(value.data(), value.data() + value.size(), options.frame_count);
                if (error != std::errc() || end != value.data() + value.size())
                {
                    SDEngine::LogError(std::format("--frames の値が数でない: {}", value));
                    return std::nullopt;
                }
            }
            else
            {
                SDEngine::LogError(std::format("知らない引数: {}", argument));
                return std::nullopt;
            }
        }
        return options;
    }

    std::string DescribeHresult(HRESULT hr)
    {
        return std::format("0x{:08X}", static_cast<uint32_t>(hr));
    }

    int32_t Run(const Options& options)
    {
        auto window = SDEngine::Window::Create("SDEngine", WINDOW_WIDTH, WINDOW_HEIGHT);
        if (!window)
        {
            SDEngine::LogError(std::format("ウィンドウを作れない: {}", DescribeHresult(window.error())));
            return 1;
        }

        // Debug の構成では常に、Release では --debug-layer のときだけ有効にする（D-ENG-51）。
        const bool enable_debug_layer = SDEngine::IS_DEBUG || options.debug_layer;
        auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = enable_debug_layer});
        if (!device)
        {
            SDEngine::LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(device.error())));
            return 1;
        }

        const auto sdk = SDEngine::RenderHardwareInterface::GetLoadedAgilitySdkVersion();
        if (!sdk)
        {
            SDEngine::LogError(std::format("Agility SDK の版を読めない: {}", DescribeHresult(sdk.error())));
            return 1;
        }
        SDEngine::LogInfo(std::format("Agility SDK: {}.{}.{}.{}（SDK バージョン {}）: {}", sdk->major, sdk->minor,
                                      sdk->build, sdk->revision, sdk->minor, sdk->path));
        SDEngine::LogInfo(std::format("Debug Layer: {}", enable_debug_layer ? "有効" : "無効"));

        auto swap_chain = SDEngine::RenderHardwareInterface::SwapChain::Create(
            **device, (*window)->GetHandle(), (*window)->GetWidth(), (*window)->GetHeight());
        if (!swap_chain)
        {
            SDEngine::LogError(std::format("スワップチェーンを作れない: {}", DescribeHresult(swap_chain.error())));
            return 1;
        }
        auto commands = SDEngine::RenderHardwareInterface::CommandList::Create(**device);
        if (!commands)
        {
            SDEngine::LogError(std::format("コマンドリストを作れない: {}", DescribeHresult(commands.error())));
            return 1;
        }

        const auto directory = SDEngine::RenderHardwareInterface::GetShaderDirectory();
        if (!directory)
        {
            SDEngine::LogError(std::format("シェーダの場所を取得できない: {}", DescribeHresult(directory.error())));
            return 1;
        }
        const auto path = *directory / "Triangle.hlsl";
        SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(path, "VSMain", SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(path, "PSMain", SDEngine::RenderHardwareInterface::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            SDEngine::LogError(vertex ? pixel.error().message : vertex.error().message);
            return 1;
        }
        auto heap = SDEngine::RenderHardwareInterface::DescriptorHeap::Create(**device);
        if (!heap)
        {
            SDEngine::LogError(std::format("ディスクリプタヒープを作れない: {}", DescribeHresult(heap.error())));
            return 1;
        }
        auto root = SDEngine::RenderHardwareInterface::RootSignature::Create(**device);
        if (!root)
        {
            SDEngine::LogError(std::format("ルートシグネチャを作れない: {}", DescribeHresult(root.error())));
            return 1;
        }
        auto pipeline = SDEngine::RenderHardwareInterface::GraphicsPipelineState::Create(
            **device, **root, *vertex, *pixel, (*swap_chain)->GetCurrentBackBuffer().GetFormat());
        if (!pipeline)
        {
            SDEngine::LogError(std::format("描画用の PSO を作れない: {}", DescribeHresult(pipeline.error())));
            return 1;
        }

        uint32_t frame = 0;
        while ((*window)->PumpMessages() && (options.frame_count == 0 || frame < options.frame_count))
        {
            SDEngine::RenderHardwareInterface::Texture& back_buffer = (*swap_chain)->GetCurrentBackBuffer();
            auto recorded = (*commands)->Begin();
            if (recorded)
            {
                (*commands)->ClearRenderTarget(back_buffer, CLEAR_COLOR);
                (*commands)->SetDescriptorHeaps(**heap);
                (*commands)->SetPipeline(**root, **pipeline, back_buffer);
                (*commands)->SetRootConstants(VERTICES);
                (*commands)->SetViewportAndScissor(back_buffer.GetWidth(), back_buffer.GetHeight());
                (*commands)->Draw(3);
                (*commands)->Transition(back_buffer, RESOURCE_STATE_PRESENT);
                recorded = (*commands)->End();
            }
            if (recorded)
            {
                recorded = (*device)->ExecuteAndWait(**commands);
            }
            if (recorded)
            {
                recorded = (*swap_chain)->Present();
            }
            if (!recorded)
            {
                SDEngine::LogError(std::format("フレーム {} を描けない: {}", frame, DescribeHresult(recorded.error())));
                return 1;
            }
            ++frame;
        }

        // スワップチェーンが使っているバッファを GPU が終えてから壊す。
        if (const auto waited = (*device)->WaitForIdle(); !waited)
        {
            SDEngine::LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
            return 1;
        }
        const uint32_t errors = (*device)->GetDebugErrorCount();
        const uint32_t warnings = (*device)->GetDebugWarningCount();
        SDEngine::LogInfo(std::format("描いたフレーム: {}", frame));
        SDEngine::LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
        // Debug Layer のエラーと警告を 0 にする決まり（NFR-02）を、RunTests.bat が終了コードで確かめる。
        return errors + warnings == 0 ? 0 : 1;
    }
}

int main(int argc, char** argv)
{
    // 捕まえていない例外の内容をログに残す（D-ENG-24）。ほかの処理より先に登録する。
    SDEngine::InstallTerminateHandler();
    // メモリの確保に失敗したら、その場所でログを書いて終える（D-ENG-49）。
    SDEngine::InstallOutOfMemoryHandler();

    // UTF-8 モードでも、コンソールの出力のコードページは変わらない。
    // 日本語のログが化けないよう UTF-8 にし、終わるときに元へ戻す（D-ENG-43）。
    // コンソールは起動した cmd や PowerShell と共有しているため。
    const UINT original_console_code_page = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);

    // マニフェストが付いていないと、日本語のパスが OS の既定の文字コードで壊れる。
    // 気づかずに進まないよう、ここで止める（D-ENG-21）。
    SDEngine::Check(GetACP() == CP_UTF8, "UTF-8 モードで動いていない（Cpp.Utf8.manifest が埋め込まれていない）");

    int32_t exit_code = 1;
    if (const auto options = ParseOptions(std::span(argv, static_cast<size_t>(argc))))
    {
        exit_code = Run(*options);
    }
    else
    {
        // 引数の誤りは 2（D-ENG-57）。
        exit_code = 2;
    }

    SetConsoleOutputCP(original_console_code_page);
    return exit_code;
}
