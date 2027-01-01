#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

#include "Asset/AssetRegistry.h"
#include "Core/Result.h"
#include "EditorLink/EditorLifetime.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Runtime/CommandLine.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneManager.h"
#include "Scene/SystemRunner.h"

namespace SDEngine
{
    class AudioClipLibrary;
}

namespace SDEngine::App
{
    struct SceneSource;

    // エディタとのつなぎ。editor は、つながないとき（単体の窓）は null。
    struct EditorConnection
    {
        // つなぐ（エンドポイントが無ければ、editor が null のまま作る）。失敗は終了コードで返す。--null-render は、
        // つないだあと RunNullRender で終えるので、その終了コードも失敗の側で返す（呼び出し側はそのまま終える）。
        static Result<std::unique_ptr<EditorConnection>, int32_t> Create(const CommandLineOptions& options,
                                                                         SceneSource& scene);

        EditorConnection(std::optional<uint32_t> editor_pid, bool exit_on_disconnect)
            : editor_lifetime(editor_pid, exit_on_disconnect)
        {
        }

        std::unique_ptr<EditorLink::EditorSession> editor;
        EditorLink::EditorLifetime editor_lifetime;
        bool embedded = false;
    };

    // エディタへ送る道具。各サービスに渡す。connection への参照を持つので、connection より先に壊すこと。
    inline auto MakeSendFn(EditorConnection& connection)
    {
        return [&connection](const EditorLink::Envelope& envelope) {
            static_cast<void>(connection.editor->Send(envelope));
        };
    }

    // メッセージを受けるたびに呼ぶ。終了の判定（Shutdown）は EditorLifetime が行う。
    void NoteEditorMessage(const EditorLink::Envelope& envelope, EditorLink::EditorLifetime& editor_lifetime);

    // D3D12 もウィンドウも作らず、エディタとのやり取りだけを続ける（--null-render。統合テスト用）。
    // audio_clip_library は、プロジェクトが無ければ nullptr。描画が無いので、読み終えた音はここで受け取る。
    int32_t RunNullRender(const CommandLineOptions& options, EditorLink::EditorSession& editor,
                          EditorLink::EditorLifetime& editor_lifetime, Scene::SystemRunner& system_runner,
                          Scene::SceneHolder& scene_holder, EditorLink::SyncReceiver& sync_receiver,
                          std::optional<EditorLink::FaultInjector>& fault_injector,
                          Scene::PlayController& play_controller, const Asset::AssetRegistry& asset_registry,
                          const std::optional<std::filesystem::path>& project_directory,
                          AudioClipLibrary* audio_clip_library, const Scene::SceneManager& scene_manager,
                          const Asset::PrefabTextSource& prefab_source, const Asset::ScriptTypeSource& script_source);
} // namespace SDEngine::App
