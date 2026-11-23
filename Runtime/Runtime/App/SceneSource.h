#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/App/SceneView.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::App
{
    // シーンの元になるもの（GUID の表、Scene、システムの順番、Render Pipeline Asset）。GPU のものは持たない。
    struct SceneSource
    {
        std::optional<Scene::SystemRunner> system_runner;
        Asset::AssetRegistry asset_registry;
        std::optional<std::filesystem::path> project_directory;
        RenderPipeline::RenderPipelineAsset render_pipeline_asset;
        std::optional<RenderPipeline::VolumeProfile> default_volume_profile;
        uint64_t applied_pipeline_revision = 0;
        Scene::SceneHolder scene_holder{std::make_unique<Scene::Scene>()};
        EditorLink::SyncReceiver sync_receiver{scene_holder};
        std::optional<EditorLink::FaultInjector> fault_injector;
        Scene::PlayController play_controller;
    };

    // Material の編集（DocPatch / DocSet。FR-INS-08）。MaterialCache は描画ループの中で遅れて作るので、まだ無い間の
    // 編集は、順番を保ったまま溜めて、作った直後に流す。
    struct PendingMaterialEdit
    {
        Asset::AssetGuid guid;
        std::string path;
        nlohmann::json value;
        std::string yaml;
        bool is_set = false;
    };

    // グローバルな表示元の解除は、宣言の寿命の終わりに行う（メンバーの位置で、壊す順が決まる）。
    struct MaterialLightingPanelReset
    {
        ~MaterialLightingPanelReset();
    };
    struct DocumentEditHandlerReset
    {
        EditorLink::SyncReceiver& receiver;

        ~DocumentEditHandlerReset();
    };
    struct ExtractContextReset
    {
        ~ExtractContextReset();
    };

    // 描画用に GPU へ上げたシーン（scene_view）と、その表示元の解除。scene_view は device より先に壊すので、
    // GraphicsContext より後ろに置く。
    struct SceneRender
    {
        explicit SceneRender(EditorLink::SyncReceiver& receiver) : document_edit_handler_reset{receiver}
        {
        }

        bool gltf_mode = false;
        std::optional<SceneView> scene_view;
        MaterialLightingPanelReset material_lighting_panel_reset;
        std::vector<PendingMaterialEdit> pending_material_edits;
        DocumentEditHandlerReset document_edit_handler_reset;
        ExtractContextReset extract_reset;
    };
} // namespace SDEngine::App
