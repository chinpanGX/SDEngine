#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "Runtime/AnimationLibrary.h"
#include "Runtime/CommandLine.h"
#include "Runtime/PhysicsMaterialLibrary.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Runtime/VolumeProfileFiles.h"
#include "Core/Result.h"
#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Runtime/UiContentLibrary.h"
#include "Runtime/AudioClipLibrary.h"
#include "Runtime/AudioMixerLibrary.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/App/MaterialEdits.h"
#include "Runtime/App/PersistentData.h"
#include "Runtime/App/SceneView.h"
#include "Scene/GamepadPoller.h"
#include "Scene/PlayController.h"
#include "Scene/BuildSceneSettings.h"
#include "Scene/InputAxisSettings.h"
#include "Scene/PhysicsSettings.h"
#include "Scene/PlayInput.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneManager.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::App
{
    struct GraphicsContext;
    struct SceneViewTools;

    // Animator が .vrm、.vrma、.controller を引く入口を外す。
    struct AnimationProviderReset
    {
        ~AnimationProviderReset();
    };

    // シーンの元になるもの（GUID の表、Scene、システムの順番、Render Pipeline Asset）。GPU のものは持たない。
    struct SceneSource
    {
        // プロジェクトを探して、GUID の表と Render Pipeline Asset を読み、システムの順番を決める。
        static Result<std::unique_ptr<SceneSource>, int32_t> Create(const CommandLineOptions& options);

        // 設定のファイルの変更を取り込む。フレームに 1 回、システムを動かす前に呼ぶ。
        void UpdateSettings();

        // 書き出すシーンの一覧。build_scenes_reloader が、ファイルの変更で入れ替える。
        // 一覧と scene_manager は、system_runner が指すので、それより先に宣言して後に壊す。
        Asset::BuildSceneList build_scenes;
        // スクリプトの依頼で、再生中にシーンを切り替える。
        Scene::SceneManager scene_manager;
        std::optional<Scene::SystemRunner> system_runner;
        Asset::AssetRegistry asset_registry;
        std::optional<std::filesystem::path> project_directory;
        // Text のフォントを引く。asset_registry を参照するので、それより後に宣言して先に壊す。
        // プロジェクトが無いときは空（文字を描かない）。
        std::optional<Asset::FontLibrary> font_library;
        // Layout Group に、Text と Image の望ましい大きさを返す。font_library を参照するので、それより後に宣言する。
        // プロジェクトが無いときは空。
        std::optional<UiContentLibrary> ui_content;
        // Animator の動きを引く。asset_registry を参照する。プロジェクトが無いときは空（Animator は何もしない）。
        // 次の animation_provider_reset は、これより後に宣言して、入口を外してから壊す。
        std::optional<AnimationLibrary> animation_library;
        AnimationProviderReset animation_provider_reset;
        // 音を引く。asset_registry を参照するので、それより後に宣言して先に壊す。
        // プロジェクトが無いときは空（どの音も引けない）。壊すときに、Scene の入口から自分で外れる。
        std::optional<AudioClipLibrary> audio_clip_library;
        std::optional<AudioMixerLibrary> audio_mixer_library;
        // Prefab の GUID から YAML を引く。プロジェクトが無いときは空（どの Prefab も引けない）。
        Asset::PrefabTextSource prefab_source;
        // スクリプトの .h の GUID から型名を引く。プロジェクトが無いときは空（m_Script のコンポーネントは読まない）。
        Asset::ScriptTypeSource script_source;
        RenderPipeline::RenderPipelineAsset render_pipeline_asset;
        std::optional<RenderPipeline::VolumeProfile> default_volume_profile;
        uint64_t applied_pipeline_revision = 0;
        Scene::SceneHolder scene_holder{std::make_unique<Scene::Scene>()};
        EditorLink::SyncReceiver sync_receiver{scene_holder};
        std::optional<EditorLink::FaultInjector> fault_injector;
        Scene::PlayController play_controller;
        // 再生中の入力。フレームごとに、Game View の入力を集めてシステムに渡す。
        Scene::PlayInput play_input;
        Scene::GamepadPoller gamepad_poller;
        // 入力の設定のファイルの変更を受けて、play_input
        // の軸を読み直す。プロジェクトが無いとき、監視を始められないときは空。
        std::unique_ptr<Scene::InputAxisSettingsReloader> input_axes_reloader;
        // 物理の設定のファイルの変更を受けて、system_runner に渡す。空になるときは、input_axes_reloader と同じ。
        std::unique_ptr<Scene::PhysicsSettingsReloader> physics_reloader;
        // 空になるときは、input_axes_reloader と同じ。
        std::unique_ptr<Scene::BuildSceneListReloader> build_scenes_reloader;
        // 会社名と製品名の変更で、保存のフォルダを決め直す。フォルダが固定の起動では空。
        std::optional<PersistentDataReloader> persistent_data_reloader;
        // Collider の Material の値を引く。asset_registry を参照するので、あとに置く。プロジェクトが無いときは空。
        std::unique_ptr<PhysicsMaterialLibrary> physics_materials;
        std::unique_ptr<PhysicsMeshLibrary> physics_meshes;
    };

    // 既定の Volume Profile を、Render Pipeline Asset の今の中身から読み直す。
    void ReloadDefaultVolumeProfile(SceneSource& scene);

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
    // SceneManager が、壊れた scene_view の asset_loader を指したままにならないようにする。
    struct ScenePreloaderReset
    {
        Scene::SceneManager* manager = nullptr;
        // 描画のモデルの表を渡した先。表が壊れる前に外す。
        PhysicsMeshLibrary* physics_meshes = nullptr;

        ~ScenePreloaderReset();
    };

    // 描画用に GPU へ上げたシーン（scene_view）と、その表示元の解除。scene_view は device より先に壊すので、
    // GraphicsContext より後ろに置く。
    struct SceneRender
    {
        // project_root は、プロジェクトが無ければ空のパス。registry は、このオブジェクトより長く残す。
        SceneRender(EditorLink::SyncReceiver& receiver, const Asset::AssetRegistry& registry,
                    std::filesystem::path project_root)
            : volume_profile_files(registry, std::move(project_root), "エディタの再生: "),
              document_edit_handler_reset{receiver}
        {
        }

        // --gltf の読み込みと、描画用の GPU のものを作る。表示元と編集の入口もここで入れる。
        static Result<std::unique_ptr<SceneRender>, int32_t> Create(const CommandLineOptions& options,
                                                                    SceneSource& scene, SceneViewTools& view_tools,
                                                                    GraphicsContext& graphics);

        bool ApplyMaterialEdit(const PendingMaterialEdit& edit);
        bool QueueMaterialEdit(PendingMaterialEdit edit);

        bool gltf_mode = false;
        std::optional<SceneView> scene_view;
        // scene_view より先に壊す。
        ScenePreloaderReset preloader_reset;
        MaterialLightingPanelReset material_lighting_panel_reset;
        std::vector<PendingMaterialEdit> pending_material_edits;
        // 描画データの取り出しが引くので、extract_reset より前に宣言して、引く関数を外したあとに壊す。
        VolumeProfileFiles volume_profile_files;
        DocumentEditHandlerReset document_edit_handler_reset;
        ExtractContextReset extract_reset;
    };
} // namespace SDEngine::App
