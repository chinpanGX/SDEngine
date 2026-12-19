#include "Runtime/App/PlayerAssets.h"

#include <format>
#include <utility>

#include "Core/Log.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/VolumeInputBuilder.h"
#include "Scene/Animation/AnimationProvider.h"

namespace SDEngine::App
{
    PlayerAssets::PlayerAssets(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_)
        : registry(registry_), project_root(std::move(project_root_)), animations(registry_, this->project_root)
    {
        Scene::SetAnimationProvider(&this->animations);
        GetRenderExtractContext().volume_profiles =
            MakeGuidProfileResolver(this->registry, [this](std::string_view path) { return this->FindProfile(path); });
    }

    PlayerAssets::~PlayerAssets()
    {
        Scene::SetAnimationProvider(nullptr);
        GetRenderExtractContext().volume_profiles = nullptr;
    }

    const RenderPipeline::VolumeProfile* PlayerAssets::FindProfile(std::string_view path)
    {
        auto found = this->profiles.find(path);
        if (found == this->profiles.end())
        {
            auto loaded = RenderPipeline::LoadVolumeProfile(
                this->project_root / std::filesystem::path(std::u8string(path.begin(), path.end())), &this->registry);
            if (!loaded)
            {
                LogWarning(std::format("プレイヤー: Volume Profile を読めない: {}", path));
            }
            found =
                this->profiles
                    .emplace(std::string(path),
                             loaded ? std::optional<RenderPipeline::VolumeProfile>(std::move(*loaded)) : std::nullopt)
                    .first;
        }
        return found->second ? &*found->second : nullptr;
    }
} // namespace SDEngine::App
