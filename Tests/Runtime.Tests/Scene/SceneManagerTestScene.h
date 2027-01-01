#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuildSceneListFile.h"
#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Core/TaskScheduler.h"
#include "Scene/EntityInfo.h"
#include "Scene/PlayController.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneManager.h"
#include "Scene/SceneWriter.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"

namespace SDEngine::Tests
{
    // シーンの切り替えのテストが使う、エンティティの 1 行。
    struct SwitchEntity
    {
        uint32_t id = 0;
        std::string name;
        Vector3 position;
        // 親の id。0 は根。親は、この行より前に書く。
        uint32_t parent = 0;
    };

    // A は 3 個（根 2、子 1）、B は 2 個（根 1、子 1）。
    inline constexpr uint32_t SCENE_A_COUNT = 3;
    inline constexpr uint32_t SCENE_B_COUNT = 2;
    inline const std::array<SwitchEntity, 3> SCENE_A_ENTITIES = {{
        {.id = 101, .name = "A1", .position = {1.0f, 0.0f, 0.0f}},
        {.id = 102, .name = "A2", .position = {2.0f, 0.0f, 0.0f}},
        {.id = 103, .name = "A3", .position = {0.0f, 1.0f, 0.0f}, .parent = 101},
    }};
    inline const std::array<SwitchEntity, 2> SCENE_B_ENTITIES = {{
        {.id = 201, .name = "B1", .position = {0.0f, 2.0f, 0.0f}},
        {.id = 202, .name = "B2", .position = {1.0f, 0.0f, 0.0f}, .parent = 201},
    }};

    // エンティティの表から、ランタイムが読むシーンの YAML を作る。configure は、書く前に部品を足す。
    [[nodiscard]] inline std::string MakeSceneYaml(std::span<const SwitchEntity> entities,
                                                   const Scene::RenderSettings& settings = {},
                                                   const std::function<void(Scene::Scene&)>& configure = {})
    {
        Scene::Scene scene;
        for (const SwitchEntity& row : entities)
        {
            Scene::Entity entity = *scene.CreateEntity(TestGuid(row.id));
            entity.Add<Scene::EntityInfo>(Scene::EntityInfo{.name = row.name});
            entity.Add<Scene::Transform>(Scene::Transform{.local_position = row.position});
            if (row.parent != 0)
            {
                REQUIRE(scene.SetParent(entity, *scene.FindEntity(TestGuid(row.parent)), 0).has_value());
            }
        }
        scene.SetRenderSettings(settings);
        if (configure)
        {
            configure(scene);
        }
        const auto text = Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }

    // Scene の警告とエラーのログを集める。
    class SceneLogCapture
    {
      public:
        SceneLogCapture()
        {
            this->handle = AddLogSink([this](const LogEntry& entry) {
                if (entry.category != "Scene")
                {
                    return;
                }
                if (entry.level == LogLevel::Warning)
                {
                    this->warnings.push_back(entry.message);
                }
                else if (entry.level == LogLevel::Error)
                {
                    this->errors.push_back(entry.message);
                }
            });
        }

        ~SceneLogCapture()
        {
            RemoveLogSink(this->handle);
        }

        SceneLogCapture(const SceneLogCapture&) = delete;
        SceneLogCapture& operator=(const SceneLogCapture&) = delete;

        std::vector<std::string> warnings;
        std::vector<std::string> errors;

      private:
        LogSinkHandle handle = 0;
    };

    // LoadSceneAsync の、エンティティを作る前までの進み。
    inline constexpr float READY = 0.9f;
    inline constexpr std::chrono::seconds WAIT_LIMIT(20);

    template <typename Predicate> [[nodiscard]] bool WaitUntil(Predicate&& is_done)
    {
        const auto limit = std::chrono::steady_clock::now() + WAIT_LIMIT;
        while (!is_done())
        {
            if (std::chrono::steady_clock::now() > limit)
            {
                return false;
            }
            std::this_thread::yield();
        }
        return true;
    }

    // ランタイムと同じ SystemRunner と PlayController で回す。段階ごとに、テストが渡した関数を呼ぶ。
    class SceneSwitchFixture
    {
      public:
        using Callback = std::function<void(Scene::SystemContext&)>;

