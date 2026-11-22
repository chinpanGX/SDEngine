#include <cstdint>
#include <ostream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Hash64.h"
#include "Core/Reflection/Reflect.h"
#include "EditorLink/Protocol/MessageRegistry.h"
#include "EditorLink/Protocol/ProtocolWriter.h"

// テストの exe の中だけで登録するメッセージ。Runtime.exe の protocol.json には入らない。
enum class TestPingMode : int32_t
{
    Quiet,
    Loud,
};

SDENGINE_ENUM(TestPingMode, Quiet, Loud)

struct TestPing
{
    int32_t sequence = 7;
    std::string note = "hello";
    TestPingMode mode = TestPingMode::Loud;
};

SDENGINE_MESSAGE(TestPing, ::SDEngine::EditorLink::MessageKind::Event, SDENGINE_FIELD(sequence, .min = 0.0f),
                 SDENGINE_FIELD(note), SDENGINE_FIELD(mode))

TEST_CASE("a registered message is listed with its kind, fields and the enums it uses")
{
    const auto protocol = nlohmann::json::parse(SDEngine::EditorLink::WriteProtocolJson());
    const nlohmann::json* ping = nullptr;
    for (const nlohmann::json& message : protocol["messages"])
    {
        if (message["type"] == "TestPing")
        {
            ping = &message;
        }
    }
    REQUIRE(ping != nullptr);
    CHECK((*ping)["kind"] == "evt");
    REQUIRE((*ping)["fields"].size() == 3);
    CHECK((*ping)["fields"][0]["name"] == "sequence");
    CHECK((*ping)["fields"][0]["ftype"] == "int");
    CHECK((*ping)["fields"][0]["default"] == 7);
    CHECK((*ping)["fields"][1]["default"] == "hello");
    CHECK((*ping)["fields"][2]["enum"] == "TestPingMode");

    bool found_enum = false;
    for (const nlohmann::json& info : protocol["enums"])
    {
        found_enum = found_enum || info["name"] == "TestPingMode";
    }
    CHECK(found_enum);
}

TEST_CASE("protocolHash is the Hash64 of the protocol without the hash field, and comes first")
{
    const std::string text = SDEngine::EditorLink::WriteProtocolJson();
    CHECK(text == SDEngine::EditorLink::WriteProtocolJson());
    CHECK(text.starts_with("{\n  \"protocolHash\": \""));

    auto protocol = nlohmann::json::parse(text);
    const auto written = protocol["protocolHash"].get<std::string>();
    protocol.erase("protocolHash");
    const std::string compact = protocol.dump();
    CHECK(written == SDEngine::FormatHash(SDEngine::Hash64(SDEngine::Tests::AsBytes(compact))));
}

TEST_CASE("messages are looked up by name, and listed in name order")
{
    const auto found = SDEngine::EditorLink::MessageRegistry::Get().Find("TestPing");
    REQUIRE(found.has_value());
    CHECK(found->get().kind == SDEngine::EditorLink::MessageKind::Event);
    CHECK_FALSE(SDEngine::EditorLink::MessageRegistry::Get().Find("NoSuchMessage").has_value());

    const auto messages = SDEngine::EditorLink::MessageRegistry::Get().GetMessages();
    for (uint32_t index = 1; index < static_cast<uint32_t>(messages.size()); ++index)
    {
        CHECK(messages[index - 1].type_name < messages[index].type_name);
    }
}

// 型情報を広げた分（FR-EDT-03。D-ENG-70）
TEST_CASE("protocol.json lists the structs that messages use, and the list element and json fields")
{
    const auto protocol = nlohmann::json::parse(SDEngine::EditorLink::WriteProtocolJson());
    const nlohmann::json* batch = nullptr;
    const nlohmann::json* set_fields = nullptr;
    for (const nlohmann::json& message : protocol["messages"])
    {
        if (message["type"] == "Batch")
        {
            batch = &message;
        }
        if (message["type"] == "SetFields")
        {
            set_fields = &message;
        }
    }
    REQUIRE(batch != nullptr);
    REQUIRE(set_fields != nullptr);
    CHECK((*batch)["fields"][0]["ftype"] == "list");
    CHECK((*batch)["fields"][0]["element"]["ftype"] == "struct");
    CHECK((*batch)["fields"][0]["element"]["struct"] == "BatchItem");
    CHECK((*set_fields)["fields"][2]["ftype"] == "json");

    const nlohmann::json* item = nullptr;
    for (const nlohmann::json& info : protocol["structs"])
    {
        if (info["name"] == "BatchItem")
        {
            item = &info;
        }
    }
    REQUIRE(item != nullptr);
    CHECK((*item)["fields"][0]["name"] == "type");
    CHECK((*item)["fields"][1]["ftype"] == "json");

    // 使われていない構造体は書かない（schema.json に入るのは、コンポーネントが使うものだけ）。
    CHECK(protocol["structs"].size() >= 3);
}
