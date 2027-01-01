#include "Runtime/App/SceneSource.h"

#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/Debug/PostTaaDebugSettings.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/UI/UiContentProvider.h"
#include "Scene/UI/UiFonts.h"

// SceneSource と SceneRender のメンバが、壊れるときに外す登録。作る側と分けて、ここにまとめる。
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
        if (this->physics_meshes != nullptr)
        {
            this->physics_meshes->SetModels(nullptr);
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
} // namespace SDEngine::App
