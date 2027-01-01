#include "Runtime/App/SceneSource.h"

#include <algorithm>
#include <format>

#include "Asset/GltfImporter.h"
#include "Asset/MaterialLoader.h"
#include "Asset/PrefabExpander.h"
#include "Asset/RenderPipelineAssetLoader.h"
#include "Core/Log.h"
#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/Debug/PostTaaDebugSettings.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/SceneDocumentPatch.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemSchedule.h"
#include "Scene/UI/UiFonts.h"

namespace SDEngine::App
{
    AnimationProviderReset::~AnimationProviderReset()
    {
        Scene::SetAnimationProvider(nullptr);
    }

    MaterialLightingPanelReset::~MaterialLightingPanelReset()
    {
        RenderPipeline::SetMaterialDebugPanelSource(nullptr, 0);
        RenderPipeline::SetPostTaaDebugPanelSource(nullptr, 0);
        RenderPipeline::SetLightingDebugPanelSource(nullptr, 0, {});
    }

    DocumentEditHandlerReset::~DocumentEditHandlerReset()
    {
        receiver.SetDocumentEditHandlers({}, {});
    }

    ScenePreloaderReset::~ScenePreloaderReset()
    {
        if (this->manager != nullptr)
        {
            this->manager->SetAssetPreloader(nullptr);
        }
    }

    ExtractContextReset::~ExtractContextReset()
    {
        RenderExtractContext& context = GetRenderExtractContext();
        context.models = nullptr;
        context.fonts = nullptr;
        Scene::SetUiFonts(nullptr);
        Scene::SetUiContentProvider(nullptr);
        // 控えを、次のシーンに残さない。
        context.text_cache = {};
        context.volume_profiles = nullptr;
        context.scene = {};
    }

    void SceneSource::UpdateSettings()
    {
        if (this->input_axes_reloader)
        {
            static_cast<void>(this->input_axes_reloader->Update(this->play_input.axis_settings));
        }
        if (this->physics_materials)
        {
            static_cast<void>(this->physics_materials->Update());
        }
        if (this->physics_meshes)
        {
            static_cast<void>(this->physics_meshes->Update());
        }
        if (this->physics_reloader)
        {
            if (const auto settings = this->physics_reloader->Update())
            {
                this->system_runner->SetPhysicsSettings(*settings);
            }
        }
        if (this->build_scenes_reloader)
        {
            static_cast<void>(this->build_scenes_reloader->Update(this->build_scenes));
        }
        if (this->persistent_data_reloader)
        {
            this->persistent_data_reloader->Update();
        }
    }

    void ReloadDefaultVolumeProfile(SceneSource& scene)
    {
        scene.default_volume_profile.reset();
        if (scene.project_directory)
        {
            scene.default_volume_profile = RenderPipeline::LoadDefaultVolumeProfile(
                scene.render_pipeline_asset, scene.asset_registry, *scene.project_directory);
        }
    }

