#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestFiles.h"
#include "EditorLink/PixCaptureService.h"
#include "EditorLink/Protocol/Messages.h"
#include "RenderHardwareInterface/PixCapture.h"

// FR-DBG-08 の CapturePix、PixStatus、PixCaptured（D-PH-31 の決めたこと 3）の受け口。PIX の DLL が無くても動く。
namespace
{
    using SDEngine::EditorLink::CapturePix;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::MessageKind;
    using SDEngine::EditorLink::PixCaptured;
    using SDEngine::EditorLink::PixCaptureService;
    using SDEngine::EditorLink::PixStatus;

    struct Fixture
    {
        std::vector<Envelope> sent;
        SDEngine::RenderHardwareInterface::PixCapture capture;
        PixCaptureService service{capture, "unused",
                                  [this](const Envelope& envelope) { this->sent.push_back(envelope); }};
    };
}

TEST_CASE("SendStatus sends one PixStatus that says the capture is unavailable without the capturer")
{
    Fixture fixture;
    fixture.service.SendStatus();

    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].kind == MessageKind::Event);
    const auto status = SDEngine::EditorLink::ReadMessage<PixStatus>(fixture.sent[0]);
    REQUIRE(status.has_value());
    CHECK_FALSE(status->available);
}

TEST_CASE("CapturePix without the capturer is answered with PixCaptured ok=false")
{
    Fixture fixture;
    const Envelope request = SDEngine::EditorLink::MakeEnvelope(CapturePix{});
    CHECK(request.kind == MessageKind::Command);

    CHECK(fixture.service.HandleMessage(request));

    REQUIRE(fixture.sent.size() == 1);
    const auto captured = SDEngine::EditorLink::ReadMessage<PixCaptured>(fixture.sent[0]);
    REQUIRE(captured.has_value());
    CHECK_FALSE(captured->ok);
    CHECK_FALSE(captured->error.empty());
}

TEST_CASE("PixCaptureService ignores other messages and sends nothing when no capture finished")
{
    Fixture fixture;
    CHECK_FALSE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(PixStatus{})));
    fixture.service.Update();
    CHECK(fixture.sent.empty());
}
