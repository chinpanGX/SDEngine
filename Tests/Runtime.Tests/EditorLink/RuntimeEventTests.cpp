#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/LoopbackServer.h"
#include "Common/ProtocolSamples.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/Scene.h"
#include "Scene/SceneError.h"

namespace
{
    using SDEngine::EditorLink::EditorSession;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FrameWriter;

    const char* const ROOT = "000000000000000000000000000000a1";
    const char* const CHILD = "000000000000000000000000000000b2";

    std::string SampleText(std::string_view name)
    {
        for (const auto& sample : SDEngine::Tests::LoadSharedProtocolSamples())
        {
            if (sample.name == name)
            {
                return sample.json;
            }
        }
        FAIL("見本が無い: " << name);
        return {};
    }

    // サーバーが受けた次のフレームが、見本と同じ JSON か。
    void CheckNextFrameIsSample(SDEngine::Tests::LoopbackServer& server, std::string_view name)
    {
        CAPTURE(name);
        const auto frame = server.ReadFrame();
        REQUIRE(frame.has_value());
        CHECK(nlohmann::json::parse(*frame) == nlohmann::json::parse(SampleText(name)));
    }

    SDEngine::EditorLink::GizmoEntityState GizmoState(float x)
    {
        SDEngine::EditorLink::GizmoEntityState state;
        state.guid = CHILD;
        state.local_position = SDEngine::Vector3{x, 2.0f, 3.0f};
        return state;
    }

    // 4 つの値を互いに違う数にする（フィールドの取り違えを見つけるため）。
    SDEngine::EditorLink::GizmoRectState GizmoRect(float anchored_x, float size_x)
    {
        SDEngine::EditorLink::GizmoRectState state;
        state.guid = CHILD;
        state.anchor_min = SDEngine::Vector2{0.25f, 0.5f};
        state.anchor_max = SDEngine::Vector2{0.75f, 1.0f};
        state.anchored_position = SDEngine::Vector2{anchored_x, -15.0f};
        state.size_delta = SDEngine::Vector2{size_x, 100.0f};
        return state;
    }
}

// C++ の送信
TEST_CASE("runtime events are written to the shared sample JSON")
{
    using namespace SDEngine::EditorLink;
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    LogBatch log;
    log.entries.push_back(
        LogEntryMessage{"Warning", 1763900000000, "Shader", "コンパイルに失敗した", "Shaders/Lit.hlsl", 12, ROOT});
    log.entries.push_back(LogEntryMessage{"Info", 1763900000123, "Core", "起動した", "", 0, ""});
    REQUIRE((*session)->SendLogBatch(log).has_value());
    CheckNextFrameIsSample(server, "LogBatch");

    Stats stats;
    stats.fps = 60.0f;
    stats.cpu_ms = 2.5f;
    stats.gpu_ms = -1.0f;
    stats.debug_layer_enabled = true;
    stats.debug_layer_error_count = 2;
    stats.debug_layer_warning_count = 1;
    REQUIRE((*session)->SendStats(stats).has_value());
    CheckNextFrameIsSample(server, "Stats");

    REQUIRE((*session)->SendAssetReloaded({.guid = "0123456789abcdef0123456789abcdef", .kind = "Texture"}).has_value());
    CheckNextFrameIsSample(server, "AssetReloaded");

    GizmoBegin begin;
    begin.session = 3;
    begin.tool = GizmoTool::Move;
    begin.space = GizmoSpace::Local;
    begin.entities = {GizmoState(1.0f)};
    begin.rects = {GizmoRect(10.0f, 200.0f)};
    REQUIRE((*session)->SendGizmoBegin(begin).has_value());
    CheckNextFrameIsSample(server, "GizmoBegin");

    GizmoUpdate update;
    update.session = 3;
    update.entities = {GizmoState(2.0f)};
    update.rects = {GizmoRect(20.0f, 220.0f)};
    REQUIRE((*session)->SendGizmoUpdate(update).has_value());
    CheckNextFrameIsSample(server, "GizmoUpdate");

    GizmoEnd end;
    end.session = 3;
    end.entities = {GizmoState(3.0f)};
    end.rects = {GizmoRect(30.0f, 240.0f)};
    REQUIRE((*session)->SendGizmoEnd(end).has_value());
    CheckNextFrameIsSample(server, "GizmoEnd");

    GizmoCancel cancel;
    cancel.session = 3;
    REQUIRE((*session)->SendGizmoCancel(cancel).has_value());
    CheckNextFrameIsSample(server, "GizmoCancel");

    PickAtResult pick;
    pick.hit = true;
    pick.guid = CHILD;
    pick.position = SDEngine::Vector3{1.0f, 2.0f, 3.0f};
    pick.normal = SDEngine::Vector3{0.0f, 1.0f, 0.0f};
    REQUIRE((*session)->SendPickResult(77, pick).has_value());
    CheckNextFrameIsSample(server, "PickAtResult");
}

