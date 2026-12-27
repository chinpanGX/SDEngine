// テストのマクロは、この印が無いとコンパイルエラーになる。
#define SDENGINE_TEST_ASSEMBLY
#include "Scene/ScriptTest.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Runtime/ScriptTestRunner.h"
#include "Scene/InputAxisSettings.h"
#include "Scene/PhysicsSettings.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SceneWriter.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"

namespace
{
    using SDEngine::Vector3;
    using SDEngine::Asset::PhysicsManagerSettings;
    using SDEngine::Tests::TemporaryDirectory;

    // FixedUpdate の 1 回ごとに、システムが受け取った値。
    struct FixedSteps
    {
        std::vector<float> deltas;
        std::vector<Vector3> gravities;
    };

    // "play mode tests use the asset"
    // のあいだだけ、写す先を指す。ほかのテストがこのシステムを回しても、何も確保しない。
    FixedSteps* recorded_steps = nullptr;

    void Record(FixedSteps& steps, const SDEngine::Scene::SystemContext& context)
    {
        steps.deltas.push_back(context.time.delta_seconds);
        steps.gravities.push_back(context.physics_settings != nullptr ? context.physics_settings->gravity : Vector3{});
    }

    struct PhysicsSettingsRecorderSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            if (recorded_steps != nullptr)
            {
                Record(*recorded_steps, context);
            }
        }
    };

    class FixedStepSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit FixedStepSystem(FixedSteps& steps) : steps(steps)
        {
        }

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            Record(this->steps, context);
        }

      private:
        FixedSteps& steps;
    };

    struct RunnerFixture
    {
        RunnerFixture()
        {
            const std::vector<SDEngine::Scene::SystemDesc> table = {
                SDEngine::Tests::MakeDesc("Fixed", SDEngine::FrameTiming::FixedUpdate,
                                          [this]() { return std::make_unique<FixedStepSystem>(this->steps); }, {})};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
        }

        // 1/60 秒を 60 フレーム回し、その間の FixedUpdate の回数を返す。
        size_t RunOneSecond()
        {
            const size_t before = this->steps.deltas.size();
            for (uint32_t frame = 0; frame < 60; ++frame)
            {
                this->scheduler.BeginFrame();
                this->runner->Run(this->scene, SDEngine::Scene::FrameAdvance{.run_play_only = true}, 1.0f / 60.0f);
            }
            return this->steps.deltas.size() - before;
        }

        SDEngine::TaskScheduler scheduler;
        FixedSteps steps;
        SDEngine::Scene::Scene scene;
        std::optional<SDEngine::Scene::SystemRunner> runner;
    };

    void WriteFile(const std::filesystem::path& file, std::string_view text)
    {
        std::filesystem::create_directories(file.parent_path());
        SDEngine::Tests::WriteTextFile(file, text);
    }

    std::string KnownText()
    {
        return SDEngine::Tests::ReadAllBytes(SDEngine::Tests::TestDataPath("PhysicsManager/known.asset"));
    }

    // 2 秒まで update を繰り返し、真を返したら真。
    bool WaitUntil(const std::function<bool()>& update)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (update())
            {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }
}

SDENGINE_SYSTEM(PhysicsSettingsRecorderSystem, SDEngine::FrameTiming::FixedUpdate)

SDENGINE_PLAY_TEST(PhysicsSettingsOneSecond, "Assets/Scenes/Physics.scene")
{
    ctx.Step(60);
}

TEST_CASE("physics settings: missing and broken files give the defaults")
{
    const TemporaryDirectory project;
    std::vector<std::string> warnings;
    const SDEngine::LogSinkHandle sink = SDEngine::AddLogSink([&warnings](const SDEngine::LogEntry& entry) {
        if (entry.level == SDEngine::LogLevel::Warning)
        {
            warnings.push_back(entry.message);
        }
    });

    const PhysicsManagerSettings missing = SDEngine::Scene::LoadPhysicsSettings(project.GetPath());
    const size_t missing_warnings = warnings.size();
    WriteFile(SDEngine::Scene::GetPhysicsManagerAssetPath(project.GetPath()),
              "--- !u!55 &1\nPhysicsManager:\n  m_Gravity: {x: 1, y: 2, z: 3}\n  m_FixedTimestep: abc\n");
    const PhysicsManagerSettings broken = SDEngine::Scene::LoadPhysicsSettings(project.GetPath());
    SDEngine::RemoveLogSink(sink);

    CHECK(missing == PhysicsManagerSettings{});
    CHECK(missing_warnings == 0);
    CHECK(broken == PhysicsManagerSettings{});
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].contains("Assets/Settings/PhysicsManager.asset"));
    CHECK(warnings[0].contains("m_FixedTimestep"));
}

