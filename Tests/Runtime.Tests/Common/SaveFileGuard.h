#pragma once

#include <filesystem>
#include <string_view>

#include "Common/PersistentDataGuard.h"
#include "Core/StringConversion.h"

namespace SDEngine::Tests
{
    // 作ると、PersistentDataGuard で保存のフォルダを一時のフォルダに替える。壊すと戻す。重ねて使わない。
    class SaveFileGuard
    {
      public:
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
