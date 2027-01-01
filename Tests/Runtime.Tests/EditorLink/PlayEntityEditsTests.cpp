#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/LoopbackServer.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/PlayEntityEdits.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SceneSwitchSyncFixture.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/Transform.h"

namespace
{
    using SDEngine::Vector3;
    using SDEngine::EditorLink::BatchItem;
    using SDEngine::EditorLink::EditorSession;
    using SDEngine::EditorLink::EditPlayEntity;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FrameWriter;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::SwitchSyncFixture;
    using SDEngine::Tests::TestGuid;

    constexpr uint32_t CUBE = 101;
    constexpr uint32_t MISSING = 999;

    [[nodiscard]] BatchItem MakeSetFields(uint32_t id, std::string_view component, nlohmann::json fields)
    {
        return {.type = "SetFields",
                .body = {{"guid", TestGuid(id).ToString()}, {"component", component}, {"fields", std::move(fields)}}};
    }

    [[nodiscard]] std::string MakeSceneA(float x)
    {
        std::vector<SwitchEntity> rows(SDEngine::Tests::SCENE_A_ENTITIES.begin(),
                                       SDEngine::Tests::SCENE_A_ENTITIES.end());
        rows[0].position.x = x;
        return SDEngine::Tests::MakeSceneYaml(rows);
    }

    // 警告とエラーを、分類を問わずに控える。
    class WarningCapture
    {
      public:
        WarningCapture()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Warning || entry.level == SDEngine::LogLevel::Error)
                {
                    this->messages.push_back(entry.message);
                }
            });
        }

        ~WarningCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        WarningCapture(const WarningCapture&) = delete;
        WarningCapture& operator=(const WarningCapture&) = delete;

        std::vector<std::string> messages;

      private:
        SDEngine::LogSinkHandle handle = 0;
    };

    // 再生中の A と、それにつないだ EditorSession。エディタの側は LoopbackServer。
    struct SessionRig
    {
        SessionRig()
        {
            this->fixture.base.AddDefaultScenes();
            this->fixture.StartWith(MakeSceneA(5.0f));
            this->fixture.base.controller.SetState(PlayState::Playing);
            auto connected = EditorSession::Connect({"127.0.0.1", this->server.GetPort()});
            REQUIRE(connected.has_value());
            this->session = std::move(*connected);
            REQUIRE(this->server.Accept());
            this->session->SetPlayController(&this->fixture.base.controller);
        }

        void Write(const Envelope& envelope)
        {
            this->server.Write(FrameWriter::Encode(envelope.ToJson()));
        }

        // ランタイムの 1 フレームと同じ順で、count 個のメッセージを受け終えるまで回す。
        void RunUntilReceived(uint32_t count)
        {
            uint32_t received = 0;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (received < count && std::chrono::steady_clock::now() < deadline)
            {
                received += this->session->ProcessCommands(this->fixture.receiver, this->fixture.frame_index).received;
                this->fixture.Frame();
            }
            REQUIRE(received == count);
        }

        SwitchSyncFixture fixture;
        SDEngine::Tests::LoopbackServer server;
        std::unique_ptr<EditorSession> session;
    };
}

TEST_CASE("play entity edit: sets a field of a running entity")
{
    SDEngine::Scene::Scene scene;
    SDEngine::Scene::Entity entity = *scene.CreateEntity(TestGuid(CUBE));
    entity.Add<SDEngine::Scene::EntityInfo>(SDEngine::Scene::EntityInfo{.name = "Spawned"});
    if (!entity.Has<Transform>())
    {
        entity.Add<Transform>(Transform{});
    }
    entity.Get<Transform>().local_position = {1.0f, 2.0f, 3.0f};

    const EditPlayEntity edit{.commands = {MakeSetFields(CUBE, "Transform", {{"localPosition.0", 9.0}})}};
    SDEngine::EditorLink::ApplyPlayEntityEdit(scene, edit, PlayState::Stopped);
    CHECK(entity.Read<Transform>().local_position.x == 1.0f);

    SDEngine::EditorLink::ApplyPlayEntityEdit(scene, edit, PlayState::Playing);
    const Vector3 position = entity.Read<Transform>().local_position;
    CHECK(position.x == 9.0f);
    CHECK(position.y == 2.0f);
    CHECK(position.z == 3.0f);
}

