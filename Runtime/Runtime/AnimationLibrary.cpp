#include "Runtime/AnimationLibrary.h"

#include <format>

#include "Asset/AvatarMaskFile.h"
#include "Asset/Vrm/VrmImporter.h"
#include "Asset/Vrm/VrmaImporter.h"
#include "Core/Log.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Animation";
    }

    AnimationLibrary::AnimationLibrary(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_)
        : registry(registry_), project_root(std::move(project_root_))
    {
    }

    std::string AnimationLibrary::FullPath(const AssetRef& reference) const
    {
        const auto path = this->registry.FindPath(reference.guid.ToString());
        if (!path)
        {
            return {};
        }
        const std::u8string utf8 =
            (this->project_root / std::filesystem::path(std::u8string(path->begin(), path->end()))).generic_u8string();
        return std::string(utf8.begin(), utf8.end());
    }

    const Scene::HumanoidRestPose* AnimationLibrary::FindRestPose(const AssetRef& vrm)
    {
        if (vrm == AssetRef{})
        {
            return nullptr;
        }
        const std::string key = vrm.guid.ToString();
        if (const auto known = this->rest_pose_by_guid.find(key); known != this->rest_pose_by_guid.end())
        {
            return known->second;
        }
        const Scene::HumanoidRestPose* result = nullptr;
        const std::string path = this->FullPath(vrm);
        if (path.empty())
        {
            LogWarning(LOG_CATEGORY, std::format("GUID の表に無い .vrm（アニメーションを当てない）: {}", key));
        }
        else if (const auto model = Asset::ImportVrm(path); !model)
        {
            LogWarning(LOG_CATEGORY, std::format("{} を読めない（アニメーションを当てない）", path));
        }
        else
        {
            result = &this->rest_poses.emplace_back(Scene::MakeHumanoidRestPose(*model));
        }
        this->rest_pose_by_guid.emplace(key, result);
        return result;
    }

    const Asset::AnimationClip* AnimationLibrary::FindClip(const AssetRef& clip)
    {
        if (clip == AssetRef{})
        {
            return nullptr;
        }
        const std::string key = clip.guid.ToString();
        if (const auto known = this->clip_by_guid.find(key); known != this->clip_by_guid.end())
        {
            return known->second;
        }
        const Asset::AnimationClip* result = nullptr;
        const std::string path = this->FullPath(clip);
        if (path.empty())
        {
            LogWarning(LOG_CATEGORY, std::format("GUID の表に無い .vrma（再生しない）: {}", key));
        }
        else if (auto loaded = Asset::ImportVrma(path); !loaded)
        {
            LogWarning(LOG_CATEGORY, std::format("{} を読めない（再生しない）", path));
        }
        else
        {
            result = &this->clips.emplace_back(std::move(*loaded));
        }
        this->clip_by_guid.emplace(key, result);
        return result;
    }

    std::shared_ptr<const Asset::AnimatorControllerDesc> AnimationLibrary::LoadController(const Guid& guid) const
    {
        const auto relative = this->registry.FindPath(Asset::AssetGuid(guid));
        if (!relative)
        {
            LogWarning(LOG_CATEGORY, std::format("GUID の表に無い .controller（再生しない）: {}", guid.ToString()));
            return nullptr;
        }
        auto loaded = Asset::LoadAnimatorControllerFile(
            this->project_root / std::filesystem::path(std::u8string(relative->begin(), relative->end())));
        if (!loaded)
        {
            const Asset::AnimatorControllerError& error = loaded.error();
            const std::string line = error.line > 0 ? std::format(":{}", error.line) : std::string();
            LogError(LOG_CATEGORY, std::format("{}{}: {}", *relative, line, error.message));
            return nullptr;
        }
        for (const std::string& warning : loaded->warnings)
        {
            LogWarning(LOG_CATEGORY, std::format("{}: {}", *relative, warning));
        }
        return std::make_shared<const Asset::AnimatorControllerDesc>(std::move(loaded->desc));
    }

    std::shared_ptr<const Asset::AnimatorControllerDesc> AnimationLibrary::FindController(const AssetRef& controller)
    {
        if (controller == AssetRef{})
        {
            return nullptr;
        }
        if (const auto known = this->controller_by_guid.find(controller.guid); known != this->controller_by_guid.end())
        {
            return known->second;
        }
        return this->controller_by_guid.emplace(controller.guid, this->LoadController(controller.guid)).first->second;
    }

    void AnimationLibrary::Update(std::span<const Asset::AssetGuid> changed_controllers)
    {
        for (const Asset::AssetGuid& guid : changed_controllers)
        {
            const auto known = this->controller_by_guid.find(guid.GetGuid());
            if (known == this->controller_by_guid.end())
            {
                continue;
            }
            auto loaded = this->LoadController(guid.GetGuid());
            if (loaded && (!known->second || *loaded != *known->second))
            {
                known->second = std::move(loaded);
            }
        }
    }

    std::shared_ptr<const Asset::AvatarMaskData> AnimationLibrary::LoadMask(const Guid& guid) const
    {
        const auto relative = this->registry.FindPath(Asset::AssetGuid(guid));
        if (!relative)
        {
            LogWarning(LOG_CATEGORY, std::format("GUID の表に無い .mask（Mask を使わない）: {}", guid.ToString()));
            return nullptr;
        }
        const auto loaded = Asset::LoadAvatarMaskFile(
            this->project_root / std::filesystem::path(std::u8string(relative->begin(), relative->end())));
        if (!loaded)
        {
            LogError(LOG_CATEGORY, std::format("{}: {}", *relative, loaded.error().message));
            return nullptr;
        }
        return std::make_shared<const Asset::AvatarMaskData>(*loaded);
    }

    std::shared_ptr<const Asset::AvatarMaskData> AnimationLibrary::FindMask(const AssetRef& mask)
    {
        if (mask == AssetRef{})
        {
            return nullptr;
        }
        if (const auto known = this->mask_by_guid.find(mask.guid); known != this->mask_by_guid.end())
        {
            return known->second;
        }
        return this->mask_by_guid.emplace(mask.guid, this->LoadMask(mask.guid)).first->second;
    }

    void AnimationLibrary::UpdateMasks(std::span<const Asset::AssetGuid> changed_masks)
    {
        for (const Asset::AssetGuid& guid : changed_masks)
        {
            const auto known = this->mask_by_guid.find(guid.GetGuid());
            if (known == this->mask_by_guid.end())
            {
                continue;
            }
            auto loaded = this->LoadMask(guid.GetGuid());
            if (loaded && (!known->second || *loaded != *known->second))
            {
                known->second = std::move(loaded);
            }
        }
    }
}
