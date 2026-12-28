#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Asset/AssetRegistry.h"
#include "Core/FileWatcher.h"
#include "Core/Guid.h"
#include "Core/Result.h"
#include "Scene/Physics/PhysicsMaterialProvider.h"

namespace SDEngine
{
    // IPhysicsMaterialProvider の実体。GUID の表（AssetRegistry）でパスにし、.physicMaterial を読んで覚える。
    // 引けない参照と読めないファイルの警告は、直るまで 1 回だけ。メインスレッドだけで使う。
    class PhysicsMaterialLibrary final : public Scene::IPhysicsMaterialProvider
    {
      public:
        // 作ると、SetPhysicsMaterialProvider に自分を渡す。壊すと、今の入口が自分なら nullptr に戻す。
        // registry は、このクラスより長く生きていること。project_root は、registry の Scan に渡したフォルダ。
        PhysicsMaterialLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);
        ~PhysicsMaterialLibrary() override;
        PhysicsMaterialLibrary(const PhysicsMaterialLibrary&) = delete;
        PhysicsMaterialLibrary& operator=(const PhysicsMaterialLibrary&) = delete;

        // project_root/Assets の監視を始める。始められなければ、FileWatcher::Create のエラーを返す。
        // 呼ばないか、失敗しても、Find と Update は使える。
        [[nodiscard]] Result<void> StartWatching();
        // GUID の表とファイルの変更を見る。返す値が変わったら版を 1 増やし、true を返す。
        // 表は読むだけで、作り直さない。変更の無いフレームでは、ヒープを確保しない。
        bool Update();

        [[nodiscard]] Physics::SurfaceMaterial Find(const AssetRef& material) override;
        [[nodiscard]] uint64_t GetRevision() const noexcept override;

      private:
        struct Entry
        {
            Asset::AssetGuid guid;
            // 表から引いたパス。表に無ければ空。
            std::string registry_path;
            // 監視の知らせと比べる鍵（NormalizePathKey でそろえた絶対パス）。
            std::string path_key;
            Physics::SurfaceMaterial value;
            // 引けないか読めない警告を出した。読めたら戻す。
            bool is_warned = false;
        };

        // 表を引き直し、パスが変わったか force_load のときに読む。返す値が変わったら true。
        bool Refresh(Entry& entry, bool force_load);
        bool Load(Entry& entry);

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        std::unordered_map<Guid, Entry, GuidHash> entries;
        std::unique_ptr<FileWatcher> watcher;
        // 変更の知らせのパスを、比べる鍵にそろえたもの。使い回す。
        std::vector<std::string> changed_keys;
        uint64_t revision = 1;
    };
}
