#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Log.h"
#include "EditorLink/SceneSwitchSyncFixture.h"
#include "Scene/Light.h"
#include "Scene/SceneWriter.h"

// スクリプトがシーンを切り替えたあとは、実行中のシーンに当てられない編集の命令を、断らずに捨てる。
namespace
{
    using namespace SDEngine::EditorLink;
    using SDEngine::Scene::Light;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::SCENE_A_COUNT;
    using SDEngine::Tests::SCENE_A_ENTITIES;
    using SDEngine::Tests::SCENE_B_COUNT;
    using SDEngine::Tests::SwitchSyncFixture;
    using SDEngine::Tests::TestGuid;

    // A の 3 個。LAMP だけが Light（強さ 2）を持つ。
    constexpr uint32_t CUBE = 101;
    constexpr uint32_t LAMP = 102;
    constexpr uint32_t B_ROOT = 201;
    constexpr uint32_t B_CHILD = 202;
    constexpr uint32_t MISSING = 999;
    constexpr uint32_t NEW_ENTITY = 300;

    [[nodiscard]] std::string Id(uint32_t id)
    {
        return TestGuid(id).ToString();
    }

    [[nodiscard]] std::string MakeSceneA()
    {
        return MakeSceneYaml(SCENE_A_ENTITIES, {}, [](SDEngine::Scene::Scene& scene) {
            scene.FindEntity(TestGuid(LAMP))->Add<Light>(Light{.intensity = 2.0f});
        });
    }

    // A と B を一覧に入れて、A を全体送りで渡す。再生中。
    void Start(SwitchSyncFixture& fixture)
    {
        fixture.base.AddScene("A", MakeSceneA());
        fixture.base.AddScene("B", MakeSceneYaml(SDEngine::Tests::SCENE_B_ENTITIES));
        fixture.StartWith(MakeSceneA());
        REQUIRE(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT);
    }

    [[nodiscard]] nlohmann::json CreateBody(uint32_t id, std::string parent, nlohmann::json components)
    {
        return {{"guid", Id(id)}, {"parent", std::move(parent)}, {"index", 0}, {"components", std::move(components)}};
    }

    [[nodiscard]] nlohmann::json FieldsBody(uint32_t id, std::string_view component, nlohmann::json fields)
    {
        return {{"guid", Id(id)}, {"component", component}, {"fields", std::move(fields)}};
    }

    [[nodiscard]] nlohmann::json Item(std::string_view type, nlohmann::json body)
    {
        return {{"type", type}, {"body", std::move(body)}};
    }

    [[nodiscard]] float LightIntensity(SwitchSyncFixture& fixture, uint32_t id)
    {
        return fixture.GetScene().FindEntity(TestGuid(id))->Read<Light>().intensity;
    }

    [[nodiscard]] bool HasLight(SwitchSyncFixture& fixture, uint32_t id)
    {
        return fixture.GetScene().FindEntity(TestGuid(id))->Has<Light>();
    }

    // 捨てたことの知らせ（Info）と、反映できない命令の警告を集める。
    class DiscardLog
    {
      public:
        DiscardLog()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Info && entry.message.find("捨てた") != std::string::npos)
                {
                    this->infos.push_back(entry.message);
                }
                else if (entry.level == SDEngine::LogLevel::Warning &&
                         entry.message.find("反映できない") != std::string::npos)
                {
                    this->warnings.push_back(entry.message);
                }
            });
        }

        ~DiscardLog()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        DiscardLog(const DiscardLog&) = delete;
        DiscardLog& operator=(const DiscardLog&) = delete;

        std::vector<std::string> infos;
        std::vector<std::string> warnings;

      private:
        SDEngine::LogSinkHandle handle = 0;
    };

    // スクリプトが action を 1 回だけ呼ぶ。行われるフレームまで進める。
    void RunScript(SwitchSyncFixture& fixture, std::function<void(SDEngine::Scene::SystemContext&)> action)
    {
        fixture.base.on_stage[SwitchSyncFixture::SIMULATION] = std::move(action);
        fixture.Frame();
        fixture.base.on_stage[SwitchSyncFixture::SIMULATION] = nullptr;
        fixture.Frame();
    }

    void AddSceneB(SwitchSyncFixture& fixture)
    {
        RunScript(fixture, [](SDEngine::Scene::SystemContext& context) {
            context.scene_manager->LoadScene("B", SDEngine::Scene::LoadSceneMode::Additive);
        });
        REQUIRE(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    }

    // 1 フレームで受けた命令の Ack が、断りの無い 1 通であること。
    void CheckNothingRejected(SwitchSyncFixture& fixture, int32_t applied)
    {
        REQUIRE(fixture.acks.size() == 1);
        CHECK(fixture.acks[0].rejected.empty());
        CHECK(fixture.acks[0].applied == applied);
        CHECK(fixture.resync_count == 0);
    }
}

