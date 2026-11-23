#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/LoopbackServer.h"
#include "Core/Log.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/LogForwarder.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace
{
    using SDEngine::EditorLink::EditorSession;
    using SDEngine::EditorLink::FrameWriter;
    using SDEngine::EditorLink::LogForwarder;

    SDEngine::LogEntry Entry(std::string message)
    {
        SDEngine::LogEntry entry;
        entry.message = std::move(message);
        return entry;
    }

    // HelloAck を届けて、LogForwarder をつないだ状態にする。
    void DeliverHelloAck(SDEngine::Tests::LoopbackServer& server, EditorSession& session)
    {
        server.Write(FrameWriter::Encode(R"({"kind":"evt","type":"HelloAck","body":{}})"));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        bool received = false;
        while (!received && std::chrono::steady_clock::now() < deadline)
        {
            session.ProcessReceived([&](const SDEngine::EditorLink::Envelope&) { received = true; });
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(received);
    }

    // ログの束（LogBatch）のうち、最初のフレームを読む。ほかの種類のフレームは読み飛ばす。
    nlohmann::json ReadLogBatch(SDEngine::Tests::LoopbackServer& server)
    {
        for (int i = 0; i < 20; ++i)
        {
            const auto frame = server.ReadFrame();
            REQUIRE(frame.has_value());
            auto json = nlohmann::json::parse(*frame);
            if (json.at("type") == "LogBatch")
            {
                return json;
            }
        }
        FAIL("LogBatch が届かない");
        return {};
    }
}

TEST_CASE("batches are sent at most every 100 ms")
{
    LogForwarder forwarder;
    forwarder.MarkConnected();
    const auto t0 = std::chrono::steady_clock::time_point{};
    forwarder.Push(Entry("a"));
    CHECK(forwarder.TakeBatch(t0).entries.size() == 1);
    forwarder.Push(Entry("b"));
    CHECK(forwarder.TakeBatch(t0 + std::chrono::milliseconds(50)).entries.empty());
    CHECK(forwarder.TakeBatch(t0 + std::chrono::milliseconds(100)).entries.size() == 1);
}

TEST_CASE("overflow keeps the newest 256 and reports the dropped count")
{
    LogForwarder forwarder;
    forwarder.MarkConnected();
    for (uint32_t i = 0; i < 300; ++i)
    {
        forwarder.Push(Entry(std::to_string(i)));
    }
    const auto batch = forwarder.TakeBatch({});
    REQUIRE(batch.entries.size() == 256);
    // 0 から 43 の 44 件が捨てられた。
    CHECK(batch.entries.front().message == "44");
    CHECK(batch.entries.back().message == "299");
    CHECK(batch.dropped_count == 44);
    // 渡したあとは空になり、省略の数も戻る。
    const auto next = forwarder.TakeBatch(std::chrono::steady_clock::time_point{} + std::chrono::seconds(1));
    CHECK(next.entries.empty());
    CHECK(next.dropped_count == 0);
}

TEST_CASE("entries written before HelloAck are held and sent after it")
{
    LogForwarder forwarder;
    forwarder.Push(Entry("boot"));
    CHECK(forwarder.TakeBatch({}).entries.empty());
    forwarder.MarkConnected();
    const auto batch = forwarder.TakeBatch({});
    REQUIRE(batch.entries.size() == 1);
    CHECK(batch.entries.front().message == "boot");
}

TEST_CASE("entries held before HelloAck keep the same 256 limit")
{
    LogForwarder forwarder;
    for (uint32_t i = 0; i < 260; ++i)
    {
        forwarder.Push(Entry(std::to_string(i)));
    }
    forwarder.MarkConnected();
    const auto batch = forwarder.TakeBatch({});
    CHECK(batch.entries.size() == 256);
    CHECK(batch.dropped_count == 4);
}

TEST_CASE("shader errors keep the Shader category and the asset path")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    DeliverHelloAck(server, **session);

    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary =
        compiler.CompileSource("float4 VSMain() : SV_Position { return oops; }", "VSMain",
                               SDEngine::RenderHardwareInterface::ShaderStage::Vertex, "Shaders/Lit.hlsl");
    REQUIRE_FALSE(binary.has_value());

    // 最初の PumpLogs で、HelloAck の前にためた分も含めて送る。
    CHECK((*session)->PumpLogs(std::chrono::steady_clock::time_point{}) >= 1);
    const auto json = ReadLogBatch(server);
    bool found = false;
    for (const auto& entry : json.at("body").at("entries"))
    {
        if (entry.at("category") == "Shader")
        {
            found = true;
            CHECK(entry.at("level") == "Error");
            const std::string asset = entry.at("asset");
            CHECK(asset.ends_with("Lit.hlsl"));
        }
    }
    CHECK(found);
}

TEST_CASE("PumpLogs sends dropped entries as one summary entry before the kept ones")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    DeliverHelloAck(server, **session);

    for (uint32_t i = 0; i < 300; ++i)
    {
        SDEngine::LogInfo("Test", "overflow-" + std::to_string(i));
    }
    // ほかのスレッドのログが混ざるので、件数は下限だけ確かめる。
    CHECK((*session)->PumpLogs(std::chrono::steady_clock::time_point{}) >= 257);
    const auto json = ReadLogBatch(server);
    const auto& entries = json.at("body").at("entries");
    REQUIRE(entries.size() >= 257);
    CHECK(entries.at(0).at("category") == "Log");
    CHECK(entries.at(0).at("level") == "Warning");
    const std::string summary = entries.at(0).at("message");
    CHECK(summary.ends_with(" 件省略"));
    CHECK(entries.back().at("message") == "overflow-299");
}

TEST_CASE("PumpLogs sends nothing before HelloAck")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    SDEngine::LogInfo("Test", "before ack");
    CHECK((*session)->PumpLogs(std::chrono::steady_clock::time_point{}) == 0);
}
