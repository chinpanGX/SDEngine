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