    Result<std::unique_ptr<SceneSource>, int32_t> SceneSource::Create(const CommandLineOptions& options)
    {
        auto created = std::make_unique<SceneSource>();
        SceneSource& scene = *created;
        // システムの順番は起動時に決める。循環や指定先の誤りは、ここで止める。
        const auto schedule = Scene::BuildSchedule(Scene::SystemRegistry::Get().GetSystems());
        if (!schedule)
        {
            LogError(std::format("システムの順番を決められない: {}", schedule.error().message));
            return std::unexpected(1);
        }
        scene.system_runner.emplace(*schedule);
        LogExecutionOrder(*scene.system_runner);

        // GUID からパスを引く表。
        scene.project_directory = FindProjectDirectory(options);
        if (scene.project_directory)
        {
            std::vector<std::string> asset_folders = {"Assets"};
            for (const std::filesystem::path& asset_root : options.asset_roots)
            {
                const std::filesystem::path relative =
                    asset_root.is_absolute() ? asset_root.lexically_relative(*scene.project_directory) : asset_root;
                if (relative.empty() || *relative.begin() == "..")
                {
                    LogWarning(
                        std::format("--asset-root がプロジェクトの外（無視する）: {}", asset_root.generic_string()));
                    continue;
                }
                asset_folders.push_back(relative.generic_string());
            }
            scene.asset_registry.Scan(*scene.project_directory, asset_folders);
            scene.font_library.emplace(scene.asset_registry, *scene.project_directory);
            scene.ui_content.emplace(scene.asset_registry, *scene.project_directory, *scene.font_library,
                                     GetRenderExtractContext().text_cache);
            scene.animation_library.emplace(scene.asset_registry, *scene.project_directory);
            Scene::SetAnimationProvider(&*scene.animation_library);
            scene.audio_clip_library.emplace(scene.asset_registry, *scene.project_directory);
            Scene::SetAudioClipProvider(&*scene.audio_clip_library);
            LogInfo(std::format("GUID の表: {} 件（{}）", scene.asset_registry.GetCount(),
                                scene.project_directory->generic_string()));
            scene.physics_materials =
                std::make_unique<PhysicsMaterialLibrary>(scene.asset_registry, *scene.project_directory);
            if (const auto watching = scene.physics_materials->StartWatching(); !watching)
            {
                LogWarning(std::format("Physics Material の監視を始められない（変更を読み直さない）: {}",
                                       DescribeHresult(watching.error())));
            }
            scene.physics_meshes = std::make_unique<PhysicsMeshLibrary>(scene.asset_registry, *scene.project_directory);
            if (const auto watching = scene.physics_meshes->StartWatching(); !watching)
            {
                LogWarning(std::format("Mesh Collider のメッシュの監視を始められない（変更を読み直さない）: {}",
                                       DescribeHresult(watching.error())));
            }
            scene.prefab_source = Asset::MakePrefabTextSource(scene.asset_registry, *scene.project_directory);
            scene.script_source = Asset::MakeScriptTypeSource(scene.asset_registry);
            scene.sync_receiver.SetPrefabSource(scene.prefab_source, scene.script_source);

            // Render Pipeline Asset。
            // --render-pipeline-asset があれば、プロジェクトの外のファイルでもそれを読む（FR-RND-09）。
            const auto asset_file =
                options.render_pipeline_asset
                    ? std::optional<std::filesystem::path>(options.render_pipeline_asset->is_absolute()
                                                               ? *options.render_pipeline_asset
                                                               : *scene.project_directory /
                                                                     *options.render_pipeline_asset)
                    : Asset::SelectRenderPipelineAssetFile(*scene.project_directory / "Assets" / "Settings");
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
                scene.render_pipeline_asset.SetDesc(std::move(*loaded));
                LogInfo(std::format("Render Pipeline Asset: {}", asset_file->generic_string()));
            }

            scene.play_input.axis_settings = Scene::LoadInputAxisSettings(*scene.project_directory);
            if (auto reloader = Scene::InputAxisSettingsReloader::Create(*scene.project_directory); reloader)
            {
                scene.input_axes_reloader = std::move(*reloader);
            }
            else
            {
                LogWarning(std::format("入力の設定の監視を始められない（変更を読み直さない）: {}",
                                       DescribeHresult(reloader.error())));
            }

            scene.system_runner->SetPhysicsSettings(Scene::LoadPhysicsSettings(*scene.project_directory));
            if (auto reloader = Scene::PhysicsSettingsReloader::Create(*scene.project_directory); reloader)
            {
                scene.physics_reloader = std::move(*reloader);
            }
            else
            {
                LogWarning(std::format("物理の設定の監視を始められない（変更を読み直さない）: {}",
                                       DescribeHresult(reloader.error())));
            }

            std::string list_error = Scene::BuildSceneListReloader::Load(*scene.project_directory, scene.build_scenes);
            if (auto reloader = Scene::BuildSceneListReloader::Create(*scene.project_directory, std::move(list_error));
                reloader)
            {
                scene.build_scenes_reloader = std::move(*reloader);
            }
            else
            {
                LogWarning(std::format("書き出すシーンの一覧の監視を始められない（変更を読み直さない）: {}",
                                       DescribeHresult(reloader.error())));
            }

            scene.persistent_data_reloader =
                CreatePersistentDataReloader(options, *scene.project_directory, FindPersistentDataRoot());
        }
        // プロジェクトが無いときは、読む元が空のままなので、どのシーンも引けない。
        Scene::SceneManagerSources sources;
        if (scene.project_directory)
        {
            sources.scenes = Scene::MakeSceneTextSource(*scene.project_directory);
        }
        sources.prefabs = scene.prefab_source;
        sources.scripts = scene.script_source;
        if (scene.project_directory)
        {
            // ワーカーには、表の写しを渡す。今の表は、メインスレッドが読み直すため。
            sources.make_read_sources = [&registry = scene.asset_registry, root = *scene.project_directory]() {
                const auto copy = std::make_shared<const Asset::AssetRegistry>(registry);
                Scene::SceneReadSources read;
                read.scenes = Scene::MakeSceneTextSource(root);
                read.prefabs = [copy, inner = Asset::MakePrefabTextSource(*copy, root)](std::string_view guid) {
                    return inner(guid);
                };
                read.scripts = [copy, inner = Asset::MakeScriptTypeSource(*copy)](std::string_view guid) {
                    return inner(guid);
                };
                return read;
            };
        }
        sources.build_scenes = &scene.build_scenes;
        scene.scene_manager.SetSources(std::move(sources));
        scene.system_runner->SetSceneManager(&scene.scene_manager);