TEST_CASE("sync after a switch: unknown entities are discarded")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    fixture.SwitchTo("B");
    fixture.acks.clear();
    uint32_t observed = 0;
    fixture.receiver.SetCommandAppliedObserver([&observed](int32_t, int32_t, std::string_view) { ++observed; });

    const nlohmann::json destroy = {{"guid", Id(CUBE)}};
    const nlohmann::json reparent = {{"guid", Id(CUBE)}, {"parent", ""}, {"index", 0}};
    const nlohmann::json add = {{"guid", Id(CUBE)}, {"component", "Light"}, {"data", nlohmann::json::object()}};
    const nlohmann::json remove = {{"guid", Id(LAMP)}, {"component", "Light"}};
    const nlohmann::json fields = FieldsBody(CUBE, "Transform", {{"localPosition[0]", 7.0}});
    const nlohmann::json create = CreateBody(NEW_ENTITY, Id(CUBE), nlohmann::json::object());
    fixture.Command("DestroyEntity", destroy);
    fixture.Command("Reparent", reparent);
    fixture.Command("AddComponent", add);
    fixture.Command("RemoveComponent", remove);
    fixture.Command("SetFields", fields);
    fixture.Command("CreateEntity", create);
    fixture.Command("Batch",
                    {{"commands",
                      {Item("DestroyEntity", destroy), Item("Reparent", reparent), Item("AddComponent", add),
                       Item("RemoveComponent", remove), Item("SetFields", fields), Item("CreateEntity", create)}}});
    fixture.SetX(B_ROOT, 4.0);
    fixture.Frame();

    CheckNothingRejected(fixture, 8);
    CHECK(fixture.PositionOf(B_ROOT).x == 4.0f);
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_B_COUNT);
    CHECK(observed == 1);
}

TEST_CASE("sync after a switch: a duplicate create is discarded")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    fixture.SwitchTo("B");
    fixture.SwitchTo("A");
    fixture.acks.clear();
    const nlohmann::json create = CreateBody(CUBE, "", {{"Transform", {{"localPosition", {9, 0, 0}}}}});

    fixture.Command("CreateEntity", create);
    fixture.Frame();
    CheckNothingRejected(fixture, 1);
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.PositionOf(CUBE).x == 1.0f);

    fixture.acks.clear();
    fixture.Command("Batch", {{"commands",
                               {Item("CreateEntity", create),
                                Item("SetFields", FieldsBody(CUBE, "Transform", {{"localPosition[1]", 3.0}}))}}});
    fixture.Frame();
    CheckNothingRejected(fixture, 2);
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.PositionOf(CUBE).x == 1.0f);
    CHECK(fixture.PositionOf(CUBE).y == 3.0f);
}

TEST_CASE("sync after a switch: a root create goes to the active scene")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    fixture.SwitchTo("B");
    fixture.acks.clear();

    fixture.Command("CreateEntity", CreateBody(NEW_ENTITY, "", nlohmann::json::object()));
    fixture.Frame();
    CheckNothingRejected(fixture, 1);
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_B_COUNT + 1);
    CHECK(fixture.Has(NEW_ENTITY));

    fixture.SwitchTo("A");
    CHECK_FALSE(fixture.Has(NEW_ENTITY));
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT);
}

TEST_CASE("sync after a switch: component mismatches are discarded")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    fixture.SwitchTo("B");
    fixture.SwitchTo("A");
    fixture.acks.clear();

    const nlohmann::json add = {{"guid", Id(LAMP)}, {"component", "Light"}, {"data", {{"intensity", 7.0}}}};
    const nlohmann::json remove = {{"guid", Id(CUBE)}, {"component", "Light"}};
    const nlohmann::json fields = FieldsBody(CUBE, "Light", {{"intensity", 3.0}});
    fixture.Command("AddComponent", add);
    fixture.Command("RemoveComponent", remove);
    fixture.Command("SetFields", fields);
    fixture.Command("Batch", {{"commands",
                               {Item("AddComponent", add), Item("RemoveComponent", remove), Item("SetFields", fields),
                                Item("SetFields", FieldsBody(CUBE, "Transform", {{"localPosition[0]", 8.0}}))}}});
    fixture.Frame();

    CheckNothingRejected(fixture, 4);
    CHECK(LightIntensity(fixture, LAMP) == 2.0f);
    CHECK_FALSE(HasLight(fixture, CUBE));
    CHECK(fixture.PositionOf(CUBE).x == 8.0f);
}

