#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Async.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"

using SDEngine::FrameTiming;
using SDEngine::Scene::SystemRunMode;
using SDEngine::Tests::MakeDesc;

namespace
{
    using Log = std::vector<std::string>;

    class RecordingSystem final : public SDEngine::Scene::ISystem
    {
      public:
        RecordingSystem(std::shared_ptr<Log> log, std::string label) : log(std::move(log)), label(std::move(label))
        {
        }

        void Update(SDEngine::Scene::SystemContext&) override
        {
            this->log->push_back(this->label);
        }

      private:
        std::shared_ptr<Log> log;
        std::string label;
    };

    std::function<std::unique_ptr<SDEngine::Scene::ISystem>()> Recorder(const std::shared_ptr<Log>& log,
                                                                        std::string label)
    {
        return [log, label = std::move(label)]() { return std::make_unique<RecordingSystem>(log, label); };
    }

    SDEngine::TaskVoid WaitThenRecord(std::shared_ptr<Log> log)
    {
        co_await SDEngine::Async::WaitForTiming(FrameTiming::Simulation);
        log->push_back("task");
    }
}

TEST_CASE("stages run in the order Initialization, Simulation, Presentation every frame")
{
    SDEngine::TaskScheduler scheduler;
    const auto log = std::make_shared<Log>();
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("P", FrameTiming::Presentation, Recorder(log, "P"), {.run_mode = SystemRunMode::Always}),
        MakeDesc("I", FrameTiming::Initialization, Recorder(log, "I"), {.run_mode = SystemRunMode::Always}),
        MakeDesc("S", FrameTiming::Simulation, Recorder(log, "S"), {.run_mode = SystemRunMode::Always}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::Scene scene;
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        scheduler.BeginFrame();
        runner.Run(scene, true);
    }
    CHECK(*log == Log{"I", "S", "P", "I", "S", "P"});
}

TEST_CASE("when not playing, only systems registered as Always run")
{
    SDEngine::TaskScheduler scheduler;
    const auto log = std::make_shared<Log>();
    const std::array<SDEngine::Scene::SystemDesc, 2> table = {{
        MakeDesc("A", FrameTiming::Simulation, Recorder(log, "A"), {.run_mode = SystemRunMode::Always}),
        MakeDesc("P", FrameTiming::Simulation, Recorder(log, "P"), {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::Scene scene;

    scheduler.BeginFrame();
    runner.Run(scene, false);
    CHECK(*log == Log{"A"});

    log->clear();
    scheduler.BeginFrame();
    runner.Run(scene, true);
    CHECK(*log == Log{"A", "P"});
}

TEST_CASE("the run mode defaults to PlayingOnly and TransformSystem is Always")
{
    CHECK(MakeDesc("Any", FrameTiming::Simulation, {}, {}).run_mode == SystemRunMode::PlayingOnly);
    const auto transform = SDEngine::Scene::SystemRegistry::Get().Find("TransformSystem");
    REQUIRE(transform.has_value());
    CHECK(transform->get().run_mode == SystemRunMode::Always);
    CHECK(transform->get().timing == FrameTiming::Simulation);
}

TEST_CASE("a task waiting for a stage resumes before the systems of that stage")
{
    SDEngine::TaskScheduler scheduler;
    const auto log = std::make_shared<Log>();
    const std::array<SDEngine::Scene::SystemDesc, 1> table = {{
        MakeDesc("S", FrameTiming::Simulation, Recorder(log, "S"), {.run_mode = SystemRunMode::Always}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::Scene scene;

    WaitThenRecord(log).Forget();
    scheduler.BeginFrame();
    runner.Run(scene, true);
    CHECK(*log == Log{"task", "S"});
}

TEST_CASE("GetExecutionOrder lists the system names of each stage")
{
    SDEngine::TaskScheduler scheduler;
    const auto log = std::make_shared<Log>();
    const std::array<SDEngine::Scene::SystemDesc, 2> table = {{
        MakeDesc("B", FrameTiming::Simulation, Recorder(log, "B"), {}),
        MakeDesc("A", FrameTiming::Simulation, Recorder(log, "A"), {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    const SDEngine::Scene::SystemRunner runner(*schedule);
    const auto order = runner.GetExecutionOrder();
    CHECK(order[static_cast<uint32_t>(FrameTiming::Simulation)] == Log{"A", "B"});
    CHECK(order[static_cast<uint32_t>(FrameTiming::Initialization)].empty());
}
