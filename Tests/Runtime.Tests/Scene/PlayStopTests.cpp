#include <array>
#include <functional>
#include <memory>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Guid.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/SceneCommandApplier.h"
#include "Scene/EntityInfo.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/Transform.h"
#include "Scene/WorldSwap.h"

using SDEngine::FrameTiming;
using SDEngine::Scene::PlayState;
using SDEngine::Scene::SystemRunMode;
using SDEngine::Tests::MakeDesc;

namespace
{
    // 「再生中だけ」のテスト用のシステム。全エンティティの位置を毎フレーム動かす（再生中のシステムの結果の代わり）。
    class MoveSystem final : public SDEngine::Scene::ISystem
    {
      public:
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            context.scene.ForEach<SDEngine::Scene::Transform>([](SDEngine::Scene::Entity entity) {
                entity.Get<SDEngine::Scene::Transform>().local_position.x += 1.0f;
            });
        }
    };

    // 「常に」のシステム。動いた回数を数える。
    class AlwaysCountSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit AlwaysCountSystem(std::shared_ptr<int> count) : count(std::move(count))
        {
        }

        void Update(SDEngine::Scene::SystemContext&) override
        {
            ++*this->count;
        }

      private:
        std::shared_ptr<int> count;
    };

    std::string ReadScene(const char* name)
    {
        const std::string text =
            SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Scenes" / name);
        REQUIRE_FALSE(text.empty());
        return text;
    }

    // Scene、SystemRunner、PlayController をまとめたテストの道具。
    class TestWorld
    {
      public:
        explicit TestWorld(const std::string& document)
            : always_count(std::make_shared<int>(0)),
              table({{
                  MakeDesc("Move", FrameTiming::Simulation, [] { return std::make_unique<MoveSystem>(); }, {}),
                  MakeDesc("AlwaysCount", FrameTiming::Simulation,
                           [count = this->always_count] { return std::make_unique<AlwaysCountSystem>(count); },
                           {.run_mode = SystemRunMode::Always}),
              }}),
              schedule(SDEngine::Scene::BuildSchedule(this->table)), holder(std::make_unique<SDEngine::Scene::Scene>())
        {
            REQUIRE(this->schedule.has_value());
            this->runner = std::make_unique<SDEngine::Scene::SystemRunner>(*this->schedule);
            auto scene = SDEngine::Scene::RebuildFromSceneYaml(document);
            REQUIRE(scene.has_value());
            this->holder.Replace(std::move(*scene));
        }

        void Play()
        {
            this->controller.SetState(PlayState::Playing);
        }

        // 停止は、システムを止めるだけ（ワールドは戻さない。Q-PLAY-01）。
        void Stop()
        {
            this->controller.SetState(PlayState::Stopped);
        }

        void RunFrames(int count)
        {
            for (int frame = 0; frame < count; ++frame)
            {
                this->scheduler.BeginFrame();
                this->runner->Run(this->holder.Get(), this->controller.BeginFrame(), 1.0f / 60.0f);
            }
        }

        // エディタの全体送りの代わり。エディタのデータ（YAML）でワールドを入れ替える。
        [[nodiscard]] bool SwapFrom(const std::string& document)
        {
            auto scene = SDEngine::Scene::RebuildFromSceneYaml(document);
            if (!scene.has_value())
            {
                return false;
            }
            this->holder.Replace(std::move(*scene));
            return true;
        }

        [[nodiscard]] SDEngine::Scene::Scene& GetScene()
        {
            return this->holder.Get();
        }

        [[nodiscard]] std::string Written()
        {
            const auto written = SDEngine::Scene::WriteSceneYaml(this->holder.Get());
            REQUIRE(written.has_value());
            return *written;
        }

        [[nodiscard]] int GetAlwaysCount() const
        {
            return *this->always_count;
        }

      private:
        SDEngine::TaskScheduler scheduler;
        std::shared_ptr<int> always_count;
        std::array<SDEngine::Scene::SystemDesc, 2> table;
        decltype(SDEngine::Scene::BuildSchedule(table)) schedule;
        SDEngine::Scene::SceneHolder holder;
        std::unique_ptr<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::PlayController controller;
    };
}

// 受け入れ条件 2（再生中に編集しなければ、再生前と一致する）
TEST_CASE("after play and stop without edits the world equals the scene before play")
{
    const std::string document = ReadScene("ecs06_three_levels.scene");
    TestWorld world(document);
    REQUIRE(world.Written() == document);
    world.Play();
    world.RunFrames(10);
    // 「再生中だけ」のシステムが、位置を動かしてワールドをエディタのデータからずらす。
    REQUIRE(world.Written() != document);

    world.Stop();
    REQUIRE(world.SwapFrom(document));
    CHECK(world.Written() == document);
}

// 受け入れ条件 1（停止後にワールド = エディタのデータ）
TEST_CASE("after play and stop with an edit during play the world equals the edited editor data")
{
    const std::string document = ReadScene("ecs06_three_levels.scene");
    TestWorld world(document);
    world.Play();
    world.RunFrames(3);

    // 再生中の編集は、エディタのデータとワールドの両方に同じ変更を入れる（X-01、Q-PLAY-02）。
    std::string edited = document;
    const auto position = edited.find("m_Name: \"Root\"");
    REQUIRE(position != std::string::npos);
    edited.replace(position, std::string("m_Name: \"Root\"").size(), "m_Name: \"Renamed\"");
    const auto root = world.GetScene().FindEntity(*SDEngine::Guid::Parse("0123456789abcdef0123456789abcdef"));
    REQUIRE(root.has_value());
    // ワールドへの編集は、FR-EDT-03 の命令の反映の経路（SceneCommandApplier）で入れる。
    SDEngine::EditorLink::Envelope envelope;
    envelope.kind = SDEngine::EditorLink::MessageKind::Command;
    envelope.type = "SetFields";
    envelope.body = {
        {"guid", "0123456789abcdef0123456789abcdef"}, {"component", "EntityInfo"}, {"fields", {{"name", "Renamed"}}}};
    REQUIRE(SDEngine::EditorLink::SceneCommandApplier{}.Apply(world.GetScene(), envelope).has_value());
    CHECK(root->Get<SDEngine::Scene::EntityInfo>().name == "Renamed");
    world.RunFrames(3);

    world.Stop();
    REQUIRE(world.SwapFrom(edited));
    // システムの結果（位置の変化）だけが消え、編集は残る。
    CHECK(world.Written() == edited);
}

// D-ECS-09
TEST_CASE("systems marked always keep running after stop")
{
    TestWorld world(ReadScene("ecs06_three_levels.scene"));
    world.Play();
    world.RunFrames(2);
    CHECK(world.GetAlwaysCount() == 2);

    world.Stop();
    const std::string before = world.Written();
    world.RunFrames(4);
    CHECK(world.GetAlwaysCount() == 6);
    // 「再生中だけ」のシステムは動かない。
    CHECK(world.Written() == before);
}
