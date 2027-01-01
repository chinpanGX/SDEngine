#include <chrono>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "EditorLink/ParticlePreviewService.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"

// 試し再生の命令を受け、状態をエディタへ送る。
namespace
{
    using SDEngine::Guid;
    using SDEngine::EditorLink::ControlParticlePreview;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::ParticlePreviewService;
    using SDEngine::EditorLink::ParticlePreviewState;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::EditorLink::SetParticlePreviewSpeed;
    using SDEngine::Tests::TestGuid;

    struct ServiceFixture
    {
        ServiceFixture()
        {
            SDEngine::Scene::Entity entity = *this->scene.CreateEntity(TestGuid(1));
            entity.Add(SDEngine::Scene::Transform{});
            entity.Add(SDEngine::Tests::MakeSystem());
            this->sink = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Warning)
                {
                    ++this->warning_count;
                }
            });
        }

        ~ServiceFixture()
        {
            SDEngine::RemoveLogSink(this->sink);
        }

        void Advance(int frames, std::chrono::milliseconds step = std::chrono::milliseconds(10))
        {
            for (int i = 0; i < frames; ++i)
            {
                this->now += step;
                this->service.Update(this->scene, this->selection, true, this->now);
            }
        }

        void Control(const std::string& action)
        {
            CHECK(this->service.HandleMessage(MakeEnvelope(ControlParticlePreview{.action = action})));
        }

        [[nodiscard]] const ParticlePreviewState& Last() const
        {
            REQUIRE_FALSE(this->sent.empty());
            return this->sent.back();
        }

        SDEngine::Scene::Scene scene;
        std::vector<ParticlePreviewState> sent;
        ParticlePreviewService service{[this](const Envelope& envelope) {
            const auto message = ReadMessage<ParticlePreviewState>(envelope);
            REQUIRE(message.has_value());
            this->sent.push_back(*message);
        }};
        std::vector<Guid> selection{TestGuid(1)};
        ParticlePreviewService::Clock::time_point now{};
        SDEngine::LogSinkHandle sink = 0;
        int warning_count = 0;
    };
}

TEST_CASE("ParticlePreviewService: actions")
{
    ServiceFixture fixture;
    fixture.Advance(10);
    CHECK(fixture.Last().is_active);
    CHECK(fixture.Last().play_state == "playing");

    fixture.Control("pause");
    fixture.Advance(1);
    CHECK(fixture.Last().play_state == "paused");
    const float paused_time = fixture.Last().time;
    CHECK(paused_time > 0.0f);

    fixture.Control("play");
    fixture.Advance(20);
    CHECK(fixture.Last().play_state == "playing");
    CHECK(fixture.Last().time > paused_time);

    fixture.Control("restart");
    fixture.Advance(1);
    CHECK(fixture.Last().play_state == "playing");
    CHECK(fixture.Last().time < paused_time);

    fixture.Control("stop");
    fixture.Advance(1);
    CHECK(fixture.Last().play_state == "stopped");
    CHECK(fixture.Last().time == 0.0f);
    CHECK(fixture.Last().is_active);

    SUBCASE("an unknown action warns once and changes nothing")
    {
        const size_t count = fixture.sent.size();
        fixture.Control("rewind");
        fixture.Advance(20);
        CHECK(fixture.warning_count == 1);
        CHECK(fixture.sent.size() == count);
    }
    SUBCASE("a body that cannot be read warns once and changes nothing")
    {
        const size_t count = fixture.sent.size();
        Envelope broken = MakeEnvelope(ControlParticlePreview{.action = "play"});
        broken.body = "[";
        CHECK(fixture.service.HandleMessage(broken));
        fixture.Advance(20);
        CHECK(fixture.warning_count == 1);
        CHECK(fixture.sent.size() == count);
    }
    SUBCASE("the speed")
    {
        CHECK(fixture.service.HandleMessage(MakeEnvelope(SetParticlePreviewSpeed{.speed = 2.0f})));
        fixture.Advance(1);
        CHECK(fixture.Last().speed == 2.0f);
        CHECK(fixture.service.HandleMessage(MakeEnvelope(SetParticlePreviewSpeed{.speed = 1000.0f})));
        fixture.Advance(1);
        CHECK(fixture.Last().speed == 100.0f);
        CHECK(fixture.warning_count == 0);
    }
    SUBCASE("other messages are not handled")
    {
        CHECK_FALSE(fixture.service.HandleMessage(MakeEnvelope(SDEngine::EditorLink::StopAudioPreview{})));
    }
}

TEST_CASE("ParticlePreviewService: sends the state")
{
    ServiceFixture fixture;
    fixture.Advance(1);
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].is_active);
    CHECK(fixture.sent[0].play_state == "playing");
    CHECK(fixture.sent[0].speed == 1.0f);

    // 0.01 秒ずつ 1 秒。時刻だけの知らせは、0.1 秒に 1 回まで。
    fixture.Advance(99);
    CHECK(fixture.sent.size() >= 9);
    CHECK(fixture.sent.size() <= 11);
    CHECK(fixture.Last().time > 0.85f);
    CHECK(fixture.Last().time <= 1.0f);

    const size_t before_pause = fixture.sent.size();
    fixture.Control("pause");
    fixture.Advance(1);
    REQUIRE(fixture.sent.size() == before_pause + 1);
    CHECK(fixture.Last().play_state == "paused");
    fixture.Advance(50);
    CHECK(fixture.sent.size() == before_pause + 1);

    fixture.selection.clear();
    fixture.Advance(100);
    REQUIRE(fixture.sent.size() == before_pause + 2);
    CHECK_FALSE(fixture.Last().is_active);
    CHECK(fixture.Last().play_state == "stopped");
    CHECK(fixture.Last().time == 0.0f);
}

TEST_CASE("ParticlePreviewService: a fixed delta replaces the clock and playing hides the preview")
{
    ServiceFixture fixture;
    fixture.now += std::chrono::seconds(5);
    fixture.service.Update(fixture.scene, fixture.selection, true, fixture.now, 0.25f);
    fixture.now += std::chrono::seconds(5);
    fixture.service.Update(fixture.scene, fixture.selection, true, fixture.now, 0.25f);
    CHECK(fixture.Last().time == doctest::Approx(0.5f));

    fixture.now += std::chrono::milliseconds(10);
    fixture.service.Update(fixture.scene, fixture.selection, false, fixture.now);
    CHECK_FALSE(fixture.Last().is_active);
}
