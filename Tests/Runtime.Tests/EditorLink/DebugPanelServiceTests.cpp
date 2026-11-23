#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Core/DebugPanel.h"
#include "EditorLink/DebugPanelService.h"
#include "EditorLink/Protocol/Messages.h"

// FR-DBG-01 の DebugGetPanels、DebugSubscribe、DebugSetWidget、DebugInvoke の往復。ダミーのパネル
// （Tests/Runtime.Tests/Core/DummyDebugPanel.cpp）を使う。
namespace
{
    using namespace std::chrono_literals;
    using SDEngine::EditorLink::DebugPanelService;
    using SDEngine::EditorLink::Envelope;

    struct Fixture
    {
        SDEngine::DebugPanels panels;
        std::vector<Envelope> sent;
        DebugPanelService service{panels, [this](const Envelope& envelope) { this->sent.push_back(envelope); }};
        DebugPanelService::Clock::time_point start = DebugPanelService::Clock::now();

        void Subscribe(int32_t hz = 0)
        {
            SDEngine::EditorLink::DebugSubscribe message;
            message.panels = {"Dummy", "NoSuchPanel"};
            message.hz = hz;
            REQUIRE(this->service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(message)));
        }

        std::vector<SDEngine::EditorLink::DebugValues> TakeValues()
        {
            std::vector<SDEngine::EditorLink::DebugValues> result;
            for (const Envelope& envelope : this->sent)
            {
                if (envelope.type == SDEngine::EditorLink::DebugValues::TYPE_NAME)
                {
                    result.push_back(*SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::DebugValues>(envelope));
                }
            }
            this->sent.clear();
            return result;
        }
    };
}

TEST_CASE("DebugGetPanels answers with the definitions and the revision, keeping the corr")
{
    Fixture fixture;
    Envelope query = SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::DebugGetPanels{});
    query.corr = 7;
    REQUIRE(fixture.service.HandleMessage(query));

    REQUIRE(fixture.sent.size() == 1);
    const Envelope& response = fixture.sent[0];
    CHECK(response.corr == 7);
    CHECK(response.ok == true);
    const auto result = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::DebugGetPanelsResult>(response);
    REQUIRE(result);
    CHECK(result->revision == fixture.panels.GetRevision());
    const auto found =
        std::ranges::find_if(result->definitions, [](const nlohmann::json& panel) { return panel["name"] == "Dummy"; });
    REQUIRE(found != result->definitions.end());
    CHECK((*found)["widgets"].size() == 3);
}

TEST_CASE("messages other than the debugger ones are not handled")
{
    Fixture fixture;
    CHECK_FALSE(
        fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::SetSelection{})));
    CHECK(fixture.sent.empty());
}

TEST_CASE("only the subscribed panels are sent, at the default 5 Hz")
{
    Fixture fixture;
    fixture.service.Update(fixture.start);
    CHECK(fixture.sent.empty());

    fixture.Subscribe();
    CHECK(fixture.service.GetSubscribedPanels() == std::vector<std::string>{"Dummy"});
    CHECK(fixture.service.GetInterval() == 200ms);

    fixture.service.Update(fixture.start);
    auto values = fixture.TakeValues();
    REQUIRE(values.size() == 1);
    CHECK(values[0].revision == fixture.panels.GetRevision());
    CHECK(values[0].values.size() == 1);
    CHECK(values[0].values["Dummy"]["exposure"] == 1.0);
    CHECK(values[0].values["Dummy"]["history"].size() == 8);

    fixture.service.Update(fixture.start + 100ms);
    CHECK(fixture.TakeValues().empty());
    fixture.service.Update(fixture.start + 200ms);
    CHECK(fixture.TakeValues().size() == 1);
}

TEST_CASE("the update rate is limited to 10 Hz and an empty subscription stops the values")
{
    Fixture fixture;
    fixture.Subscribe(50);
    CHECK(fixture.service.GetInterval() == 100ms);
    fixture.Subscribe(10);
    CHECK(fixture.service.GetInterval() == 100ms);
    fixture.Subscribe(4);
    CHECK(fixture.service.GetInterval() == 250ms);

    SDEngine::EditorLink::DebugSubscribe none;
    REQUIRE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(none)));
    fixture.service.Update(fixture.start);
    CHECK(fixture.TakeValues().empty());
}

TEST_CASE("DebugSetWidget and DebugInvoke change the panel when the revision matches")
{
    Fixture fixture;
    fixture.Subscribe();

    SDEngine::EditorLink::DebugSetWidget set;
    set.panel = "Dummy";
    set.widget = "exposure";
    set.revision = fixture.panels.GetRevision();
    set.value = 2.5;
    REQUIRE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(set)));
    fixture.service.Update(fixture.start);
    auto values = fixture.TakeValues();
    REQUIRE(values.size() == 1);
    CHECK(values[0].values["Dummy"]["exposure"] == 2.5);

    SDEngine::EditorLink::DebugInvoke invoke;
    invoke.panel = "Dummy";
    invoke.widget = "reset";
    invoke.revision = fixture.panels.GetRevision();
    REQUIRE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(invoke)));
    fixture.service.Update(fixture.start + 1s);
    values = fixture.TakeValues();
    REQUIRE(values.size() == 1);
    CHECK(values[0].values["Dummy"]["exposure"] == 1.0);
}

TEST_CASE("a stale revision gets StaleRevision and the panel is not changed")
{
    Fixture fixture;
    fixture.Subscribe();
    fixture.panels.MarkChanged();

    SDEngine::EditorLink::DebugSetWidget set;
    set.panel = "Dummy";
    set.widget = "exposure";
    set.revision = fixture.panels.GetRevision() - 1;
    set.value = 3.0;
    REQUIRE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(set)));
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == SDEngine::EditorLink::StaleRevision::TYPE_NAME);
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::StaleRevision>(fixture.sent[0])->revision ==
          fixture.panels.GetRevision());
    fixture.sent.clear();

    SDEngine::EditorLink::DebugInvoke invoke;
    invoke.panel = "Dummy";
    invoke.widget = "reset";
    invoke.revision = fixture.panels.GetRevision() - 1;
    REQUIRE(fixture.service.HandleMessage(SDEngine::EditorLink::MakeEnvelope(invoke)));
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == SDEngine::EditorLink::StaleRevision::TYPE_NAME);
    fixture.sent.clear();

    fixture.service.Update(fixture.start);
    const auto values = fixture.TakeValues();
    REQUIRE(values.size() == 1);
    CHECK(values[0].values["Dummy"]["exposure"] == 1.0);
}

TEST_CASE("DebugPanelsChanged is sent once when the definitions change")
{
    Fixture fixture;
    fixture.service.Update(fixture.start);
    CHECK(fixture.sent.empty());

    fixture.panels.MarkChanged();
    fixture.service.Update(fixture.start + 10ms);
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == SDEngine::EditorLink::DebugPanelsChanged::TYPE_NAME);
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::DebugPanelsChanged>(fixture.sent[0])->revision ==
          fixture.panels.GetRevision());
    fixture.sent.clear();

    fixture.service.Update(fixture.start + 20ms);
    CHECK(fixture.sent.empty());
}
