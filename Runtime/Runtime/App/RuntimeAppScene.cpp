#include "Runtime/App/RuntimeApp.h"

#include <format>

#include "Asset/GltfImporter.h"
#include "Asset/MaterialLoader.h"
#include "Asset/RenderPipelineAssetLoader.h"
#include "Core/Log.h"
#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    std::optional<int32_t> RuntimeApp::SetupScene()
    {
        if (options.gltf_path)
        {
            const std::u8string utf8_path = options.gltf_path->generic_u8string();
            const auto model = Asset::ImportGltf(std::string(utf8_path.begin(), utf8_path.end()));
            if (!model)
            {
                LogError(std::format("glTF を読めない: {}", DescribeHresult(model.error())));
                return 1;
            }
            render.gltf_mode = true;
            LogInfo(std::format("glTF を読んだ: メッシュ {}、マテリアル {}、三角形 {}", model->CountMeshes(),
                                model->CountMaterials(), model->CountTriangles()));
        }

        if (view_tools.camera_service)
        {
            auto* panel_settings = &view_tools.camera_service->GetDebugViewSettings();
            RenderPipeline::SetMaterialDebugPanelSource(panel_settings, EditorLink::SCENE_VIEW_ID);
            RenderPipeline::SetLightingDebugPanelSource(panel_settings, EditorLink::SCENE_VIEW_ID, [this] {
                return render.scene_view && render.scene_view->deferred
                           ? render.scene_view->deferred->CollectLightingStats()
                           : RenderPipeline::LightingStats{};
            });
        }
        InstallDocumentEditHandlers();
        GetRenderExtractContext().volume_profiles =
            [this](std::string_view reference) -> const RenderPipeline::VolumeProfile* {
            return static_cast<const RenderPipeline::VolumeProfile*>(
                scene.sync_receiver.FindDocument(RenderPipeline::VOLUME_PROFILE_KIND, reference).get());
        };

        if (!render.gltf_mode && scene.project_directory)
        {
            render.scene_view.emplace(*graphics.device, *graphics.heap, *graphics.frames, scene.asset_registry,
                                      *scene.project_directory);
            GetRenderExtractContext().models = &render.scene_view->library;
            view_tools.gizmo_models = &render.scene_view->library;
            GetRenderExtractContext().scene.ambient = {0.25f, 0.27f, 0.32f};
        }
        return std::nullopt;
    }

    bool RuntimeApp::ApplyMaterialEdit(const PendingMaterialEdit& edit)
    {
        if (edit.is_set)
        {
            return render.scene_view->materials->SetDocument(edit.guid, edit.yaml);
        }
        return render.scene_view->materials->PatchDocument(edit.guid, edit.path, edit.value);
    }

    bool RuntimeApp::QueueMaterialEdit(PendingMaterialEdit edit)
    {
        if (render.scene_view && render.scene_view->materials)
        {
            return ApplyMaterialEdit(edit);
        }
        // まだ MaterialCache が無いので、中身だけ確かめて、溜める。
        if (edit.is_set)
        {
            if (!Asset::LoadMaterial(edit.yaml))
            {
                return false;
            }
        }
        else
        {
            Asset::LitMaterialDesc scratch;
            if (!Asset::ApplyMaterialPatch(scratch, edit.path, edit.value))
            {
                return false;
            }
        }
        render.pending_material_edits.push_back(std::move(edit));
        return true;
    }

    void RuntimeApp::InstallDocumentEditHandlers()
    {
        scene.sync_receiver.SetDocumentEditHandlers(
            [this](const EditorLink::DocPatch& patch) {
                const auto guid = Asset::AssetGuid::Parse(patch.guid);
                if (!guid)
                {
                    return false;
                }
                const auto file = scene.asset_registry.FindPath(*guid);
                if (file && file->ends_with(".renderpipeline"))
                {
                    return scene.render_pipeline_asset.ApplyPatch(patch.path, patch.value);
                }
                return QueueMaterialEdit(PendingMaterialEdit{*guid, patch.path, patch.value, {}, false});
            },
            [this](const EditorLink::DocSet& set) {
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
                return QueueMaterialEdit(PendingMaterialEdit{*guid, {}, {}, set.body, true});
            });
    }

    void RuntimeApp::ReloadDefaultVolumeProfile()
    {
        scene.default_volume_profile.reset();
        if (scene.project_directory)
        {
            scene.default_volume_profile = RenderPipeline::LoadDefaultVolumeProfile(
                scene.render_pipeline_asset, scene.asset_registry, *scene.project_directory);
        }
    }
} // namespace SDEngine::App
