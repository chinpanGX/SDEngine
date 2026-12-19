#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

#include "Asset/SceneFile.h"
#include "Core/Result.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/ScriptTest.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine
{
    // PlayContext の中身。テスト 1 つごとに作り、使い回さない。使い回すと、システムのメンバの値と
    // Time Scale が次のテストに残るため。
    // prefabs と scripts は参照で持つので、このクラスより長く生きていること。
    // Step は、今のスレッドの TaskScheduler を使う。作るのは呼ぶ側。
    class RuntimePlayContext final : public Testing::PlayContext
    {
      public:
        RuntimePlayContext(std::filesystem::path project_directory, const Scene::SystemSchedule& schedule,
                           const Asset::PrefabTextSource& prefabs, const Asset::ScriptTypeSource& scripts);

        // テストの関数を呼ぶ前に 1 回呼ぶ。path は、プロジェクトの根からの相対パス（UTF-8）。
        [[nodiscard]] Result<void, Scene::SceneLoadError> LoadScene(std::string_view path);
        // 例外は捕まえない。例外が出たフレームは、GetFrameCount に数えない。
        void Step(uint32_t frame_count) override;
        [[nodiscard]] Scene::Scene& GetScene() override;
        // 終わったフレームの数。
        [[nodiscard]] uint32_t GetFrameCount() const;

      private:
        std::filesystem::path project_directory;
        const Asset::PrefabTextSource& prefabs;
        const Asset::ScriptTypeSource& scripts;
        Scene::Scene scene;
        Scene::SystemRunner runner;
        uint32_t stepped_frames = 0;
    };
}
