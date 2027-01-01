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
            ++this->file_read_count;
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

    const RenderPipeline::VolumeProfile* VolumeProfileFiles::FindLoaded(std::string_view path) const
    {
        const auto found = this->profiles.find(path);
        return found != this->profiles.end() && found->second ? &*found->second : nullptr;
    }

    void VolumeProfileFiles::AddLoaded(std::string_view path, std::optional<RenderPipeline::VolumeProfile> profile)
    {
        if (this->profiles.contains(path))
        {
            return;
        }
        if (!profile)
        {
            LogWarning(std::format("{}Volume Profile を読めない: {}", this->log_prefix, path));
        }
        this->profiles.emplace(std::string(path), std::move(profile));
    }

    uint32_t VolumeProfileFiles::GetFileReadCount() const noexcept
    {
        return this->file_read_count;
    }

    void VolumeProfileFiles::BeginFrame(const Scene::FrameAdvance& advance)
    {
        if (advance.restarts_play)
        {
            this->needs_discard = true;
        }
        // 再生の始まりの知らせは、停止したフレームに届く。そのフレームでは、残っているシーンを描くためにまだ引かれる。
        // そこで捨てると、すぐに読み直して覚えるので、停止中に保存した変更を読めない。進み始めたフレームで捨てる。
        if (this->needs_discard && advance.run_play_only)
        {
            this->needs_discard = false;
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
