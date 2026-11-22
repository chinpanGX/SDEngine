#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <vector>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <windows.h>

#include "Asset/GltfImporter.h"
#include "Asset/ImageFile.h"
#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/ProcessMemory.h"
#include "Core/TaskScheduler.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/TerminateHandler.h"
#include "Core/Window.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/ProtocolWriter.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderHardwareInterface/AgilitySdk.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/ShaderHotReload.h"
#include "RenderPipeline/SimpleMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"
#include "Runtime/TestScenes.h"

namespace
{
    constexpr uint32_t WINDOW_WIDTH = 1280;
    constexpr uint32_t WINDOW_HEIGHT = 720;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
    // D3D12_RESOURCE_STATE_PRESENT。Runtime.exe では d3d12.h を読まないため（cpp-runtime.md）。
    constexpr uint32_t RESOURCE_STATE_PRESENT = 0;

    std::string DescribeHresult(HRESULT hr)
    {
        return std::format("0x{:08X}", static_cast<uint32_t>(hr));
    }

    // 終わるときに、確保中の GPU メモリとプライベートバイト数をログに残す（FR-RHI-03）。
    void LogMemoryUsage(SDEngine::RenderHardwareInterface::Device& device)
    {
        const auto statistics = device.GetMemoryAllocator().GetStatistics();
        SDEngine::LogInfo(std::format("D3D12MA: 確保 {} バイト、{} 個。プライベートバイト数: {}",
                                      statistics.allocation_bytes, statistics.allocation_count,
                                      SDEngine::GetPrivateBytes()));
    }