TEST_CASE("physics settings: a changed file is read again")
{
    const TemporaryDirectory project;
    std::filesystem::create_directories(project.GetPath() / "Assets");
    auto reloader = SDEngine::Scene::PhysicsSettingsReloader::Create(project.GetPath());
    REQUIRE(reloader.has_value());
    CHECK_FALSE((*reloader)->Update().has_value());

    const std::filesystem::path path = SDEngine::Scene::GetPhysicsManagerAssetPath(project.GetPath());
    WriteFile(path, KnownText());
    const auto known = SDEngine::Asset::LoadPhysicsManager(KnownText());
    REQUIRE(known.has_value());
    // 書き終える前の知らせで読むと、途中の値になる。見本の値になるまで待つ。
    CHECK(WaitUntil([&]() { return (*reloader)->Update() == *known; }));

    std::filesystem::remove(path);
    CHECK(WaitUntil([&]() { return (*reloader)->Update() == PhysicsManagerSettings{}; }));
    CHECK_FALSE((*reloader)->Update().has_value());
}

TEST_CASE("physics settings: step of the asset drives fixed update")
{
    const TemporaryDirectory project;
    WriteFile(SDEngine::Scene::GetPhysicsManagerAssetPath(project.GetPath()), KnownText());
    RunnerFixture fixture;
    fixture.runner->SetPhysicsSettings(SDEngine::Scene::LoadPhysicsSettings(project.GetPath()));

    const size_t count = fixture.RunOneSecond();

    CHECK(count >= 99);
    CHECK(count <= 101);
    for (size_t index = 0; index < count; ++index)
    {
        CHECK(fixture.steps.deltas[index] == 0.01f);
        CHECK(fixture.steps.gravities[index] == Vector3{1.5f, -20.0f, 0.25f});
    }
}

TEST_CASE("physics settings: a change during play takes effect in the next run")
{
    RunnerFixture fixture;
    const size_t before = fixture.RunOneSecond();
    CHECK(before >= 49);
    CHECK(before <= 51);
    REQUIRE_FALSE(fixture.steps.gravities.empty());
    CHECK(fixture.steps.gravities[0] == Vector3{0.0f, -9.81f, 0.0f});

    PhysicsManagerSettings settings;
    settings.fixed_timestep = 0.01f;
    fixture.runner->SetPhysicsSettings(settings);

    const size_t after = fixture.RunOneSecond();
    CHECK(after >= 99);
    CHECK(after <= 101);
}

TEST_CASE("physics settings: play mode tests use the asset")
{
    const TemporaryDirectory project;
    SDEngine::Scene::Scene scene;
    const auto scene_text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(scene_text.has_value());
    WriteFile(project.GetPath() / "Assets/Scenes/Physics.scene", *scene_text);
    WriteFile(SDEngine::Scene::GetPhysicsManagerAssetPath(project.GetPath()), KnownText());

    FixedSteps steps;
    recorded_steps = &steps;
    const auto results = SDEngine::RunScriptTests({.project_directory = project.GetPath(),
                                                   .filter = R"(.*\.PhysicsSettingsOneSecond$)",
                                                   .mode = SDEngine::ScriptTestMode::Play});
    recorded_steps = nullptr;

    REQUIRE(results.has_value());
    REQUIRE(results->size() == 1);
    CHECK(steps.deltas.size() >= 99);
    CHECK(steps.deltas.size() <= 101);
}

TEST_CASE("input settings: the reloader still reads changes")
{
    const TemporaryDirectory project;
    std::filesystem::create_directories(project.GetPath() / "Assets");
    auto reloader = SDEngine::Scene::InputAxisSettingsReloader::Create(project.GetPath());
    REQUIRE(reloader.has_value());
    SDEngine::Scene::InputAxisSettings settings;
    CHECK_FALSE((*reloader)->Update(settings));

    WriteFile(SDEngine::Scene::GetInputManagerAssetPath(project.GetPath()),
              "--- !u!13 &1\nInputManager:\n  m_Axes:\n  - m_Name: Steer\n");

    CHECK(WaitUntil([&]() {
        return (*reloader)->Update(settings) && settings.axes.size() == 1 && settings.axes[0].name == "Steer";
    }));
}
