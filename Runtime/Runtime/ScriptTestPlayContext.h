#pragma once

#include <cstdint>
#include <filesystem>
#include <source_location>
#include <string>
#include <string_view>

#include "Asset/AssetRegistry.h"
#include "Asset/SceneFile.h"
#include "Core/Input.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/ScriptTest.h"
#include "Scene/SystemRunner.h"
#include "Scene/SceneManager.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine
{
    // PlayContext の中身。テスト 1 つごとに作り、使い回さない。使い回すと、システムのメンバの値と
    // Time Scale が次のテストに残るため。
    // prefabs と scripts は参照で持つので、このクラスより長く生きていること。
    // Step は、今のスレッドの TaskScheduler を使う。作るのは呼ぶ側。
    // registry は、prefabs と scripts が引く表。渡すと、裏で読むシーンには、その写しを使う。作るあいだだけ読む。
    class RuntimePlayContext final : public Testing::PlayContext
    {
      public:
        RuntimePlayContext(std::filesystem::path project_directory, const Scene::SystemSchedule& schedule,
                           const Asset::PrefabTextSource& prefabs, const Asset::ScriptTypeSource& scripts,
                           const Asset::AssetRegistry* registry = nullptr);

        // テストの関数を呼ぶ前に 1 回呼ぶ。path は、プロジェクトの根からの相対パス（UTF-8）。
        [[nodiscard]] Result<void, Scene::SceneLoadError> LoadScene(std::string_view path);
        // 例外は捕まえない。例外が出たフレームは、GetFrameCount に数えない。
        void Step(uint32_t frame_count) override;
        [[nodiscard]] Scene::Scene& GetScene() override;
        void PressKey(Scene::KeyCode key, std::source_location location) override;
        void ReleaseKey(Scene::KeyCode key, std::source_location location) override;
        void PressMouseButton(int32_t button, std::source_location location) override;
        void ReleaseMouseButton(int32_t button, std::source_location location) override;
        void MoveMouse(int32_t dx, int32_t dy) override;
        void ScrollWheel(float steps) override;
        void TypeText(std::string_view text) override;
        void SetComposition(std::string_view text, uint32_t target_begin, uint32_t target_end) override;
        // 終わったフレームの数。
        [[nodiscard]] uint32_t GetFrameCount() const;

      private:
        // key_type と button_type は、押すときと離すときの組。
        void SendKey(std::string_view function, Scene::KeyCode key, InputEventType key_type, InputEventType button_type,
                     const std::source_location& location);
        void SendMouseButton(std::string_view function, int32_t button, InputEventType type,
                             const std::source_location& location);

        std::filesystem::path project_directory;
        const Asset::PrefabTextSource& prefabs;
        const Asset::ScriptTypeSource& scripts;
        // 作るときに 1 回だけ読む。ファイルの変更は見ない。runner が指すので、それより先に宣言して後に壊す。
        Asset::BuildSceneList build_scenes;
        Scene::SceneManager scene_manager;
        Scene::Scene scene;
        Scene::SystemRunner runner;
        // テストの中だけのクリップボード。利用者のクリップボードを変えないため。テストごとに空から始まる。
        // play_input の関数が指すので、それより先に宣言して後に壊す。
        std::string clipboard;
        // フレームをまたいで同じものを使う。押したままのキーとボタンは、この中の collector が持つ。
        Scene::PlayInput play_input;
        // MouseMove は絶対の位置で渡すので、移動量を足した位置を持つ。
        Int2 fake_mouse_position;
        uint32_t stepped_frames = 0;
    };
}
