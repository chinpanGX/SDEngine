#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

using SDEngine::EditorLink::Envelope;
using SDEngine::EditorLink::EnvelopeError;
using SDEngine::EditorLink::MessageKind;

TEST_CASE("Envelope parses the four kinds and the optional fields")
{
    const auto command = Envelope::Parse(R"({"kind":"cmd","type":"X","epoch":3,"seq":17,"body":{"a":1}})");
    REQUIRE(command.has_value());
    CHECK(command->kind == MessageKind::Command);
    CHECK(command->type == "X");
    CHECK(command->epoch == 3);
    CHECK(command->seq == 17);
    CHECK_FALSE(command->corr.has_value());
    CHECK(command->body["a"] == 1);

    const auto response =
        Envelope::Parse(R"({"kind":"rsp","type":"X","corr":9,"ok":false,"error":{"code":"E"},"body":{}})");
    REQUIRE(response.has_value());
    CHECK(response->kind == MessageKind::Response);
    CHECK(response->corr == 9);
    CHECK(response->ok == false);
    REQUIRE(response->error.has_value());
    CHECK((*response->error)["code"] == "E");

    CHECK(Envelope::Parse(R"({"kind":"qry","type":"X","corr":1,"body":{}})")->kind == MessageKind::Query);
    CHECK(Envelope::Parse(R"({"kind":"evt","type":"X","body":{}})")->kind == MessageKind::Event);
}

TEST_CASE("Envelope ignores unknown fields")
{
    const auto envelope = Envelope::Parse(R"({"kind":"evt","type":"X","body":{},"future":[1,2,3]})");
    REQUIRE(envelope.has_value());
    CHECK(nlohmann::json::parse(envelope->ToJson()).contains("future") == false);
}

TEST_CASE("Envelope rejects a broken or incomplete message")
{
    CHECK(Envelope::Parse("{").error() == EnvelopeError::InvalidJson);
    CHECK(Envelope::Parse("[1]").error() == EnvelopeError::NotAnObject);
    CHECK(Envelope::Parse(R"({"type":"X","body":{}})").error() == EnvelopeError::MissingField);
    CHECK(Envelope::Parse(R"({"kind":"evt","body":{}})").error() == EnvelopeError::MissingField);
    CHECK(Envelope::Parse(R"({"kind":"evt","type":"X"})").error() == EnvelopeError::MissingField);
    CHECK(Envelope::Parse(R"({"kind":"zzz","type":"X","body":{}})").error() == EnvelopeError::UnknownKind);
    CHECK(Envelope::Parse(R"({"kind":"evt","type":5,"body":{}})").error() == EnvelopeError::BadFieldType);
    CHECK(Envelope::Parse(R"({"kind":"evt","type":"X","body":[]})").error() == EnvelopeError::BadFieldType);
    CHECK(Envelope::Parse(R"({"kind":"cmd","type":"X","seq":"1","body":{}})").error() ==
          EnvelopeError::BadFieldType);
    CHECK(Envelope::Parse(R"({"kind":"rsp","type":"X","ok":1,"body":{}})").error() == EnvelopeError::BadFieldType);
}

TEST_CASE("ToJson writes only the fields that are set")
{
    Envelope envelope;
    envelope.kind = MessageKind::Query;
    envelope.type = "PickAt";
    envelope.corr = 4;
    const auto json = nlohmann::json::parse(envelope.ToJson());
    CHECK(json == nlohmann::json::parse(R"({"kind":"qry","type":"PickAt","corr":4,"body":{}})"));
}

TEST_CASE("a message struct is written to and read from an envelope through its registered fields")
{
    SDEngine::EditorLink::Hello hello;
    hello.protocol_hash = "0123456789abcdef";
    hello.schema_hash = "fedcba9876543210";
    hello.build = "abc";
    hello.pid = 77;
    hello.session = "s";

    const Envelope envelope = SDEngine::EditorLink::MakeEnvelope(hello);
    CHECK(envelope.kind == MessageKind::Event);
    CHECK(envelope.type == "Hello");
    CHECK(envelope.body["protocolHash"] == "0123456789abcdef");
    CHECK(envelope.body["phase"] == "initializing");

    const auto read = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::Hello>(envelope);
    REQUIRE(read.has_value());
    CHECK(read->pid == 77);
    CHECK(read->schema_hash == "fedcba9876543210");

    CHECK(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::Shutdown{}).kind == MessageKind::Command);
}

TEST_CASE("reading a message tolerates unknown and missing fields, but not a wrong type or a bad value")
{
    using SDEngine::EditorLink::Heartbeat;
    Envelope envelope;
    envelope.type = "Heartbeat";
    envelope.body = nlohmann::json::parse(R"({"n":5,"unknownField":true})");
    const auto read = SDEngine::EditorLink::ReadMessage<Heartbeat>(envelope);
    REQUIRE(read.has_value());
    CHECK(read->n == 5);
    CHECK(read->queue_depth == 0);

    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::Hello>(envelope).error() ==
          EnvelopeError::WrongType);

    envelope.body = nlohmann::json::parse(R"({"n":"five"})");
    CHECK(SDEngine::EditorLink::ReadMessage<Heartbeat>(envelope).error() == EnvelopeError::BadBody);
}
