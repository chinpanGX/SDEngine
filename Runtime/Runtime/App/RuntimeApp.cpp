#include "Runtime/App/RuntimeApp.h"

#include <format>

#include "Asset/RenderPipelineAssetLoader.h"
#include "Core/Log.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/AgilitySdk.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/HeadlessRun.h"
#include "Runtime/App/ProtocolEmitter.h"
#include "Runtime/ExitCodes.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine::App
{
    namespace
    {
        constexpr uint32_t WINDOW_WIDTH = 1280;
        constexpr uint32_t WINDOW_HEIGHT = 720;
    } // namespace

    int32_t RunRuntime(const CommandLineOptions& options)
    {
        if (!options.emit_protocol_directory.empty())
        {
            return EmitProtocol(options.emit_protocol_directory);
        }
        if (options.scene)
        {
            return RunHeadless(options);
        }

        RuntimeApp app(options);
        if (const auto code = app.InitProject())
        {
            return *code;
        }
        if (const auto code = app.ConnectEditor())
        {
            return *code;
        }
        if (const auto code = app.CreateWindowAndDevice())
        {
            return *code;
        }
        if (const auto code = app.CreateEditorServices())
        {
            return *code;
        }
        if (const auto code = app.CreateGraphics())
        {
            return *code;
        }
        app.StartEditorServices();
        if (const auto code = app.SetupScene())
        {
            return *code;
        }
        if (const auto code = app.RunLoop())
        {
            return *code;
        }
        return app.Shutdown();
    }

    RuntimeApp::RuntimeApp(const CommandLineOptions& command_line)
        : options(command_line), editor_lifetime(command_line.editor_pid, !command_line.no_exit_on_disconnect)
    {
    }

    std::optional<int32_t> RuntimeApp::InitProject()
    {
        // システムの順番は起動時に決める。循環や指定先の誤りは、ここで止める（D-ENV-09、20_ECS §3.2）。
        const auto schedule = Scene::BuildSchedule(Scene::SystemRegistry::Get().GetSystems());
        if (!schedule)
        {
            LogError(std::format("システムの順番を決められない: {}", schedule.error().message));
            return 1;
        }
        system_runner.emplace(*schedule);
        LogExecutionOrder(*system_runner);

        // GUID からパスを引く表（FR-PRJ-05）。
        project_directory = FindProjectDirectory(options);
        if (project_directory)
        {
            std::vector<std::string> asset_folders = {"Assets"};
            for (const std::filesystem::path& asset_root : options.asset_roots)
            {
                const std::filesystem::path relative =
                    asset_root.is_absolute() ? asset_root.lexically_relative(*project_directory) : asset_root;
                if (relative.empty() || *relative.begin() == "..")
                {
                    LogWarning(
                        std::format("--asset-root がプロジェクトの外（無視する）: {}", asset_root.generic_string()));
                    continue;
                }
                asset_folders.push_back(relative.generic_string());
            }
            asset_registry.Scan(*project_directory, asset_folders);
            LogInfo(
                std::format("GUID の表: {} 件（{}）", asset_registry.GetCount(), project_directory->generic_string()));

            // Render Pipeline Asset（FR-INS-09）。
            const auto asset_file = Asset::SelectRenderPipelineAssetFile(*project_directory / "Assets" / "Settings");
            if (!asset_file)
            {
                LogInfo("Render Pipeline Asset が無い。既定値で動く");
            }
            else if (auto loaded = Asset::LoadRenderPipelineAssetFile(*asset_file); !loaded)
            {
                LogWarning(std::format("Render Pipeline Asset を読めない（既定値で動く）: {} {}",
                                       asset_file->generic_string(), loaded.error().message));
            }
            else
            {
                render_pipeline_asset.SetDesc(std::move(*loaded));
                LogInfo(std::format("Render Pipeline Asset: {}", asset_file->generic_string()));
            }
        }
        ReloadDefaultVolumeProfile();
        applied_pipeline_revision = render_pipeline_asset.GetRevision();

        if (options.fault_corrupt)
        {
            fault_injector = EditorLink::FaultInjector::ParseCorrupt(*options.fault_corrupt);
        }
        play_controller.SetState(Scene::PlayState::Playing);
        return std::nullopt;
    }

    std::optional<int32_t> RuntimeApp::ConnectEditor()
    {
        if (!options.editor_endpoint)
        {
            return std::nullopt;
        }
        auto connected = EditorLink::EditorSession::ConnectWithRetry(
            *options.editor_endpoint, std::chrono::seconds(options.connect_retry_seconds));
        if (!connected)
        {
            LogError(std::format("エディタにつなげない: {}", DescribeHresult(connected.error())));
            return 1;
        }
        editor = std::move(*connected);
        editor->SetExitOnReject(!options.no_exit_on_disconnect);
        play_controller.SetState(Scene::PlayState::Stopped);
        editor->SetPlayController(&play_controller);
        editor->SetGameClock(&system_runner->GetGameClock());
        LogInfo(std::format("エディタにつないだ: {}:{}", options.editor_endpoint->host, options.editor_endpoint->port));
        if (!editor->SendHello(EditorLink::BuildHello(options.session, GetCurrentProcessId())))
        {
            LogError("Hello を送れない");
            return 1;
        }
        if (options.null_render)
        {
            return RunNullRender(options, *editor, editor_lifetime, *system_runner, scene_holder, sync_receiver,
                                 fault_injector, play_controller, asset_registry, project_directory);
        }
        ReportProgress(editor.get(), "Window", 10);
        return std::nullopt;
    }

    std::optional<int32_t> RuntimeApp::CreateWindowAndDevice()
    {
        embedded = editor != nullptr && !options.no_embed;
        auto created_window = Window::Create("SDEngine", WINDOW_WIDTH, WINDOW_HEIGHT, !embedded);
        if (!created_window)
        {
            LogError(std::format("ウィンドウを作れない: {}", DescribeHresult(created_window.error())));
            return 1;
        }
        window = std::move(*created_window);

        ReportProgress(editor.get(), "Device", 30);
        if (options.pix)
        {
            pix_capture.LoadCapturer();
        }
        enable_debug_layer = IS_DEBUG || options.debug_layer;
        auto created_device = RenderHardwareInterface::Device::Create(
            {.enable_debug_layer = enable_debug_layer, .enable_gpu_based_validation = options.gpu_validation});
        if (!created_device)
        {
            LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(created_device.error())));
            return 1;
        }
        device = std::move(*created_device);

        const auto sdk = RenderHardwareInterface::GetLoadedAgilitySdkVersion();
        if (!sdk)
        {
            LogError(std::format("Agility SDK の版を読めない: {}", DescribeHresult(sdk.error())));
            return 1;
        }
        LogInfo(std::format("Agility SDK: {}.{}.{}.{}（SDK バージョン {}）: {}", sdk->major, sdk->minor, sdk->build,
                            sdk->revision, sdk->minor, sdk->path));
        LogInfo(std::format("Debug Layer: {}", enable_debug_layer ? "有効" : "無効"));
        agility_sdk = std::format("{}.{}.{}.{}", sdk->major, sdk->minor, sdk->build, sdk->revision);

        auto created_swap_chain = RenderHardwareInterface::SwapChain::Create(*device, window->GetHandle(),
                                                                             window->GetWidth(), window->GetHeight());
        if (!created_swap_chain)
        {
            LogError(std::format("スワップチェーンを作れない: {}", DescribeHresult(created_swap_chain.error())));
            return 1;
        }
        swap_chain = std::move(*created_swap_chain);
        return std::nullopt;
    }

    int32_t RuntimeApp::Shutdown()
    {
        // スワップチェーンが使っているバッファを GPU が終えてから壊す。
        if (const auto waited = frames->WaitIdle(); !waited)
        {
            LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
            return 1;
        }
        if (latency)
        {
            // 100 組そろう前に終わったときも、あるぶんを残す。
            latency->Poll(*frames);
            latency->WriteOutput();
        }
        guid_textures->Clear();
        asset_textures->Collect();
        if (scene_view)
        {
            scene_view->library.ReleaseAll(scene_view->uploader);
            scene_view->uploader.Collect();
            scene_view->textures.Collect();
        }
        const uint32_t errors = device->GetDebugErrorCount();
        const uint32_t warnings = device->GetDebugWarningCount();
        LogInfo(std::format("描いたフレーム: {}", frame));
        LogMemoryUsage(*device);
        LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
        if (exit_request)
        {
            return *exit_request;
        }
        // Debug Layer のエラーと警告を 0 にする決まり（NFR-02）を、RunTests.bat が終了コードで確かめる。
        return errors + warnings == 0 ? 0 : 1;
    }
} // namespace SDEngine::App
