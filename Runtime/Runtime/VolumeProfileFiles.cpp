#include "Runtime/VolumeProfileFiles.h"

#include <format>
#include <utility>

#include "Core/Log.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"

namespace SDEngine
{
    VolumeProfileFiles::VolumeProfileFiles(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_,
                                           std::string log_prefix_)
        : registry(registry_), project_root(std::move(project_root_)), log_prefix(std::move(log_prefix_))
    {
    }

    const RenderPipeline::VolumeProfile* VolumeProfileFiles::Find(std::string_view path)
    {
        auto found = this->profiles.find(path);
        if (found == this->profiles.end())
        {
            auto loaded = RenderPipeline::LoadVolumeProfile(
                this->project_root / std::filesystem::path(std::u8string(path.begin(), path.end())), &this->registry);
            if (!loaded)
            {
                LogWarning(std::format("{}Volume Profile を読めない: {}", this->log_prefix, path));
            }
            found =
                this->profiles
                    .emplace(std::string(path),
                             loaded ? std::optional<RenderPipeline::VolumeProfile>(std::move(*loaded)) : std::nullopt)
                    .first;
        }
        return found->second ? &*found->second : nullptr;
    }

    void VolumeProfileFiles::BeginFrame(const Scene::FrameAdvance& advance)
    {
        if (advance.restarts_play)
        {
            this->profiles.clear();
        }
    }

    VolumeProfileResolver MakeEditorProfileResolver(const Asset::AssetRegistry& registry,
                                                    const EditorLink::SyncReceiver& receiver, VolumeProfileFiles& files)
    {
        return [&receiver, from_files = MakeGuidProfileResolver(registry, [&files](std::string_view path) {
                               return files.Find(path);
                           })](std::string_view reference) -> const RenderPipeline::VolumeProfile* {
            // 届いたドキュメントは、receiver が次の全体送りまで持ち続ける。
            const auto* sent = static_cast<const RenderPipeline::VolumeProfile*>(
                receiver.FindDocument(RenderPipeline::VOLUME_PROFILE_KIND, reference).get());
            return sent != nullptr ? sent : from_files(reference);
        };
    }
} // namespace SDEngine
