#pragma once

#include <filesystem>
#include <string_view>

#include "Common/PersistentDataGuard.h"
#include "Core/StringConversion.h"
#include "Scene/SaveFile.h"

namespace SDEngine::Tests
{
    // 作ると、PersistentDataGuard で保存のフォルダを一時のフォルダに替える。壊すと戻す。重ねて使わない。
    // WriteAsync を使うテストでは、TaskScheduler より後に作る。壊すときに残りの書き込みを書き終え、
    // 待っている続きがその場で再開して、スケジューラに次の段階の待ちを登録するため。
    // スケジューラが先に壊れていると、その登録でテストの exe が止まる。
    class SaveFileGuard
    {
      public:
        SaveFileGuard() = default;

        ~SaveFileGuard()
        {
            // 裏の書き込みが残ると、フォルダを戻したあとに、消した一時のフォルダへ書く。
            Scene::FlushSaveFiles();
        }

        SaveFileGuard(const SaveFileGuard&) = delete;
        SaveFileGuard& operator=(const SaveFileGuard&) = delete;

        // 保存のフォルダの下の Saves。まだ作っていない。
        [[nodiscard]] std::filesystem::path GetPath() const
        {
            return this->data.GetPath() / "Saves";
        }

        [[nodiscard]] std::filesystem::path GetFile(std::string_view name) const
        {
            return this->GetPath() / (ToWide(name) + L".json");
        }

        [[nodiscard]] std::filesystem::path GetBackup(std::string_view name) const
        {
            return this->GetPath() / (ToWide(name) + L".json.bak");
        }

      private:
        PersistentDataGuard data;
    };
}
