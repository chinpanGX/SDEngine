#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

#include "Asset/AssetRegistry.h"
#include "EditorLink/EditorLifetime.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Runtime/CommandLine.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::App
{
    // エディタとのつなぎ。editor は、つながないとき（単体の窓）は null。
    struct EditorConnection
    {
        EditorConnection(std::optional<uint32_t> editor_pid, bool exit_on_disconnect)
            : editor_lifetime(editor_pid, exit_on_disconnect)
        {
        }

        std::unique_ptr<EditorLink::EditorSession> editor;
        EditorLink::EditorLifetime editor_lifetime;
        bool embedded = false;
    };

    // メッセージを受けるたびに呼ぶ。終了の判定（Shutdown）は EditorLifetime が行う。
    void NoteEditorMessage(const EditorLink::Envelope& envelope, EditorLink::EditorLifetime& editor_lifetime);

    // D3D12 もウィンドウも作らず、エディタとのやり取りだけを続ける（--null-render。統合テスト用）。
    int32_t RunNullRender(const CommandLineOptions& options, EditorLink::EditorSession& editor,
                          EditorLink::EditorLifetime& editor_lifetime, Scene::SystemRunner& system_runner,
                          Scene::SceneHolder& scene_holder, EditorLink::SyncReceiver& sync_receiver,
                          std::optional<EditorLink::FaultInjector>& fault_injector,
                          Scene::PlayController& play_controller, const Asset::AssetRegistry& asset_registry,
                          const std::optional<std::filesystem::path>& project_directory);
} // namespace SDEngine::App
