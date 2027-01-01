#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "Asset/AssetRegistry.h"
#include "Core/StringHash.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/VolumeInputBuilder.h"
#include "Scene/PlayController.h"

namespace SDEngine
{
    // Volume Profile を、プロジェクトのファイルから読んで持ち続ける。
    // registry は、このオブジェクトより長く残す。メインスレッドだけで使う。
    class VolumeProfileFiles
    {
      public:
        // log_prefix は、読めないときの警告の先頭の文字。
        VolumeProfileFiles(const Asset::AssetRegistry& registry, std::filesystem::path project_root,
                           std::string log_prefix);

        // path は、プロジェクトの根からの / 区切り。読めないものは null。読めなかったことも覚える。
        [[nodiscard]] const RenderPipeline::VolumeProfile* Find(std::string_view path);
        // advance.restarts_play が真になったあと、advance.run_play_only が真の最初の呼び出しで、
        // 覚えたものを全部捨てる。前に返したポインタは無効になる。
        // 前の再生のあとに保存した変更を、次の再生で読むため。
        void BeginFrame(const Scene::FrameAdvance& advance);

        // 覚えている Profile。ファイルを読まない。覚えていないパスと、読めなかったパスは null。path は Find と同じ。
        [[nodiscard]] const RenderPipeline::VolumeProfile* FindLoaded(std::string_view path) const;
        // ほかのスレッドで読んだ Profile を受け取る。空は、読めなかったこと（Find と同じ警告を出す）。
        // 覚えているパスなら何もしない（前に返したポインタを壊さないため）。
        void AddLoaded(std::string_view path, std::optional<RenderPipeline::VolumeProfile> profile);
        // Find がファイルを読んだ回数。失敗も数える。AddLoaded で受け取った分は数えない。
        [[nodiscard]] uint32_t GetFileReadCount() const noexcept;

      private:
        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        std::string log_prefix;
        // 毎フレーム引かれるので、読めなかったものも空で覚えて、読み直さない。
        std::unordered_map<std::string, std::optional<RenderPipeline::VolumeProfile>, StringHash, std::equal_to<>>
            profiles;
        bool needs_discard = false;
        uint32_t file_read_count = 0;
    };

    // エディタの実行での引き方。先に receiver の FindDocument、無ければ files。
    // 切り替えたシーンだけが使う Profile は、エディタから届かないので、ファイルから読む。
    // registry、receiver、files は、返した関数より長く残す。
    [[nodiscard]] VolumeProfileResolver MakeEditorProfileResolver(const Asset::AssetRegistry& registry,
                                                                  const EditorLink::SyncReceiver& receiver,
                                                                  VolumeProfileFiles& files);
} // namespace SDEngine
