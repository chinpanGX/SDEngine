#pragma once

#include <filesystem>

#include "Common/TemporaryDirectory.h"
#include "Scene/Application.h"

namespace SDEngine::Tests
{
    // 作ると、まだ無い一時のフォルダを SetPersistentDataPath に渡す。壊すと、空を渡して既定に戻し、フォルダを消す。
    // 前の値は覚えない。重ねて使わない。
    class PersistentDataGuard
    {
      public:
        PersistentDataGuard()
        {
            Scene::SetPersistentDataPath(this->GetPath());
        }

        ~PersistentDataGuard()
        {
            Scene::SetPersistentDataPath({});
        }

        PersistentDataGuard(const PersistentDataGuard&) = delete;
        PersistentDataGuard& operator=(const PersistentDataGuard&) = delete;

        // directory の下の data。
        [[nodiscard]] std::filesystem::path GetPath() const
        {
            return this->directory.GetPath() / "data";
        }

      private:
        TemporaryDirectory directory;
    };
}
