#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/LoopbackServer.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Protocol/ProtocolWriter.h"
#include "Core/Reflection/SchemaWriter.h"

namespace
{
    using SDEngine::EditorLink::EditorSession;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FrameWriter;

    std::string HashWrittenIn(const std::string& json_text, std::string_view key)
    {
        return nlohmann::json::parse(json_text).at(std::string(key)).get<std::string>();
    }
}

TEST_CASE("the hashes in Hello equal the hashes written by --emit-protocol")
{
    const auto hello = SDEngine::EditorLink::BuildHello("test-session", 1234);
    CHECK_FALSE(hello.protocol_hash.empty());
    CHECK_FALSE(hello.schema_hash.empty());
    CHECK(hello.protocol_hash == HashWrittenIn(SDEngine::EditorLink::WriteProtocolJson(), "protocolHash"));
    CHECK(hello.schema_hash == HashWrittenIn(SDEngine::EditorLink::WriteEditorSchemaJson(), "schemaHash"));
    CHECK(hello.session == "test-session");
    CHECK(hello.pid == 1234);
    CHECK_FALSE(hello.build.empty());
}

TEST_CASE("a HelloReject makes the session request a non-zero exit and close the connection")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    CHECK_FALSE((*session)->GetExitRequest().has_value());

    server.Write(FrameWriter::Encode(
        R"({"kind":"evt","type":"HelloReject","body":{"code":"ProtocolMismatch","message":"Runtime version mismatch. Rebuild Runtime."}})"));

    bool forwarded = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!(*session)->GetExitRequest().has_value() && std::chrono::steady_clock::now() < deadline)
    {
        (*session)->ProcessReceived([&](const Envelope&) { forwarded = true; });
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    REQUIRE((*session)->GetExitRequest().has_value());
    CHECK(*(*session)->GetExitRequest() != 0);
    CHECK_FALSE((*session)->IsConnected());
    CHECK_FALSE(forwarded);
    CHECK(server.IsPeerClosed());
}

TEST_CASE("without a HelloReject the session requests no exit")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    server.Write(FrameWriter::Encode(R"({"kind":"evt","type":"HelloAck","body":{}})"));
    uint32_t handled = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (handled == 0 && std::chrono::steady_clock::now() < deadline)
    {
        handled = (*session)->ProcessReceived([](const Envelope&) {});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(handled == 1);
    CHECK_FALSE((*session)->GetExitRequest().has_value());
    CHECK((*session)->IsConnected());
}

// FR-EDT-13: 起動の順序（Hello → InitProgress → RuntimeReady）をエディタ側が順に読める。
TEST_CASE("the startup messages arrive at the editor in order: Hello, InitProgress, RuntimeReady")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    REQUIRE((*session)->SendHello(SDEngine::EditorLink::BuildHello("tok", 77)).has_value());
    REQUIRE((*session)->SendInitProgress({.stage = "Device", .percent = 30}).has_value());
    REQUIRE((*session)
                ->SendRuntimeReady({.adapter = "A", .dxr_tier = "1.1", .debug_layer = true, .agility_sdk = "1.2"})
                .has_value());

    std::vector<nlohmann::json> bodies;
    std::vector<std::string> types;
    for (int32_t index = 0; index < 3; ++index)
    {
        const auto frame = server.ReadFrame();
        REQUIRE(frame.has_value());
        const auto envelope = Envelope::Parse(*frame);
        REQUIRE(envelope.has_value());
        types.push_back(envelope->type);
        bodies.push_back(envelope->body);
    }
    CHECK(types == std::vector<std::string>{"Hello", "InitProgress", "RuntimeReady"});
    CHECK(bodies[0]["session"] == "tok");
    CHECK(bodies[0]["pid"] == 77);
    CHECK(bodies[1]["stage"] == "Device");
    CHECK(bodies[1]["percent"] == 30);
    CHECK(bodies[2]["adapter"] == "A");
    CHECK(bodies[2]["debugLayer"] == true);
}

TEST_CASE("a HelloReject does not request an exit when the session waits for the developer (--no-exit-on-disconnect)")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    (*session)->SetExitOnReject(false);

    server.Write(FrameWriter::Encode(
        R"({"kind":"evt","type":"HelloReject","body":{"code":"SchemaMismatch","message":"Runtime version mismatch. Rebuild Runtime."}})"));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((*session)->IsConnected() && std::chrono::steady_clock::now() < deadline)
    {
        (*session)->ProcessReceived([](const Envelope&) {});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_FALSE((*session)->IsConnected());
    CHECK_FALSE((*session)->GetExitRequest().has_value());
}

TEST_CASE("ConnectWithRetry connects once the editor starts listening, and gives up after the time")
{
    SDEngine::Tests::LoopbackServer server;
    const auto port = server.GetPort();
    // 待ち受けている相手には、すぐつながる。
    auto connected = EditorSession::ConnectWithRetry({"127.0.0.1", port}, std::chrono::seconds(2));
    CHECK(connected.has_value());
    connected = {};

    // 待ち受けていない（閉じたポート）相手には、時間を使い切ってから失敗する。
    uint16_t closed_port = 0;
    {
        SDEngine::Tests::LoopbackServer temporary;
        closed_port = temporary.GetPort();
    }
    const auto start = std::chrono::steady_clock::now();
    const auto failed = EditorSession::ConnectWithRetry({"127.0.0.1", closed_port}, std::chrono::milliseconds(300),
                                                        std::chrono::milliseconds(50));
    CHECK_FALSE(failed.has_value());
    CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(200));
}
