#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/Transform.h"

using SDEngine::FrameTiming;
using SDEngine::Tests::MakeDesc;
using SDEngine::Tests::TestGuid;

namespace
{
    // 再生中だけ動くテスト用のシステム。経過時間で、エンティティごとに違う速さで位置を動かす。
    class MoveByDeltaSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit MoveByDeltaSystem(std::vector<SDEngine::Guid> targets) : targets(std::move(targets))
        {
        }

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            float speed = 1.0f;
            for (const SDEngine::Guid& guid : this->targets)
            {
                auto& transform = context.scene.FindEntity(guid)->Get<SDEngine::Scene::Transform>();
                transform.local_position.x += context.time.delta_seconds * speed;
                transform.local_position.y += context.time.delta_seconds * speed * 0.5f;
                speed += 1.0f;
            }
        }

      private:
        std::vector<SDEngine::Guid> targets;
    };

    // 3 階層（親、子、孫）と、もう 1 つの根。
    void BuildThreeLevels(SDEngine::Scene::Scene& scene, std::vector<SDEngine::Guid>& guids)
    {
        for (uint32_t index = 1; index <= 4; ++index)
        {
            const auto entity = scene.CreateEntity(TestGuid(index));
            REQUIRE(entity.has_value());
            entity->Add(SDEngine::Scene::EntityInfo{.name = "entity" + std::to_string(index)});
            entity->Add(SDEngine::Scene::Transform{});
            guids.push_back(TestGuid(index));
        }
        REQUIRE(scene.SetParent(*scene.FindEntity(TestGuid(2)), *scene.FindEntity(TestGuid(1)), 0).has_value());
        REQUIRE(scene.SetParent(*scene.FindEntity(TestGuid(3)), *scene.FindEntity(TestGuid(2)), 0).has_value());
        scene.MoveToRoot(*scene.FindEntity(TestGuid(4)), 1);
    }

    std::string RunFrames(uint32_t frame_count, float fixed_delta, float time_scale)
    {
        SDEngine::TaskScheduler scheduler;
        SDEngine::Scene::Scene scene;
        std::vector<SDEngine::Guid> guids;
        BuildThreeLevels(scene, guids);

        const std::array<SDEngine::Scene::SystemDesc, 1> table = {{
            MakeDesc("MoveByDelta", FrameTiming::Simulation,
                     [guids] { return std::make_unique<MoveByDeltaSystem>(guids); }, {}),
        }};
        const auto schedule = SDEngine::Scene::BuildSchedule(table);
        REQUIRE(schedule.has_value());
        SDEngine::Scene::SystemRunner runner(*schedule);
        runner.GetGameClock().SetTimeScale(time_scale);
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            scheduler.BeginFrame();
            runner.Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true, .is_step = false}, fixed_delta);
        }
        const auto text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }
}

// 受け入れ条件 1（FR-TIME-03）
TEST_CASE("running N frames with a fixed delta gives the same result every time")
{
    constexpr uint32_t FRAME_COUNT = 600;
    constexpr float FIXED_DELTA = 1.0f / 60.0f;
    const std::string first = RunFrames(FRAME_COUNT, FIXED_DELTA, 1.5f);
    const std::string second = RunFrames(FRAME_COUNT, FIXED_DELTA, 1.5f);
    CHECK(first == second); // 文字列（float は 9 桁）が完全に一致する
    // 動いていること（空の結果どうしの一致ではないこと）と、Time Scale が結果に効いていること。
    CHECK(first != RunFrames(0, FIXED_DELTA, 1.5f));
    CHECK(first != RunFrames(FRAME_COUNT, FIXED_DELTA, 1.0f));
}
