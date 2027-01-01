#include <bit>
#include <cstdint>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/ProtocolSamples.h"
#include "Common/TestFiles.h"
#include "Core/Reflection/FieldJson.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace
{
    template <typename T> void CheckSampleRoundTripsThroughStruct(std::string_view name)
    {
        using namespace SDEngine::EditorLink;
        for (const auto& sample : SDEngine::Tests::LoadSharedProtocolSamples())
        {
            if (sample.name != name)
            {
                continue;
            }
            CAPTURE(sample.name);
            const auto envelope = Envelope::Parse(sample.json);
            REQUIRE(envelope.has_value());
            const auto message = ReadMessage<T>(*envelope);
            REQUIRE(message.has_value());
            const Envelope written = MakeEnvelope(*message);
            CHECK(written.kind == envelope->kind);
            CHECK(written.type == envelope->type);
            CHECK(written.body == envelope->body);
            return;
        }
        FAIL("見本が無い: " << name);
    }
}

// 共有のサンプルの往復
TEST_CASE("every sample message read from the shared test data is written back to the same JSON")
{
    for (const auto& sample : SDEngine::Tests::LoadSharedProtocolSamples())
    {
        CAPTURE(sample.name);
        auto envelope = SDEngine::EditorLink::Envelope::Parse(sample.json);
        REQUIRE(envelope.has_value());
        CHECK(nlohmann::json::parse(envelope->ToJson()) == nlohmann::json::parse(sample.json));
    }
}

TEST_CASE("the sample of each connection message round trips through its C++ struct")
{
    using namespace SDEngine::EditorLink;
    CheckSampleRoundTripsThroughStruct<Hello>("Hello");
    CheckSampleRoundTripsThroughStruct<HelloAck>("HelloAck");
    CheckSampleRoundTripsThroughStruct<HelloReject>("HelloReject");
    CheckSampleRoundTripsThroughStruct<InitProgress>("InitProgress");
    CheckSampleRoundTripsThroughStruct<RuntimeReady>("RuntimeReady");
    CheckSampleRoundTripsThroughStruct<Heartbeat>("Heartbeat");
    CheckSampleRoundTripsThroughStruct<Bye>("Bye");
    CheckSampleRoundTripsThroughStruct<Shutdown>("Shutdown");
    CheckSampleRoundTripsThroughStruct<SetTool>("SetTool");
    CheckSampleRoundTripsThroughStruct<SetPlayState>("SetPlayState");
    CheckSampleRoundTripsThroughStruct<SetPlayScene>("SetPlayScene");
    CheckSampleRoundTripsThroughStruct<SetTimeScale>("SetTimeScale");
    CheckSampleRoundTripsThroughStruct<PlayStateChanged>("PlayStateChanged");
    CheckSampleRoundTripsThroughStruct<CaptureFrame>("CaptureFrame");
    CheckSampleRoundTripsThroughStruct<CaptureFrameResult>("CaptureFrameResult");
    CheckSampleRoundTripsThroughStruct<CapturePix>("CapturePix");
    CheckSampleRoundTripsThroughStruct<PixStatus>("PixStatus");
    CheckSampleRoundTripsThroughStruct<PixCaptured>("PixCaptured");
    CheckSampleRoundTripsThroughStruct<GameViewState>("GameViewState");
    CheckSampleRoundTripsThroughStruct<UiDrivenRect>("UiDrivenRect");
    CheckSampleRoundTripsThroughStruct<PlayHierarchy>("PlayHierarchy");
    CheckSampleRoundTripsThroughStruct<PlayEntityValues>("PlayEntityValues");
    CheckSampleRoundTripsThroughStruct<EditPlayEntity>("EditPlayEntity");
}

TEST_CASE("the sample of each audio message round trips through its C++ struct")
{
    using namespace SDEngine::EditorLink;
    CheckSampleRoundTripsThroughStruct<SetAudioMute>("SetAudioMute");
    CheckSampleRoundTripsThroughStruct<QueryAudioClip>("QueryAudioClip");
    CheckSampleRoundTripsThroughStruct<QueryAudioClipResult>("QueryAudioClipResult");
    CheckSampleRoundTripsThroughStruct<PlayAudioPreview>("PlayAudioPreview");
    CheckSampleRoundTripsThroughStruct<StopAudioPreview>("StopAudioPreview");
    CheckSampleRoundTripsThroughStruct<ClearPlayerPrefs>("ClearPlayerPrefs");
    CheckSampleRoundTripsThroughStruct<AudioPreviewEnded>("AudioPreviewEnded");
    CheckSampleRoundTripsThroughStruct<SubscribeAudioMeters>("SubscribeAudioMeters");
    CheckSampleRoundTripsThroughStruct<AudioMeters>("AudioMeters");
    CheckSampleRoundTripsThroughStruct<SubscribeAnimatorState>("SubscribeAnimatorState");
    CheckSampleRoundTripsThroughStruct<AnimatorStateChanged>("AnimatorStateChanged");
    CheckSampleRoundTripsThroughStruct<SetAnimatorParameter>("SetAnimatorParameter");
}

TEST_CASE("the sample of each particle preview message round trips through its C++ struct")
{
    using namespace SDEngine::EditorLink;
    CheckSampleRoundTripsThroughStruct<ControlParticlePreview>("ControlParticlePreview");
    CheckSampleRoundTripsThroughStruct<SetParticlePreviewSpeed>("SetParticlePreviewSpeed");
    CheckSampleRoundTripsThroughStruct<ParticlePreviewState>("ParticlePreviewState");
}

// 「実装で確かめること」: C# が "G9" で書いた float の文字列を C++ が読み、ビット列まで一致する。
TEST_CASE("floats written by C# with 9 digits are read back bit for bit, and written again with the same bits")
{
    const auto floats = nlohmann::json::parse(
        SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Data/Protocol/floats.json"));
    REQUIRE(floats.size() > 100);
    for (const auto& entry : floats)
    {
        const std::string text = entry["text"].get<std::string>();
        const uint32_t expected_bits = static_cast<uint32_t>(std::stoul(entry["bits"].get<std::string>(), nullptr, 16));
        CAPTURE(text);

        float value = 0.0f;
        REQUIRE(SDEngine::FieldFromJson(nlohmann::json::parse(text), value).has_value());
        CHECK(std::bit_cast<uint32_t>(value) == expected_bits);

        const std::string written = SDEngine::FieldToJson(value).dump();
        float again = 0.0f;
        REQUIRE(SDEngine::FieldFromJson(nlohmann::json::parse(written), again).has_value());
        CHECK(std::bit_cast<uint32_t>(again) == expected_bits);
    }
}
