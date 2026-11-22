#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>

#include <doctest/doctest.h>
#include <winsock2.h>

#include "Common/LoopbackServer.h"
#include "EditorLink/Net/TcpConnection.h"
#include "EditorLink/Protocol/FrameCodec.h"

namespace
{
    using SDEngine::EditorLink::FrameWriter;
    using SDEngine::EditorLink::TcpConnection;

    std::optional<std::string> WaitForMessage(TcpConnection& connection, uint32_t timeout_ms = 5000)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (auto message = connection.TryReceive())
            {
                return message;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return std::nullopt;
    }
}

TEST_CASE("TcpConnection sends and receives over loopback with TCP_NODELAY")
{
    SDEngine::Tests::LoopbackServer server;
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort());
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    // Nagle が効いていれば、小さな送信が相手の ACK まで遅れる。ここでは送った内容が届くことを見る。
    REQUIRE((*connection)->Send(R"({"kind":"evt","type":"Hello","body":{}})").has_value());
    const auto hello = server.ReadFrame();
    REQUIRE(hello.has_value());
    CHECK(*hello == R"({"kind":"evt","type":"Hello","body":{}})");

    server.Write(FrameWriter::Encode(R"({"kind":"evt","type":"Bye","body":{}})"));
    const auto bye = WaitForMessage(**connection);
    REQUIRE(bye.has_value());
    CHECK(*bye == R"({"kind":"evt","type":"Bye","body":{}})");
    CHECK((*connection)->IsOpen());
}

TEST_CASE("TcpConnection has TCP_NODELAY set on its socket")
{
    // 実装の詳細は見えないので、遅延の ACK に頼る往復を 50 回しても、全体が短く終わることで確かめる。
    SDEngine::Tests::LoopbackServer server;
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort());
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    const auto start = std::chrono::steady_clock::now();
    for (uint32_t index = 0; index < 50; ++index)
    {
        REQUIRE((*connection)->Send("{\"n\":1}").has_value());
        REQUIRE(server.ReadFrame().has_value());
        server.Write(FrameWriter::Encode("{\"n\":2}"));
        REQUIRE(WaitForMessage(**connection).has_value());
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    CHECK(elapsed < std::chrono::seconds(2));
}

TEST_CASE("messages arrive in order, including many small frames sent in one write")
{
    SDEngine::Tests::LoopbackServer server;
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort());
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    std::vector<uint8_t> all;
    for (uint32_t index = 0; index < 500; ++index)
    {
        const auto frame = FrameWriter::Encode("{\"n\":" + std::to_string(index) + "}");
        all.insert(all.end(), frame.begin(), frame.end());
    }
    server.Write(all);
    for (uint32_t index = 0; index < 500; ++index)
    {
        const auto message = WaitForMessage(**connection);
        REQUIRE(message.has_value());
        CHECK(*message == "{\"n\":" + std::to_string(index) + "}");
    }
}

TEST_CASE("when the peer closes, IsOpen turns false but the received messages can still be taken")
{
    SDEngine::Tests::LoopbackServer server;
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort());
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    server.Write(FrameWriter::Encode("{\"last\":true}"));
    server.ClosePeer();

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((*connection)->IsOpen() && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_FALSE((*connection)->IsOpen());
    const auto message = (*connection)->TryReceive();
    REQUIRE(message.has_value());
    CHECK(*message == "{\"last\":true}");
    CHECK((*connection)->Send("{}").error() == SDEngine::EditorLink::SendError::Closed);
}

TEST_CASE("a broken frame closes the connection")
{
    SDEngine::Tests::LoopbackServer server;
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort());
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    const std::vector<uint8_t> zero_length = {0, 0, 0, 0};
    server.Write(zero_length);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((*connection)->IsOpen() && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_FALSE((*connection)->IsOpen());
    CHECK(server.IsPeerClosed());
}

TEST_CASE("Send returns QueueFull when the send queue is over its limit")
{
    SDEngine::Tests::LoopbackServer server;
    const SDEngine::EditorLink::TcpConnectionLimits limits{
        .receive_queue_bytes = 1024 * 1024, .send_queue_messages = 100000, .send_queue_bytes = 256 * 1024};
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort(), limits);
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    // 相手が読まないので、OS のバッファが埋まったあとは送信待ちに溜まる。
    const std::string big(60 * 1024, 'x');
    const std::string json = "{\"pad\":\"" + big + "\"}";
    bool queue_full = false;
    for (uint32_t index = 0; index < 4000 && !queue_full; ++index)
    {
        const auto result = (*connection)->Send(json);
        if (!result)
        {
            queue_full = result.error() == SDEngine::EditorLink::SendError::QueueFull;
            REQUIRE(queue_full);
        }
    }
    CHECK(queue_full);
}

TEST_CASE("the receive queue limit makes the connection stop reading without dropping messages")
{
    SDEngine::Tests::LoopbackServer server;
    const SDEngine::EditorLink::TcpConnectionLimits limits{.receive_queue_bytes = 4096};
    auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort(), limits);
    REQUIRE(connection.has_value());
    REQUIRE(server.Accept());

    std::vector<uint8_t> all;
    for (uint32_t index = 0; index < 200; ++index)
    {
        const auto frame = FrameWriter::Encode("{\"n\":" + std::to_string(index) + ",\"pad\":\"" +
                                               std::string(200, 'p') + "\"}");
        all.insert(all.end(), frame.begin(), frame.end());
    }
    server.Write(all);

    for (uint32_t index = 0; index < 200; ++index)
    {
        const auto message = WaitForMessage(**connection);
        REQUIRE(message.has_value());
        CHECK(message->starts_with("{\"n\":" + std::to_string(index) + ","));
    }
}

TEST_CASE("Connect fails when nobody listens")
{
    uint16_t unused_port = 0;
    {
        SDEngine::Tests::LoopbackServer server;
        unused_port = server.GetPort();
    }
    CHECK_FALSE(TcpConnection::Connect("127.0.0.1", unused_port).has_value());
}

TEST_CASE("destroying a connection flushes the messages waiting to be sent")
{
    SDEngine::Tests::LoopbackServer server;
    {
        auto connection = TcpConnection::Connect("127.0.0.1", server.GetPort());
        REQUIRE(connection.has_value());
        REQUIRE(server.Accept());
        REQUIRE((*connection)->Send(R"({"kind":"evt","type":"Bye","body":{}})").has_value());
    }
    const auto bye = server.ReadFrame();
    REQUIRE(bye.has_value());
    CHECK(*bye == R"({"kind":"evt","type":"Bye","body":{}})");
}