        // uses_registered_systems が真なら、登録済みのシステム（物理、UI、カメラなど）も回す。
        explicit SceneSwitchFixture(bool uses_registered_systems = false)
        {
            std::vector<Scene::SystemDesc> table;
            if (uses_registered_systems)
            {
                const auto registered = Scene::SystemRegistry::Get().GetSystems();
                table.assign(registered.begin(), registered.end());
            }
            constexpr std::array<std::string_view, FRAME_TIMING_COUNT> NAMES = {
                "SwitchTestInitialization", "SwitchTestFixedUpdate", "SwitchTestSimulation", "SwitchTestPresentation"};
            for (uint32_t stage = 0; stage < FRAME_TIMING_COUNT; ++stage)
            {
                Scene::SystemDesc desc;
                desc.name = std::string(NAMES[stage]);
                desc.timing = static_cast<FrameTiming>(stage);
                desc.factory = [this, stage]() { return std::make_unique<CallbackSystem>(this->on_stage[stage]); };
                table.push_back(std::move(desc));
            }
            Scene::SystemDesc always;
            always.name = "SwitchTestAlways";
            always.timing = FrameTiming::Simulation;
            always.run_mode = Scene::SystemRunMode::Always;
            always.factory = [this]() { return std::make_unique<CallbackSystem>(this->on_always); };
            table.push_back(std::move(always));

            const auto schedule = Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->runner->SetSceneManager(&this->manager);
            this->controller.SetState(Scene::PlayState::Playing);
            this->sources.scenes = [this](std::string_view path) -> std::optional<std::string> {
                const auto found = this->texts.find(std::string(path));
                return found == this->texts.end() ? std::nullopt : std::optional<std::string>(found->second);
            };
        }

        [[nodiscard]] static std::string PathOf(std::string_view name)
        {
            return "Assets/Scenes/" + std::string(name) + ".scene";
        }

        // 一覧に 1 行足す。text が nullopt なら、一覧にあるが、ファイルは引けない。
        void AddScene(std::string_view name, std::optional<std::string> text, bool is_enabled = true)
        {
            this->build_scenes.scenes.push_back(Asset::BuildScene{.path = PathOf(name), .enabled = is_enabled});
            if (text.has_value())
            {
                this->texts[PathOf(name)] = std::move(*text);
            }
        }

        // A（0 番）と B（1 番）を足す。
        void AddDefaultScenes()
        {
            this->AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES));
            this->AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES));
        }

        // name のシーンを、起動のときと同じ道で読む。
        void Start(std::string_view name)
        {
            this->sources.build_scenes = &this->build_scenes;
            this->manager.SetSources(this->sources);
            REQUIRE(Scene::LoadSceneYaml(this->scene, this->texts.at(PathOf(name)), this->sources.prefabs,
                                         this->sources.scripts)
                        .has_value());
            this->manager.SetStartScene(PathOf(name));
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->runner->Run(this->scene, this->controller.BeginFrame(), this->delta_seconds, this->play_input);
            this->scene.FlushEntityCommands(this->sources.prefabs, this->sources.scripts);
        }

        [[nodiscard]] Vector3 PositionOf(uint32_t id)
        {
            return this->scene.FindEntity(TestGuid(id))->Read<Scene::Transform>().local_position;
        }

        TaskScheduler scheduler;
        std::array<Callback, FRAME_TIMING_COUNT> on_stage;
        Callback on_always;
        std::unordered_map<std::string, std::string> texts;
        Scene::SceneManagerSources sources;
        Asset::BuildSceneList build_scenes;
        Scene::SceneManager manager;
        Scene::Scene scene;
        std::optional<Scene::SystemRunner> runner;
        Scene::PlayController controller;
        Scene::PlayInput* play_input = nullptr;
        // 既定の 1 刻み（0.02 秒）より長くして、どのフレームでも FixedUpdate が 1 回は回るようにする。
        float delta_seconds = 0.03f;

      private:
        class CallbackSystem final : public Scene::ISystem
        {
          public:
            explicit CallbackSystem(Callback& callback) : callback(callback)
            {
            }

            void Update(Scene::SystemContext& context) override
            {
                if (this->callback)
                {
                    this->callback(context);
                }
            }

          private:
            Callback& callback;
        };
    };

    // is_done が真になるまで、フレームを回す。ワーカーの終わりは、時間でなく結果で待つ。
    template <typename Predicate> [[nodiscard]] bool RunFramesUntil(SceneSwitchFixture& fixture, Predicate&& is_done)
    {
        return WaitUntil([&]() {
            if (is_done())
            {
                return true;
            }
            fixture.RunFrame();
            return false;
        });
    }
}
