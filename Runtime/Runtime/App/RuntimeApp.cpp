#include "Runtime/App/RuntimeApp.h"

#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "Audio/AudioDevice.h"
#include "Core/Log.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/DebugTools.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/PersistentData.h"
#include "Runtime/App/PlayerAssets.h"
#include "Runtime/App/PlayerConfig.h"
#include "Runtime/App/PlayerInput.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/ProjectSettings.h"
#include "Scene/WorldSwap.h"
#include "Core/Clipboard.h"

namespace SDEngine::App
{
    namespace
    {
        int32_t Shutdown(FrameContext& context)
        {
            GraphicsContext& graphics = context.graphics;
            DebugTools& debug = context.debug;
            SceneRender& render = context.render;
            // スワップチェーンが使っているバッファを GPU が終えてから壊す。
            if (const auto waited = graphics.frames->WaitIdle(); !waited)
            {
                LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
                return 1;
            }
            if (debug.latency)
            {
                // 100 組そろう前に終わったときも、あるぶんを残す。
                debug.latency->Poll(*graphics.frames);
                debug.latency->WriteOutput();
            }
            graphics.guid_textures->Clear();
            graphics.asset_textures->Collect();
            if (render.scene_view)
            {
                render.scene_view->library.ReleaseAll(render.scene_view->uploader);
                render.scene_view->uploader.Collect();
                render.scene_view->textures.Collect();
            }
            const uint32_t errors = graphics.device->GetDebugErrorCount();
            const uint32_t warnings = graphics.device->GetDebugWarningCount();
            LogInfo(std::format("描いたフレーム: {}", context.frame));
            LogMemoryUsage(*graphics.device);
            LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
            if (context.exit_request)
            {
                return *context.exit_request;
            }
            // Debug Layer のエラーと警告を 0 にする決まりを、RunTests.bat が終了コードで確かめる。
            return errors + warnings == 0 ? 0 : 1;
        }
        // プレイヤーの最初のシーンを、ファイルから読んで入れる。値があれば、その終了コードで終える。
        std::optional<int32_t> LoadStartScene(SceneSource& scene, std::string_view start_scene)
        {
            std::ifstream stream(*scene.project_directory /
                                     std::filesystem::path(std::u8string(start_scene.begin(), start_scene.end())),
                                 std::ios::binary);
            if (!stream)
            {
                LogError(std::format("プレイヤー: 最初のシーンを開けない: {}", start_scene));
                return ExitCode::BAD_ARGUMENTS;
            }
            const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
            auto loaded = Scene::RebuildFromSceneYaml(text, scene.prefab_source, scene.script_source);
            if (!loaded)
            {
                LogError(std::format("プレイヤー: 最初のシーンを読めない（{} 行目）: {}", loaded.error().line,
                                     loaded.error().message));
                return ExitCode::BAD_ARGUMENTS;
            }
            scene.scene_holder.Replace(std::move(*loaded));
            scene.scene_manager.SetStartScene(std::string(start_scene));
            LogInfo(std::format("プレイヤー: 最初のシーンを読んだ: {}", start_scene));
            return std::nullopt;
        }

        // player があれば、プレイヤーとして動く。部品を作る順と後片付けは、どちらの起動でも同じにする。
        int32_t Run(const CommandLineOptions& options, const PlayerConfig* player)
        {
            // 作る順に並べる。局所変数は逆順に壊れるので、メンバーの宣言の順と同じ壊す順になる。
            auto scene = SceneSource::Create(options);
            if (!scene)
            {
                return scene.error();
            }
            if (player != nullptr)
            {
                // 一式の中のアセットではなく、player.json の一覧、会社名、製品名を使う。
                // 監視も外し、あとから上書きされないようにする。
                (*scene)->build_scenes = ToBuildSceneList(*player);
                (*scene)->build_scenes_reloader.reset();
                (*scene)->persistent_data_reloader.reset();
                // 読めないシーンで窓を出さないよう、窓を作る前に読む。
                if (const auto code = LoadStartScene(**scene, player->start_scene))
                {
                    return *code;
                }
            }
            auto connection = EditorConnection::Create(options, **scene);
            if (!connection)
            {
                return connection.error();
            }
            if (ShouldOpenAudioDevice(options))
            {
                (*scene)->system_runner->GetAudioOutput().UseDevice(Audio::CreateDefaultAudioDevice());
            }
            auto graphics = GraphicsContext::Create(options, **scene, **connection,
                                                    player != nullptr ? std::string_view(player->settings.product_name)
                                                                      : std::string_view("SDEngine"));
            if (!graphics)
            {
                return graphics.error();
            }
            if (player != nullptr)
            {
                // 窓は、scene より後に作ったので先に壊れる。壊れた collector に入力を渡すことは無い。
                ConnectPlayerInput(*(*graphics)->window, (*scene)->play_input.collector);
            }
            // Game View でも、書き出したゲームでも、Input Field が Windows のクリップボードを使う。
            (*scene)->play_input.read_clipboard = ReadClipboardText;
            (*scene)->play_input.write_clipboard = WriteClipboardText;
            auto view_tools = SceneViewTools::Create(options, **scene, **connection, **graphics);
            if (!view_tools)
            {
                return view_tools.error();
            }
            auto debug = DebugTools::Create(options, **scene, **connection, **graphics);
            if (!debug)
            {
                return debug.error();
            }
            auto render = SceneRender::Create(options, **scene, **view_tools, **graphics);
            if (!render)
            {
                return render.error();
            }
            // SceneRender::Create が入れたエディタ用の Volume Profile の引き方を、ファイルから引くものに置き換える。
            // そのため、render より後に作る。
            std::optional<PlayerAssets> player_assets;
            if (player != nullptr)
            {
                player_assets.emplace((*scene)->asset_registry, *(*scene)->project_directory);
                if ((*render)->scene_view)
                {
                    (*render)->scene_view->asset_loader.SetVolumeProfiles(&player_assets->GetVolumeProfiles(), {});
                }
            }
            FrameContext context{.options = options,
                                 .scene = **scene,
                                 .connection = **connection,
                                 .graphics = **graphics,
                                 .view_tools = **view_tools,
                                 .debug = **debug,
                                 .render = **render,
                                 .is_player = player != nullptr};
            if (const auto code = RunFrameLoop(context))
            {
                return *code;
            }
            return Shutdown(context);
        }
    } // namespace

    int32_t RunApp(const CommandLineOptions& options)
    {
        // システムのコンストラクタが保存のフォルダを読むことがあるので、シーンの元を作る前に決める。
        if (const auto project_directory = FindProjectDirectory(options))
        {
            ApplyPersistentDataPath(options, Scene::LoadProjectSettings(*project_directory), FindPersistentDataRoot());
        }
        return Run(options, nullptr);
    }

    int32_t RunPlayer(const CommandLineOptions& options)
    {
        const auto config = LoadPlayerConfig(*options.project_dir / "player.json");
        if (!config)
        {
            LogError(config.error());
            return ExitCode::BAD_ARGUMENTS;
        }
        ApplyPersistentDataPath(options, config->settings, FindPersistentDataRoot());
        return Run(options, &*config);
    }
} // namespace SDEngine::App