TEST_CASE("the sample of each new message round trips through its C++ struct")
{
    using namespace SDEngine::EditorLink;
    const auto check = [&]<typename T>(std::string_view name) {
        CAPTURE(name);
        const auto envelope = Envelope::Parse(SampleText(name));
        REQUIRE(envelope.has_value());
        const auto message = ReadMessage<T>(*envelope);
        REQUIRE(message.has_value());
        const Envelope written = MakeEnvelope(*message);
        CHECK(written.kind == envelope->kind);
        CHECK(written.type == envelope->type);
        CHECK(written.body == envelope->body);
    };
    check.operator()<CreateEntity>("CreateEntity_root");
    check.operator()<CreateEntity>("CreateEntity_child");
    check.operator()<SetFields>("SetFields_transform_localPosition");
    check.operator()<DestroyEntity>("DestroyEntity_root");
    check.operator()<Reparent>("Reparent");
    check.operator()<AddComponent>("AddComponent");
    check.operator()<RemoveComponent>("RemoveComponent");
    check.operator()<Batch>("Batch");
    check.operator()<SetSelection>("SetSelection");
    check.operator()<LogBatch>("LogBatch");
    check.operator()<Stats>("Stats");
    check.operator()<AssetReloaded>("AssetReloaded");
    check.operator()<GizmoBegin>("GizmoBegin");
    check.operator()<GizmoUpdate>("GizmoUpdate");
    check.operator()<GizmoEnd>("GizmoEnd");
    check.operator()<GizmoCancel>("GizmoCancel");
    check.operator()<PickAt>("PickAt");
    check.operator()<PickAtResult>("PickAtResult");
    check.operator()<DumpWorld>("DumpWorld");
    check.operator()<DumpWorldResult>("DumpWorldResult");
}

TEST_CASE("EditorSession applies the received document commands at the start of the frame and answers DumpWorld")
{
    using namespace SDEngine::EditorLink;
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    for (const char* name : {"CreateEntity_root", "CreateEntity_child", "SetFields_transform_localPosition",
                             "CreateEntity_root", "SetSelection", "DumpWorld"})
    {
        server.Write(FrameWriter::Encode(SampleText(name)));
    }

    SDEngine::Scene::Scene scene;
    CommandSummary total;
    std::vector<std::string> other;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (total.received < 6 && std::chrono::steady_clock::now() < deadline)
    {
        const CommandSummary summary =
            (*session)->ProcessCommands(scene, [&](const Envelope& envelope) { other.push_back(envelope.type); });
        total.received += summary.received;
        total.applied += summary.applied;
        total.rejected.insert(total.rejected.end(), summary.rejected.begin(), summary.rejected.end());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(total.received == 6);
    CHECK(total.applied == 3);
    REQUIRE(total.rejected.size() == 1);
    CHECK(total.rejected[0] == SDEngine::Scene::SceneError::DuplicateGuid);
    // 制御のコマンドは、ドキュメントの命令として扱わず、渡された受け手へ回る。
    CHECK(other == std::vector<std::string>{"SetSelection"});
    CHECK(scene.GetEntityCount() == 2);

    const auto frame = server.ReadFrame();
    REQUIRE(frame.has_value());
    const auto response = Envelope::Parse(*frame);
    REQUIRE(response.has_value());
    CHECK(response->kind == MessageKind::Response);
    CHECK(response->type == "DumpWorldResult");
    CHECK(response->corr == 5);
    CHECK(response->ok == true);
    const auto result = ReadMessage<DumpWorldResult>(*response);
    REQUIRE(result.has_value());
    CHECK(result->found);
    CHECK(result->entity_count == 2);
    CHECK(result->components["Transform"]["localPosition"] == nlohmann::json::array({1.0, 2.0, 3.0}));
    CHECK(result->components["EntityInfo"]["name"] == "Child");
    // 型情報の対象外のコンポーネント（EntityGuid、Parent、Children）は書かない。
    CHECK_FALSE(result->components.contains("Parent"));
    CHECK_FALSE(result->components.contains("EntityGuid"));
}

TEST_CASE("DumpWorld with an empty GUID returns the entity count, and an unknown GUID is not found")
{
    using namespace SDEngine::EditorLink;
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    SDEngine::Scene::Scene scene;
    REQUIRE(scene.CreateEntity(*SDEngine::Guid::Parse(ROOT)).has_value());
    server.Write(FrameWriter::Encode(R"({"kind":"qry","type":"DumpWorld","corr":1,"body":{"guid":""}})"));
    server.Write(FrameWriter::Encode(R"({"kind":"qry","type":"DumpWorld","corr":2,"body":{"guid":")" +
                                     std::string(CHILD) + R"("}})"));
    uint32_t received = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (received < 2 && std::chrono::steady_clock::now() < deadline)
    {
        received += (*session)->ProcessCommands(scene).received;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(received == 2);

    const auto first = ReadMessage<DumpWorldResult>(*Envelope::Parse(*server.ReadFrame()));
    REQUIRE(first.has_value());
    CHECK(first->found);
    CHECK(first->entity_count == 1);
    const auto second = ReadMessage<DumpWorldResult>(*Envelope::Parse(*server.ReadFrame()));
    REQUIRE(second.has_value());
    CHECK_FALSE(second->found);
}