        ReloadDefaultVolumeProfile(scene);
        scene.applied_pipeline_revision = scene.render_pipeline_asset.GetRevision();

        if (options.fault_corrupt)
        {
            scene.fault_injector = EditorLink::FaultInjector::ParseCorrupt(*options.fault_corrupt);
        }
        scene.play_controller.SetState(Scene::PlayState::Playing);
        return created;
    }

    bool SceneRender::ApplyMaterialEdit(const PendingMaterialEdit& edit)
    {
        return App::ApplyMaterialEdit(*scene_view->materials, *scene_view->particle_materials, edit);
    }

    bool SceneRender::QueueMaterialEdit(PendingMaterialEdit edit)
    {
        if (scene_view && scene_view->materials && scene_view->particle_materials)
        {
            return ApplyMaterialEdit(edit);
        }
        // まだ材質の表が無いので、中身だけ確かめて、溜める。
        if (!IsValidMaterialEdit(edit))
        {
            return false;
        }
        pending_material_edits.push_back(std::move(edit));
        return true;
    }

    namespace
    {
        void InstallDocumentEditHandlers(SceneSource& scene, SceneRender& render)
        {
            scene.sync_receiver.SetDocumentEditHandlers(
                [&scene, &render](const EditorLink::DocPatch& patch) {
                    const auto guid = Asset::AssetGuid::Parse(patch.guid);
                    if (!guid)
                    {
                        return false;
                    }
                    const auto file = scene.asset_registry.FindPath(*guid);
                    // 起動後に保存したシーンは、.meta が表に載るまで GUID からパスを引けない。
                    if (file ? file->ends_with(".scene") : patch.path.starts_with("RenderSettings."))
                    {
                        return ApplySceneDocumentPatch(scene.scene_holder.Get(), scene.scene_manager, file, patch);
                    }
                    // .vrm の MToon マテリアルの上書き。ModelLibrary の値と GPU 側を書き換える。
                    if (file && file->ends_with(".vrm"))
                    {
                        // shortcut: シーンの道具を作る前の編集は捨てる（保存した .meta
                        // は読み込み時に当たる）。溜めるなら upgrade。
                        if (!render.scene_view)
                        {
                            return true;
                        }
                        return render.scene_view->library.ApplyVrmMaterialPatch(std::string(*file), patch.path,
                                                                                patch.value);
                    }
                    if (file && file->ends_with(".renderpipeline"))
                    {
                        return scene.render_pipeline_asset.ApplyPatch(patch.path, patch.value);
                    }
                    return render.QueueMaterialEdit(PendingMaterialEdit{*guid, patch.path, patch.value, {}, false});
                },
                [&scene, &render](const EditorLink::DocSet& set) {
                    if (set.kind == "RenderPipelineAsset")
                    {
                        auto desc = Asset::LoadRenderPipelineAsset(set.body);
                        if (!desc)
                        {
                            LogWarning(std::format("Render Pipeline Asset を読めない: {}", desc.error().message));
                            return false;
                        }
                        scene.render_pipeline_asset.SetDesc(std::move(*desc));
                        return true;
                    }
                    if (set.kind != "Material")
                    {
                        return false;
                    }
                    const auto guid = Asset::AssetGuid::Parse(set.guid);
                    if (!guid)
                    {
                        return false;
                    }
                    return render.QueueMaterialEdit(PendingMaterialEdit{*guid, {}, {}, set.body, true});
                });
        }
    } // namespace

    Result<std::unique_ptr<SceneRender>, int32_t> SceneRender::Create(const CommandLineOptions& options,
                                                                      SceneSource& scene, SceneViewTools& view_tools,
                                                                      GraphicsContext& graphics)
    {
        auto created = std::make_unique<SceneRender>(scene.sync_receiver, scene.asset_registry,
                                                     scene.project_directory.value_or(std::filesystem::path{}));
        SceneRender& render = *created;
        if (options.gltf_path)
        {
            const std::u8string utf8_path = options.gltf_path->generic_u8string();
            const auto model = Asset::ImportGltf(std::string(utf8_path.begin(), utf8_path.end()));
            if (!model)
            {
                LogError(std::format("glTF を読めない: {}", DescribeHresult(model.error())));
                return std::unexpected(1);
            }
            render.gltf_mode = true;
            LogInfo(std::format("glTF を読んだ: メッシュ {}、マテリアル {}、三角形 {}", model->CountMeshes(),
                                model->CountMaterials(), model->CountTriangles()));
        }

        if (view_tools.camera_service)
        {
            auto* panel_settings = &view_tools.camera_service->GetDebugViewSettings();
            RenderPipeline::SetMaterialDebugPanelSource(panel_settings, EditorLink::SCENE_VIEW_ID);
            RenderPipeline::SetPostTaaDebugPanelSource(panel_settings, EditorLink::SCENE_VIEW_ID);
            RenderPipeline::SetLightingDebugPanelSource(panel_settings, EditorLink::SCENE_VIEW_ID, [&render] {
                return render.scene_view && render.scene_view->deferred
                           ? render.scene_view->deferred->CollectLightingStats()
                           : RenderPipeline::LightingStats{};
            });
        }
        InstallDocumentEditHandlers(scene, render);
        GetRenderExtractContext().volume_profiles =
            MakeEditorProfileResolver(scene.asset_registry, scene.sync_receiver, render.volume_profile_files);

        if (!render.gltf_mode && scene.project_directory)
        {
            render.scene_view.emplace(*graphics.device, *graphics.heap, *graphics.frames, scene.asset_registry,
                                      *scene.project_directory);
            GetRenderExtractContext().models = &render.scene_view->library;
            SceneAssetLoader& asset_loader = render.scene_view->asset_loader;
            asset_loader.SetUiContent(scene.ui_content ? &*scene.ui_content : nullptr);
            asset_loader.SetVolumeProfiles(
                &render.volume_profile_files,
                [&receiver = scene.sync_receiver](std::string_view guid) -> const RenderPipeline::VolumeProfile* {
                    return static_cast<const RenderPipeline::VolumeProfile*>(
                        receiver.FindDocument(RenderPipeline::VOLUME_PROFILE_KIND, guid).get());
                });
            scene.scene_manager.SetAssetPreloader(&asset_loader);
            render.preloader_reset.manager = &scene.scene_manager;
            GetRenderExtractContext().fonts = scene.font_library ? &*scene.font_library : nullptr;
            Scene::SetUiFonts(GetRenderExtractContext().fonts);
            Scene::SetUiContentProvider(scene.ui_content ? &*scene.ui_content : nullptr);
            view_tools.gizmo_models = &render.scene_view->library;
            GetRenderExtractContext().scene.ambient = {0.25f, 0.27f, 0.32f};
        }
        return created;
    }
} // namespace SDEngine::App