TEST_CASE("play entity edit: a missing target is discarded")
{
    SessionRig rig;
    BatchItem item;
    SUBCASE("a destroyed entity")
    {
        item = MakeSetFields(MISSING, "Transform", {{"localPosition.0", 9.0}});
    }
    SUBCASE("a missing component")
    {
        item = MakeSetFields(CUBE, "Light", {{"intensity", 9.0}});
    }
    SUBCASE("a value of another type")
    {
        item = MakeSetFields(CUBE, "Transform", {{"localPosition.0", "abc"}});
    }

    WarningCapture capture;
    rig.Write(SDEngine::EditorLink::MakeEnvelope(EditPlayEntity{.commands = {item}}));
    rig.RunUntilReceived(1);

    CHECK(capture.messages.empty());
    CHECK(rig.fixture.PositionOf(CUBE).x == 5.0f);
    CHECK(rig.fixture.GetScene().GetEntityCount() == SDEngine::Tests::SCENE_A_COUNT);
    // 断りの ack と、全体の送り直しの求めが、エディタに出ていないこと。
    while (const auto frame = rig.server.ReadFrame(100))
    {
        CAPTURE(*frame);
        CHECK(frame->find("NeedResync") == std::string::npos);
        CHECK(frame->find("\"code\"") == std::string::npos);
    }
}

TEST_CASE("play entity edit: an edit through the session reaches the scene")
{
    SessionRig rig;
    rig.Write(SDEngine::EditorLink::MakeEnvelope(
        EditPlayEntity{.commands = {MakeSetFields(CUBE, "Transform", {{"localPosition.0", 9.0}})}}));
    rig.RunUntilReceived(1);
    CHECK(rig.fixture.PositionOf(CUBE).x == 9.0f);
}

TEST_CASE("play entity edit: stopped discards the edit")
{
    SessionRig rig;
    const std::string yaml = MakeSceneA(7.0f);
    // digest は、同じ YAML から作った別の Scene で計算する。
    SDEngine::Scene::SceneHolder other_holder{std::make_unique<SDEngine::Scene::Scene>()};
    SDEngine::EditorLink::SyncReceiver other(other_holder);
    REQUIRE(SDEngine::Scene::LoadSceneYaml(other_holder.Get(), yaml, {}, {}).has_value());
    uint32_t count = 0;
    const int64_t digest = other.ComputeDigest(count);
    const int32_t epoch = rig.fixture.epoch + 1;
    const int32_t entity_count = static_cast<int32_t>(count);

    // 編集、停止、全体送りを、この順に 1 回で書く。
    rig.Write(SDEngine::EditorLink::MakeEnvelope(
        EditPlayEntity{.commands = {MakeSetFields(CUBE, "Transform", {{"localPosition.0", 9.0}})}}));
    rig.Write(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::SetPlayState{.state = "stopped"}));
    rig.Write(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::SyncBegin{
        .epoch = epoch, .reason = SDEngine::EditorLink::SyncReason::Manual, .entity_count = entity_count}));
    rig.Write(
        SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::SyncChunk{.epoch = epoch, .index = 0, .yaml = yaml}));
    rig.Write(SDEngine::EditorLink::MakeEnvelope(
        SDEngine::EditorLink::SyncEnd{.epoch = epoch, .entity_count = entity_count, .digest = digest}));
    rig.RunUntilReceived(5);
    rig.fixture.Frame();

    CHECK(rig.fixture.base.controller.GetState() == PlayState::Stopped);
    CHECK(rig.fixture.PositionOf(CUBE).x == 7.0f);
}

TEST_CASE("play entity edit: structural commands are refused")
{
    SDEngine::Scene::Scene scene;
    SDEngine::Scene::Entity entity = *scene.CreateEntity(TestGuid(CUBE));
    entity.Add<SDEngine::Scene::EntityInfo>(SDEngine::Scene::EntityInfo{.name = "Spawned"});

    WarningCapture capture;
    const EditPlayEntity edit{
        .commands = {BatchItem{.type = "DestroyEntity", .body = {{"guid", TestGuid(CUBE).ToString()}}}}};
    SDEngine::EditorLink::ApplyPlayEntityEdit(scene, edit, PlayState::Playing);

    CHECK(scene.FindEntity(TestGuid(CUBE)).has_value());
    CHECK(capture.messages.size() == 1);
}
