#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/Protocol/Messages.h"

// CaptureFrame{viewId, path, editorOverlay} の受け口。GPU に触れる部分（読み戻しと PNG）は、
// 統合テスト（接続して描いた絵の取り出し）が確かめる。
namespace
{
    using SDEngine::EditorLink::CaptureFrame;
    using SDEngine::EditorLink::CaptureFrameResult;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FrameCaptureService;
    using SDEngine::EditorLink::MessageKind;

    struct Fixture
    {
        std::vector<Envelope> sent;
        FrameCaptureService service{[this](const Envelope& envelope) { this->sent.push_back(envelope); }};

        static Envelope Request(int32_t view_id, std::string path, bool overlay, int64_t corr)
        {
            Envelope envelope = SDEngine::EditorLink::MakeEnvelope(
                CaptureFrame{.view_id = view_id, .path = std::move(path), .editor_overlay = overlay});
            envelope.corr = corr;
            return envelope;
        }

        CaptureFrameResult LastResult() const
        {
            REQUIRE_FALSE(this->sent.empty());
            const auto result = SDEngine::EditorLink::ReadMessage<CaptureFrameResult>(this->sent.back());
            REQUIRE(result.has_value());
            return *result;
        }
    };
}

TEST_CASE("CaptureFrame is a query that waits for the next frame, and Complete answers it with the same corr")
{
    Fixture fixture;
    const Envelope request = Fixture::Request(0, "C:/temp/frame.png", false, 41);
    CHECK(request.kind == MessageKind::Query);

    REQUIRE(fixture.service.HandleMessage(request));

    CHECK(fixture.service.HasPending());
    CHECK(fixture.sent.empty());
    CHECK(fixture.service.GetPending().path == "C:/temp/frame.png");
    CHECK_FALSE(fixture.service.GetPending().editor_overlay);

    fixture.service.Complete(1280, 720);

    CHECK_FALSE(fixture.service.HasPending());
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].corr == 41);
    CHECK(fixture.sent[0].ok);
    const CaptureFrameResult result = fixture.LastResult();
    CHECK(result.written);
    CHECK(result.width == 1280);
    CHECK(result.height == 720);
    CHECK(result.error.empty());
}

TEST_CASE("editorOverlay is kept for the renderer to read")
{
    Fixture fixture;
    REQUIRE(fixture.service.HandleMessage(Fixture::Request(0, "a.png", true, 1)));
    CHECK(fixture.service.GetPending().editor_overlay);
}

TEST_CASE("Fail answers with the reason and ends the request")
{
    Fixture fixture;
    REQUIRE(fixture.service.HandleMessage(Fixture::Request(0, "a.png", false, 7)));

    fixture.service.Fail("PNG を書けない");

    CHECK_FALSE(fixture.service.HasPending());
    const CaptureFrameResult result = fixture.LastResult();
    CHECK_FALSE(result.written);
    CHECK(result.error == "PNG を書けない");
    CHECK(fixture.sent.back().corr == 7);
}

TEST_CASE("a view that does not exist, an empty path and a second request are refused at once")
{
    Fixture fixture;

    REQUIRE(fixture.service.HandleMessage(Fixture::Request(3, "a.png", false, 1)));
    CHECK_FALSE(fixture.service.HasPending());
    CHECK_FALSE(fixture.LastResult().written);

    REQUIRE(fixture.service.HandleMessage(Fixture::Request(0, "", false, 2)));
    CHECK_FALSE(fixture.service.HasPending());
    CHECK_FALSE(fixture.LastResult().written);

    REQUIRE(fixture.service.HandleMessage(Fixture::Request(0, "a.png", false, 3)));
    CHECK(fixture.service.HasPending());
    const size_t before = fixture.sent.size();
    REQUIRE(fixture.service.HandleMessage(Fixture::Request(0, "b.png", false, 4)));
    REQUIRE(fixture.sent.size() == before + 1);
    CHECK(fixture.sent.back().corr == 4);
    CHECK_FALSE(fixture.LastResult().written);
    // 先の依頼は、そのまま続く。
    CHECK(fixture.service.GetPending().path == "a.png");
}

TEST_CASE("other messages are not handled")
{
    Fixture fixture;
    CHECK_FALSE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::DumpWorld{})));
    CHECK_FALSE(fixture.service.HasPending());
    CHECK(fixture.sent.empty());
}

TEST_CASE("settle_frames draws that many frames before the captured frame")
{
    Fixture fixture;
    Envelope request = SDEngine::EditorLink::MakeEnvelope(
        CaptureFrame{.view_id = 1, .path = "C:/temp/frame.png", .editor_overlay = false, .settle_frames = 2});
    request.corr = 7;

    REQUIRE(fixture.service.HandleMessage(request));

    CHECK(fixture.service.HasRequest());
    CHECK_FALSE(fixture.service.HasPending());
    fixture.service.EndFrame();
    CHECK(fixture.service.HasRequest());
    CHECK_FALSE(fixture.service.HasPending());
    fixture.service.EndFrame();
    CHECK(fixture.service.HasPending());
    CHECK(fixture.sent.empty());

    fixture.service.Complete(640, 360);
    // 書いたフレームの終わりに呼ばれても、次の依頼の数え方を崩さない。
    fixture.service.EndFrame();

    CHECK_FALSE(fixture.service.HasRequest());
    CHECK_FALSE(fixture.service.HasPending());
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.LastResult().written);

    REQUIRE(fixture.service.HandleMessage(Fixture::Request(1, "C:/temp/next.png", false, 8)));
    CHECK(fixture.service.HasPending());
}

TEST_CASE("A negative settle_frames is refused at once")
{
    Fixture fixture;
    Envelope request = SDEngine::EditorLink::MakeEnvelope(
        CaptureFrame{.view_id = 1, .path = "C:/temp/frame.png", .editor_overlay = false, .settle_frames = -1});
    request.corr = 9;

    REQUIRE(fixture.service.HandleMessage(request));

    CHECK_FALSE(fixture.service.HasRequest());
    REQUIRE(fixture.sent.size() == 1);
    CHECK_FALSE(fixture.LastResult().written);
    CHECK_FALSE(fixture.LastResult().error.empty());
}