TEST_CASE("sync after a switch: every other error is discarded")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    fixture.SwitchTo("B");
    fixture.acks.clear();
    const auto before = SDEngine::Scene::WriteSceneYaml(fixture.GetScene());
    REQUIRE(before.has_value());

    fixture.Command("AddComponent",
                    {{"guid", Id(B_ROOT)}, {"component", "NoSuchComponent"}, {"data", nlohmann::json::object()}});
    fixture.Command("SetFields", FieldsBody(B_ROOT, "Transform", {{"nope", 1}}));
    fixture.Command("Reparent", {{"guid", Id(B_ROOT)}, {"parent", Id(B_CHILD)}, {"index", 0}});
    fixture.Command("SetFields", FieldsBody(B_ROOT, "Transform", {{"localPosition", "far away"}}));
    fixture.Frame();

    CheckNothingRejected(fixture, 4);
    const auto after = SDEngine::Scene::WriteSceneYaml(fixture.GetScene());
    REQUIRE(after.has_value());
    CHECK(*after == *before);
}

TEST_CASE("sync after a switch: each kind is logged once")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    fixture.SwitchTo("B");
    uint32_t observed = 0;
    fixture.receiver.SetCommandAppliedObserver([&observed](int32_t, int32_t, std::string_view) { ++observed; });
    DiscardLog log;

    for (uint32_t count = 0; count < 3; ++count)
    {
        fixture.SetX(MISSING, 1.0);
    }
    for (uint32_t count = 0; count < 2; ++count)
    {
        fixture.Command("CreateEntity", CreateBody(B_ROOT, "", nlohmann::json::object()));
    }
    fixture.Frame();
    REQUIRE(log.infos.size() == 2);
    CHECK(log.infos[0].find("UnknownEntity") != std::string::npos);
    CHECK(log.infos[0].find("SetFields") != std::string::npos);
    CHECK(log.infos[1].find("DuplicateGuid") != std::string::npos);

    // 全体送りで Scene が替わると、次の再生でまた 1 回出る。
    fixture.SendWholeScene(MakeSceneA());
    fixture.Frame();
    fixture.Frame();
    fixture.SwitchTo("B");
    fixture.SetX(MISSING, 1.0);
    fixture.Frame();
    REQUIRE(log.infos.size() == 3);
    CHECK(log.infos[2].find("UnknownEntity") != std::string::npos);
    CHECK(log.warnings.empty());
    CHECK(observed == 0);
}

TEST_CASE("sync without a switch: failures are rejected")
{
    for (const bool was_switched_before : {false, true})
    {
        CAPTURE(was_switched_before);
        SwitchSyncFixture fixture;
        Start(fixture);
        if (was_switched_before)
        {
            fixture.SwitchTo("B");
            fixture.SendWholeScene(MakeSceneA());
            fixture.Frame();
            fixture.Frame();
            REQUIRE(fixture.Has(CUBE));
        }
        fixture.acks.clear();
        DiscardLog log;

        fixture.SetX(MISSING, 1.0);
        fixture.Command("CreateEntity", CreateBody(CUBE, "", nlohmann::json::object()));
        fixture.Command("AddComponent", {{"guid", Id(LAMP)}, {"component", "Light"}, {"data", {{"intensity", 7.0}}}});
        fixture.Command("RemoveComponent", {{"guid", Id(CUBE)}, {"component", "Light"}});
        fixture.Frame();

        REQUIRE(fixture.acks.size() == 1);
        const std::vector<RejectedCommand>& rejected = fixture.acks[0].rejected;
        REQUIRE(rejected.size() == 4);
        CHECK(rejected[0].code == RejectCode::UnknownEntity);
        CHECK(rejected[1].code == RejectCode::DuplicateGuid);
        CHECK(rejected[2].code == RejectCode::BadValue);
        CHECK(rejected[3].code == RejectCode::UnknownComponent);
        CHECK(log.warnings.size() == 4);
        CHECK(log.infos.empty());
    }
}

TEST_CASE("sync after an unload: unknown entities are discarded")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    AddSceneB(fixture);
    RunScript(fixture, [](SDEngine::Scene::SystemContext& context) {
        const SDEngine::Scene::SceneInfo active = context.scene_manager->GetActiveScene();
        CHECK(context.scene_manager->UnloadSceneAsync(context.scene, active) != nullptr);
    });
    REQUIRE(fixture.GetScene().GetEntityCount() == SCENE_B_COUNT);
    fixture.acks.clear();

    fixture.Command("SetFields", FieldsBody(CUBE, "Transform", {{"localPosition[0]", 7.0}}));
    fixture.SetX(B_ROOT, 4.0);
    fixture.Frame();

    CheckNothingRejected(fixture, 2);
    CHECK(fixture.PositionOf(B_ROOT).x == 4.0f);
}

TEST_CASE("sync after an additive load: the edited scene is still patched")
{
    SwitchSyncFixture fixture;
    Start(fixture);
    AddSceneB(fixture);
    fixture.acks.clear();

    fixture.SetX(CUBE, 7.0);
    fixture.Frame();

    CheckNothingRejected(fixture, 1);
    CHECK(fixture.PositionOf(CUBE).x == 7.0f);
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
}