    // 元のフォルダ Runtime/Shaders/ があればそれを、無ければ exe の隣の Shaders/ を読む（D-ENG-57）。
    // 元のフォルダを読むので、ビルドし直さなくても書き換えたシェーダが反映される。
    SDEngine::Result<std::filesystem::path> ResolveShaderDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (options.shader_dir)
        {
            return *options.shader_dir;
        }
#ifdef SDENGINE_SHADER_SOURCE_DIR
        const std::filesystem::path source_directory(SDENGINE_SHADER_SOURCE_DIR);
        std::error_code error;
        if (std::filesystem::is_directory(source_directory, error))
        {
            return source_directory;
        }
#endif
        return SDEngine::RenderHardwareInterface::GetShaderDirectory();
    }

    // バイト列をそのまま書く。テキストモードだと改行が CRLF になり、リポジトリのファイルと比べられない。
    bool WriteBinaryFile(const std::filesystem::path& path, const std::string& content)
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        stream.flush();
        if (!stream)
        {
            SDEngine::LogError(std::format("ファイルを書けない: {}", path.string()));
            return false;
        }
        return true;
    }

    int32_t EmitProtocol(const std::filesystem::path& directory)
    {
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error)
        {
            SDEngine::LogError(std::format("フォルダを作れない: {}（{}）", directory.string(), error.message()));
            return 1;
        }
        if (!WriteBinaryFile(directory / "protocol.json", SDEngine::EditorLink::WriteProtocolJson()) ||
            !WriteBinaryFile(directory / "schema.json", SDEngine::WriteSchemaJson()))
        {
            return 1;
        }
        return 0;
    }

    // --gltf で指定した glTF を、窓に簡易ライティングで描くための一式（FR-RHI-06）。
    // device、heap、frames より先に壊す（Run の中で、それらより後に宣言する）。
    struct GltfView
    {
        GltfView(SDEngine::RenderHardwareInterface::Device& device,
                 SDEngine::RenderHardwareInterface::DescriptorHeap& heap,
                 SDEngine::RenderHardwareInterface::FrameResources& frames)
            : textures(device, heap, frames), models(device, heap, frames, textures)
        {
        }

        SDEngine::RenderPipeline::TextureUploader textures;
        SDEngine::RenderPipeline::ModelUploader models;
        std::unique_ptr<SDEngine::RenderPipeline::SimpleMeshRenderer> renderer;
        std::unique_ptr<SDEngine::RenderHardwareInterface::Texture> depth;
        SDEngine::Asset::ModelData model;
        std::optional<SDEngine::RenderPipeline::GpuModel> gpu_model;
        SDEngine::RenderPipeline::Camera camera;
        SDEngine::RenderPipeline::SimpleLighting lighting;
    };

    // モデルの箱がちょうど入る位置から、中心を見るカメラ（Z の手前から、少し上を見下ろす）。
    SDEngine::RenderPipeline::Camera MakeCameraFor(const SDEngine::Bounds& bounds)
    {
        if (bounds.IsEmpty())
        {
            return {};
        }
        const SDEngine::Float3 center = {(bounds.min.x + bounds.max.x) / 2, (bounds.min.y + bounds.max.y) / 2,
                                         (bounds.min.z + bounds.max.z) / 2};
        const float dx = bounds.max.x - bounds.min.x;
        const float dy = bounds.max.y - bounds.min.y;
        const float dz = bounds.max.z - bounds.min.z;
        const float radius = std::max(0.001f, std::sqrt(dx * dx + dy * dy + dz * dz) / 2);
        SDEngine::RenderPipeline::Camera camera = SDEngine::RenderPipeline::Camera::LookAt(
            {center.x, center.y + radius * 0.3f, center.z - radius * 1.5f}, center, {0, 1, 0});
        camera.near_plane = radius * 0.01f;
        camera.far_plane = radius * 10;
        return camera;
    }

    // 窓もスワップチェーンも作らず、テストシーンを描画先のテクスチャに描く（D-TST-08）。無人でも止まらない。
    int32_t RunHeadless(const SDEngine::CommandLineOptions& options)
    {
        const auto scene = SDEngine::FindTestScene(*options.scene);
        if (!scene)
        {
            SDEngine::LogError(std::format("知らないテストシーン: {}", *options.scene));
            return SDEngine::ExitCode::BAD_ARGUMENTS;
        }

        const bool enable_debug_layer = SDEngine::IS_DEBUG || options.debug_layer;
        auto device = SDEngine::RenderHardwareInterface::Device::Create(
            {.enable_debug_layer = enable_debug_layer, .enable_gpu_based_validation = options.gpu_validation});
        if (!device)
        {
            SDEngine::LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(device.error())));
            return SDEngine::ExitCode::FAIL;
        }
        SDEngine::LogInfo(std::format("Debug Layer: {}、GPU-Based Validation: {}", enable_debug_layer ? "有効" : "無効",
                                      options.gpu_validation ? "有効" : "無効"));

        if (options.data_dir)
        {
            SDEngine::SetTestDataDirectory(*options.data_dir);
        }
        const uint32_t frame_count = std::max(options.frame_count, 1u);
        const auto image = (*scene)(**device, frame_count);
        if (!image)
        {
            // 描くのに要るデータ（Sponza など）が無いときは、FAIL でなく理由付きの SKIP にする（D-ENG-57）。
            if (image.error() == SDEngine::TEST_SCENE_DATA_MISSING)
            {
                SDEngine::LogWarning("描くのに要るデータが無いので、このテストシーンは SKIP する");
                return SDEngine::ExitCode::MISSING_DATA;
            }
            return SDEngine::ExitCode::FAIL;
        }
        if (const auto waited = (*device)->WaitForIdle(); !waited)
        {
            SDEngine::LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
            return SDEngine::ExitCode::FAIL;
        }
        const uint32_t errors = (*device)->GetDebugErrorCount();
        const uint32_t warnings = (*device)->GetDebugWarningCount();
        SDEngine::LogInfo(std::format("描いたフレーム: {}", frame_count));
        SDEngine::LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));

        if (options.compare_path)
        {
            return SDEngine::CompareWithCandidate(*image, *options.compare_path, (*device)->GetAdapterName(),
                                                  (*device)->GetDriverVersion(), errors + warnings);
        }
        if (options.capture_path)
        {
            const auto saved =
                SDEngine::Asset::SaveImagePng(*options.capture_path, image->pixels, image->width, image->height);
            if (!saved)
            {
                SDEngine::LogError(std::format("PNG を書けない: {}: {}", options.capture_path->string(),
                                               DescribeHresult(saved.error())));
                return SDEngine::ExitCode::FAIL;
            }
            SDEngine::LogInfo(std::format("キャプチャを書いた: {}", options.capture_path->string()));
        }
        return errors + warnings == 0 ? SDEngine::ExitCode::PASS : SDEngine::ExitCode::FAIL;
    }

    int32_t Run(const SDEngine::CommandLineOptions& options)
    {
        if (!options.emit_protocol_directory.empty())
        {
            return EmitProtocol(options.emit_protocol_directory);
        }
        if (options.scene)
        {
            return RunHeadless(options);
        }

        // エディタにつなぐのは D3D12 の初期化より前（初期化が長くても、エディタは接続だけは確かめられるように）。
        // 接続の失敗の再試行と Hello 以降の手順は FR-EDT-13。
        std::unique_ptr<SDEngine::EditorLink::EditorSession> editor;
        if (options.editor_endpoint)
        {
            auto connected = SDEngine::EditorLink::EditorSession::Connect(*options.editor_endpoint);
            if (!connected)
            {
                SDEngine::LogError(std::format("エディタにつなげない: {}", DescribeHresult(connected.error())));
                return 1;
            }
            editor = std::move(*connected);
            SDEngine::LogInfo(
                std::format("エディタにつないだ: {}:{}", options.editor_endpoint->host, options.editor_endpoint->port));
        }

        auto window = SDEngine::Window::Create("SDEngine", WINDOW_WIDTH, WINDOW_HEIGHT);
        if (!window)
        {
            SDEngine::LogError(std::format("ウィンドウを作れない: {}", DescribeHresult(window.error())));
            return 1;
        }

        // Debug の構成では常に、Release では --debug-layer のときだけ有効にする（D-ENG-51）。
        const bool enable_debug_layer = SDEngine::IS_DEBUG || options.debug_layer;
        auto device = SDEngine::RenderHardwareInterface::Device::Create(
            {.enable_debug_layer = enable_debug_layer, .enable_gpu_based_validation = options.gpu_validation});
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
        auto frames = SDEngine::RenderHardwareInterface::FrameResources::Create(**device);
        if (!frames)
        {
            SDEngine::LogError(std::format("フレームのリソースを作れない: {}", DescribeHresult(frames.error())));
            return 1;
        }
        auto gpu_timer = SDEngine::RenderGraph::GpuTimer::Create(**device, (*frames)->GetFrameCount());
        if (!gpu_timer)
        {
            SDEngine::LogError(std::format("GPU のタイマを作れない: {}", DescribeHresult(gpu_timer.error())));
            return 1;
        }

        const auto directory = ResolveShaderDirectory(options);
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
        SDEngine::LogInfo(std::format("シェーダのフォルダ: {}", directory->string()));
        // root と device より先に壊れるよう、この 2 つのあとに宣言する。
        SDEngine::RenderHardwareInterface::PipelineCache pipeline_cache(**device, **root);
        const SDEngine::RenderHardwareInterface::GraphicsPipelineDesc pipeline_desc{
            .vertex = {path.string(), "VSMain"},
            .pixel = {path.string(), "PSMain"},
            .format = (*swap_chain)->GetCurrentBackBuffer().GetFormat()};
        const auto pipeline = pipeline_cache.GetOrCreate(pipeline_desc, *vertex, *pixel);
        if (!pipeline)
        {
            SDEngine::LogError(std::format("描画用の PSO を作れない: {}", DescribeHresult(pipeline.error())));
            return 1;
        }
        auto hot_reload = SDEngine::RenderPipeline::ShaderHotReload::Create(pipeline_cache, *directory);
        if (!hot_reload)
        {
            SDEngine::LogError(std::format("シェーダの監視を始められない: {}", DescribeHresult(hot_reload.error())));
            return 1;
        }

        std::optional<GltfView> gltf_view;
        if (options.gltf_path)
        {
            const std::u8string utf8_path = options.gltf_path->generic_u8string();
            auto model = SDEngine::Asset::ImportGltf(std::string(utf8_path.begin(), utf8_path.end()));
            if (!model)
            {
                SDEngine::LogError(std::format("glTF を読めない: {}", DescribeHresult(model.error())));
                return 1;
            }
            SDEngine::RenderHardwareInterface::CreateDefaultSamplers(**device, **heap);
            gltf_view.emplace(**device, **heap, **frames);
            gltf_view->model = std::move(*model);
            auto renderer = SDEngine::RenderPipeline::SimpleMeshRenderer::Create(
                **device, **heap, **frames, (*swap_chain)->GetCurrentBackBuffer().GetFormat());
            if (!renderer)
            {
                SDEngine::LogError(std::format("簡易描画を作れない: {}", DescribeHresult(renderer.error())));
                return 1;
            }
            gltf_view->renderer = std::move(*renderer);
            auto depth = SDEngine::RenderHardwareInterface::Texture::CreateDepthStencil(
                **device, (*swap_chain)->GetCurrentBackBuffer().GetWidth(),
                (*swap_chain)->GetCurrentBackBuffer().GetHeight());
            if (!depth)
            {
                SDEngine::LogError(std::format("深度を作れない: {}", DescribeHresult(depth.error())));
                return 1;
            }
            gltf_view->depth = std::move(*depth);
            gltf_view->camera = MakeCameraFor(gltf_view->model.ComputeBounds());
            const SDEngine::Float3 light = {0.3f, 0.9f, -0.3f};
            const float length = std::sqrt(light.x * light.x + light.y * light.y + light.z * light.z);
            gltf_view->lighting.to_light = {light.x / length, light.y / length, light.z / length};
            gltf_view->lighting.ambient = {0.25f, 0.27f, 0.32f};
            SDEngine::LogInfo(std::format("glTF を読んだ: メッシュ {}、マテリアル {}、三角形 {}",
                                          gltf_view->model.CountMeshes(), gltf_view->model.CountMaterials(),
                                          gltf_view->model.CountTriangles()));
        }

        SDEngine::TaskScheduler& scheduler = SDEngine::TaskScheduler::GetCurrent();
        uint32_t frame = 0;
        // エディタに接続を断られたとき（HelloReject）に入る。後片付けをして、この終了コードで終わる（FR-EDT-16）。
        std::optional<int32_t> exit_request;
        while ((*window)->PumpMessages() && (options.frame_count == 0 || frame < options.frame_count))
        {
            if (editor)
            {
                // 受けたメッセージの処理は、メッセージを足す要件（FR-EDT-13 以降）が入れる。今は届いたことだけ残す。
                editor->ProcessReceived([](const SDEngine::EditorLink::Envelope& envelope) {
                    SDEngine::LogInfo(std::format("エディタから受信: {}", envelope.type));
                });
                exit_request = editor->GetExitRequest();
                if (exit_request)
                {
                    break;
                }
            }
            // システムはまだ無いので、段階の続きを再開するだけ。シェーダの差し替えも、ここで行われる（D-ENG-55）。
            scheduler.BeginFrame();
            (*hot_reload)->Update();
            scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
            scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
            scheduler.RunTiming(SDEngine::FrameTiming::Presentation);

            SDEngine::RenderHardwareInterface::Texture& back_buffer = (*swap_chain)->GetCurrentBackBuffer();
            auto recorded = (*frames)->BeginFrame();
            if (recorded)
            {
                SDEngine::RenderHardwareInterface::CommandList& commands = (*frames)->GetCommandList();
                if (const auto timed = (*gpu_timer)->BeginFrame(commands); !timed)
                {
                    SDEngine::LogError(
                        std::format("GPU のタイムスタンプを読めない: {}", DescribeHresult(timed.error())));
                    return 1;
                }
                commands.ClearRenderTarget(back_buffer, CLEAR_COLOR);
                if (gltf_view)
                {
                    gltf_view->textures.Collect();
                    gltf_view->models.Collect();
                    if (!gltf_view->gpu_model)
                    {
                        auto uploaded = gltf_view->models.Upload(gltf_view->model);
                        if (!uploaded)
                        {
                            SDEngine::LogError(
                                std::format("glTF を GPU に載せられない: {}", DescribeHresult(uploaded.error())));
                            return 1;
                        }
                        gltf_view->gpu_model = std::move(*uploaded);
                    }
                    gltf_view->renderer->Render(*gltf_view->gpu_model, gltf_view->camera, gltf_view->lighting,
                                                back_buffer, *gltf_view->depth);
                }
                else
                {
                    commands.SetDescriptorHeaps(**heap);
                    commands.SetPipeline(**root, pipeline_cache.Get(*pipeline), back_buffer);
                    commands.SetRootConstants(VERTICES);
                    commands.SetViewportAndScissor(back_buffer.GetWidth(), back_buffer.GetHeight());
                    commands.Draw(3);
                }
                commands.Transition(back_buffer, RESOURCE_STATE_PRESENT);
                (*gpu_timer)->EndFrame(commands);
                recorded = (*frames)->EndFrame();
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
        if (const auto waited = (*frames)->WaitIdle(); !waited)
        {
            SDEngine::LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
            return 1;
        }
        const uint32_t errors = (*device)->GetDebugErrorCount();
        const uint32_t warnings = (*device)->GetDebugWarningCount();
        SDEngine::LogInfo(std::format("描いたフレーム: {}", frame));
        LogMemoryUsage(**device);
        SDEngine::LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
        if (exit_request)
        {
            return *exit_request;
        }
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

    // WIC を使う画像の読み書きのため、COM(MTA) を終わりまで初期化しておく。
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    // マニフェストが付いていないと、日本語のパスが OS の既定の文字コードで壊れる。
    // 気づかずに進まないよう、ここで止める（D-ENG-21）。
    SDEngine::Check(GetACP() == CP_UTF8, "UTF-8 モードで動いていない（Cpp.Utf8.manifest が埋め込まれていない）");

    // 非同期処理のスケジューラ。作ったスレッドがメインスレッドになる（D-ENG-55）。
    SDEngine::TaskScheduler scheduler;

    std::vector<std::string_view> arguments;
    for (int32_t index = 1; index < argc; ++index)
    {
        arguments.emplace_back(argv[index]);
    }
    int32_t exit_code = SDEngine::ExitCode::FAIL;
    if (const auto options = SDEngine::ParseCommandLine(arguments))
    {
        exit_code = Run(*options);
    }
    else
    {
        SDEngine::LogError(options.error());
        exit_code = SDEngine::ExitCode::BAD_ARGUMENTS;
    }

    if (SUCCEEDED(com_result))
    {
        CoUninitialize();
    }
    SetConsoleOutputCP(original_console_code_page);
    return exit_code;
}
