#pragma once

#include <filesystem>

#include "Common/PersistentDataGuard.h"
#include "Common/TemporaryDirectory.h"
#include "Scene/Application.h"
#include "Scene/PlayerPrefs.h"

namespace SDEngine::Tests
{
    // 作ると、PersistentDataGuard で一時のフォルダに替える。
    // 壊すと、PlayerPrefs のメモリーを空にしてから、フォルダを戻す。重ねて使わない。
    class PlayerPrefsGuard
    {
      public:
        PlayerPrefsGuard() = default;

        ~PlayerPrefsGuard()
        {
            // 1 回目は、テストが使ったパスに書けないことがある。2 回目は必ず書けるフォルダに書き、変更も捨てる。
            Scene::SetPersistentDataPath(this->cleanup.GetPath());
            Scene::ReleasePlayerPrefs();
            Scene::ReleasePlayerPrefs();
        }

        PlayerPrefsGuard(const PlayerPrefsGuard&) = delete;
        PlayerPrefsGuard& operator=(const PlayerPrefsGuard&) = delete;

        // 保存のフォルダ。まだ作っていない。
        [[nodiscard]] std::filesystem::path GetPath() const
        {
            return this->data.GetPath();
        }

      private:
        TemporaryDirectory cleanup;
        PersistentDataGuard data;
    };
}
