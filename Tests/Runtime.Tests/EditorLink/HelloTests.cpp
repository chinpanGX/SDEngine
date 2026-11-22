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
    CHECK(hello.schema_hash == HashWrittenIn(SDEngine::WriteSchemaJson(), "schemaHash"));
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
