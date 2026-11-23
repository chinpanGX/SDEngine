#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Common/LoopbackServer.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "EditorLink/Protocol/Messages.h"

namespace
{
    using SDEngine::EditorLink::EditorSession;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FrameWriter;

    // フレームの先頭を、届くまで繰り返す代わりに、待ちながら呼ぶ。
    std::vector<Envelope> PumpUntil(EditorSession& session, uint32_t count)
    {
        std::vector<Envelope> received;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (received.size() < count && session.IsConnected() && std::chrono::steady_clock::now() < deadline)
        {
            session.ProcessReceived([&](const Envelope& envelope) { received.push_back(envelope); });
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return received;
    }
}

TEST_CASE("ParseEndpoint reads host and port")
{
    const auto endpoint = SDEngine::EditorLink::ParseEndpoint("127.0.0.1:5123");
    REQUIRE(endpoint.has_value());
    CHECK(endpoint->host == "127.0.0.1");
    CHECK(endpoint->port == 5123);

    CHECK_FALSE(SDEngine::EditorLink::ParseEndpoint("127.0.0.1").has_value());
    CHECK_FALSE(SDEngine::EditorLink::ParseEndpoint("127.0.0.1:").has_value());
    CHECK_FALSE(SDEngine::EditorLink::ParseEndpoint(":80").has_value());
    CHECK_FALSE(SDEngine::EditorLink::ParseEndpoint("127.0.0.1:70000").has_value());
    CHECK_FALSE(SDEngine::EditorLink::ParseEndpoint("127.0.0.1:12ab").has_value());
}

TEST_CASE("EditorSession sends an envelope and hands the received ones to the handler in order")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    CHECK((*session)->IsConnected());

    REQUIRE((*session)->Send(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::Hello{})).has_value());
    const auto sent = server.ReadFrame();
    REQUIRE(sent.has_value());
    CHECK(Envelope::Parse(*sent)->type == "Hello");

    server.Write(FrameWriter::Encode(R"({"kind":"evt","type":"HelloAck","body":{}})"));
    server.Write(FrameWriter::Encode(R"({"kind":"cmd","type":"Shutdown","body":{"reason":"test"}})"));
    const auto received = PumpUntil(**session, 2);
    REQUIRE(received.size() == 2);
    CHECK(received[0].type == "HelloAck");
    CHECK(received[1].type == "Shutdown");
}

TEST_CASE("a message that is not valid JSON closes the connection without throwing")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    server.Write(FrameWriter::Encode("{ this is not json"));
    server.Write(FrameWriter::Encode(R"({"kind":"evt","type":"Bye","body":{}})"));
    const auto received = PumpUntil(**session, 1);
    CHECK(received.empty());
    CHECK_FALSE((*session)->IsConnected());
    CHECK(server.IsPeerClosed());
}

// ハングの検知（FR-EDT-15。21_通信と同期 3.4 節）: ネットワーク側のスレッドが、メインループの frameIndex を載せた
// Heartbeat を一定間隔で送る。 メインスレッドがフレームを進めなくても（ProcessCommands
// を呼ばなくても）、心拍は止まらない。
TEST_CASE("EditorSession sends Heartbeat with the main loop frame index even when the main loop does not run")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    (*session)->SetHeartbeatFrameIndex(41);
    (*session)->StartHeartbeat(std::chrono::milliseconds(20));
    const auto first = server.ReadFrame();
    REQUIRE(first.has_value());
    const auto first_envelope = Envelope::Parse(*first);
    REQUIRE(first_envelope.has_value());
    CHECK(first_envelope->type == "Heartbeat");
    const auto first_body = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::Heartbeat>(*first_envelope);
    REQUIRE(first_body.has_value());
    CHECK(first_body->frame_index == 41);
    CHECK(first_body->busy == 0);

    (*session)->SetHeartbeatFrameIndex(42);
    (*session)->SetHeartbeatBusy(30000);
    // frameIndex が 42 になった心拍が来るまで読む（先に積まれた 41 の心拍は読み捨てる）。
    int32_t last_n = first_body->n;
    bool saw_new_frame = false;
    for (int i = 0; i < 50 && !saw_new_frame; ++i)
    {
        const auto frame = server.ReadFrame();
        REQUIRE(frame.has_value());
        const auto envelope = Envelope::Parse(*frame);
        REQUIRE(envelope.has_value());
        const auto body = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::Heartbeat>(*envelope);
        REQUIRE(body.has_value());
        CHECK(body->n > last_n);
        last_n = body->n;
        if (body->frame_index == 42)
        {
            CHECK(body->busy == 30000);
            saw_new_frame = true;
        }
    }
    CHECK(saw_new_frame);
}
