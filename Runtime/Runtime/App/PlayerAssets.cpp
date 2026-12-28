#include "Runtime/App/PlayerAssets.h"

#include <utility>

#include "Runtime/RenderExtractSystem.h"
#include "Runtime/VolumeInputBuilder.h"
#include "Scene/Animation/AnimationProvider.h"

namespace SDEngine::App
{
    PlayerAssets::PlayerAssets(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_)
        : registry(registry_), project_root(std::move(project_root_)), animations(registry_, this->project_root),
          profile_files(registry_, this->project_root, "プレイヤー: ")
    {
        Scene::SetAnimationProvider(&this->animations);
        GetRenderExtractContext().volume_profiles = MakeGuidProfileResolver(
            this->registry, [this](std::string_view path) { return this->profile_files.Find(path); });
    }

    PlayerAssets::~PlayerAssets()
    {
        Scene::SetAnimationProvider(nullptr);
        GetRenderExtractContext().volume_profiles = nullptr;
    }
} // namespace SDEngine::App
