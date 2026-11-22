#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/ProtocolSamples.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/SceneCommandApplier.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneError.h"
#include "Scene/Transform.h"

namespace
{
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::SceneCommandApplier;
    using SDEngine::Scene::SceneError;

    // 共有の見本（Tests/Data/Protocol/messages/。C# の EditCommandBuilderTests が同じファイルと比べる）。
    Envelope ParseSample(std::string_view name)
    {
        for (const auto& sample : SDEngine::Tests::LoadSharedProtocolSamples())
        {
            if (sample.name == name)
            {
                auto envelope = Envelope::Parse(sample.json);
                REQUIRE(envelope.has_value());
                return *envelope;
            }
        }
        FAIL("見本が無い: " << name);
        return {};
    }

    // 見本の GUID。root は ...a1、child は ...b2。
    SDEngine::Guid SampleGuid(std::string_view name)
    {
        const std::optional<SDEngine::Guid> guid = SDEngine::Guid::Parse(
            name == "root" ? "000000000000000000000000000000a1" : "000000000000000000000000000000b2");
        REQUIRE(guid.has_value());
        return *guid;
    }

    Envelope Command(std::string_view type, const nlohmann::json& body)
    {
        Envelope envelope;
        envelope.kind = SDEngine::EditorLink::MessageKind::Command;
        envelope.type = std::string(type);
        envelope.body = body;
        return envelope;
    }

    const char* const ROOT = "000000000000000000000000000000a1";
    const char* const CHILD = "000000000000000000000000000000b2";
    const char* const MISSING = "000000000000000000000000000000ff";

    nlohmann::json TransformJson(const nlohmann::json& position)
    {
        return {{"localPosition", position}, {"localRotation", {0, 0, 0, 1}}, {"localScale", {1, 1, 1}}};
    }
}

// 受け入れ条件 1: C++ の受信（FR-EDT-03）
TEST_CASE("each document command changes the world as described")
{
    SDEngine::Scene::Scene scene;
    SceneCommandApplier applier;
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_root")).has_value());
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_child")).has_value());
    CHECK(scene.GetEntityCount() == 2);
    const auto child = scene.FindEntity(SampleGuid("child"));
    REQUIRE(child.has_value());
    CHECK(child->Get<SDEngine::Scene::EntityInfo>().name == "Child");
    CHECK(child->Get<SDEngine::Scene::Parent>().parent == SampleGuid("root"));
    REQUIRE(scene.GetRootGuids().size() == 1);

    REQUIRE(applier.Apply(scene, ParseSample("SetFields_transform_localPosition")).has_value());
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{1.0f, 2.0f, 3.0f});

    // 子を根へ出す。
    REQUIRE(applier.Apply(scene, ParseSample("Reparent")).has_value());
    CHECK_FALSE(child->Has<SDEngine::Scene::Parent>());
    CHECK(scene.GetRootGuids().size() == 2);

    REQUIRE(applier.Apply(scene, ParseSample("RemoveComponent")).has_value());
    CHECK_FALSE(child->Has<SDEngine::Scene::Transform>());
    REQUIRE(applier.Apply(scene, ParseSample("AddComponent")).has_value());
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{0.0f, 1.0f, 0.0f});

    // 親を消すと子孫も消える（子を戻してから消す）。
    REQUIRE(applier.Apply(scene, Command("Reparent", {{"guid", CHILD}, {"parent", ROOT}, {"index", 0}})).has_value());
    REQUIRE(applier.Apply(scene, ParseSample("DestroyEntity_root")).has_value());
    CHECK(scene.GetEntityCount() == 0);
}

TEST_CASE("CreateEntity puts the entity at the index among its siblings")
{
    SDEngine::Scene::Scene scene;
    SceneCommandApplier applier;
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_root")).has_value());
    REQUIRE(applier
                .Apply(scene, Command("CreateEntity", {{"guid", "000000000000000000000000000000c1"},
                                                       {"parent", ROOT},
                                                       {"index", 0},
                                                       {"components", nlohmann::json::object()}}))
                .has_value());
    REQUIRE(applier
                .Apply(scene, Command("CreateEntity", {{"guid", "000000000000000000000000000000c2"},
                                                       {"parent", ROOT},
                                                       {"index", 0},
                                                       {"components", nlohmann::json::object()}}))
                .has_value());
    const auto root = scene.FindEntity(SampleGuid("root"));
    REQUIRE(root.has_value());
    const auto& children = root->Get<SDEngine::Scene::Children>().children;
    REQUIRE(children.size() == 2);
    CHECK(children[0].ToString() == "000000000000000000000000000000c2");
    CHECK(children[1].ToString() == "000000000000000000000000000000c1");
}

TEST_CASE("a failing command reports its code and the following commands are still applied")
{
    SDEngine::Scene::Scene scene;
    SceneCommandApplier applier;
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_root")).has_value());
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_child")).has_value());
    const auto child = scene.FindEntity(SampleGuid("child"));
    REQUIRE(child.has_value());

    const auto code = [&](std::string_view type, const nlohmann::json& body) {
        const auto result = applier.Apply(scene, Command(type, body));
        REQUIRE_FALSE(result.has_value());
        return result.error();
    };
    CHECK(code("SetFields", {{"guid", MISSING}, {"component", "Transform"}, {"fields", nlohmann::json::object()}}) ==
          SceneError::UnknownEntity);
    CHECK(
        code("AddComponent", {{"guid", CHILD}, {"component", "NoSuchComponent"}, {"data", nlohmann::json::object()}}) ==
        SceneError::UnknownComponent);
    CHECK(code("RemoveComponent", {{"guid", CHILD}, {"component", "NoSuchComponent"}}) == SceneError::UnknownComponent);
    CHECK(code("SetFields", {{"guid", CHILD}, {"component", "Transform"}, {"fields", {{"nope", 1}}}}) ==
          SceneError::UnknownField);
    CHECK(
        code("SetFields", {{"guid", CHILD}, {"component", "Transform"}, {"fields", {{"localPosition", "far away"}}}}) ==
        SceneError::BadValue);
    CHECK(code("CreateEntity",
               {{"guid", ROOT}, {"parent", ""}, {"index", 0}, {"components", nlohmann::json::object()}}) ==
          SceneError::DuplicateGuid);
    CHECK(code("Reparent", {{"guid", ROOT}, {"parent", CHILD}, {"index", 0}}) == SceneError::HierarchyCycle);
    CHECK(code("Frobnicate", {}) == SceneError::UnknownType);
    CHECK(
        code("SetFields", {{"guid", "not a guid"}, {"component", "Transform"}, {"fields", nlohmann::json::object()}}) ==
        SceneError::BadValue);

    // 失敗した命令は、何も変えない。
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{});
    CHECK(child->Get<SDEngine::Scene::Parent>().parent == SampleGuid("root"));
    CHECK(scene.GetEntityCount() == 2);

    // 値の中身が 1 つ悪いと、ほかのフィールドも書かない。
    CHECK(code("SetFields", {{"guid", CHILD},
                             {"component", "Transform"},
                             {"fields", {{"localScale", {2, 2, 2}}, {"localPosition", "bad"}}}}) ==
          SceneError::BadValue);
    CHECK(child->Get<SDEngine::Scene::Transform>().local_scale == SDEngine::Vector3{1.0f, 1.0f, 1.0f});

    // 作りかけのエンティティを残さない。
    CHECK(code("CreateEntity", {{"guid", "000000000000000000000000000000c9"},
                                {"parent", ""},
                                {"index", 0},
                                {"components", {{"Transform", {{"localPosition", "bad"}}}}}}) == SceneError::BadValue);
    CHECK(scene.GetEntityCount() == 2);

    // 失敗のあとの命令は反映される。
    REQUIRE(applier
                .Apply(scene, Command("CreateEntity", {{"guid", "000000000000000000000000000000c3"},
                                                       {"parent", ""},
                                                       {"index", 0},
                                                       {"components", nlohmann::json::object()}}))
                .has_value());
    CHECK(scene.GetEntityCount() == 3);
}

TEST_CASE("a command that is not a document command is rejected as UnknownType")
{
    SDEngine::Scene::Scene scene;
    SceneCommandApplier applier;
    CHECK_FALSE(SceneCommandApplier::IsDocumentCommand("SetSelection"));
    CHECK_FALSE(SceneCommandApplier::IsDocumentCommand("SetTool"));
    CHECK(SceneCommandApplier::IsDocumentCommand("Batch"));
    CHECK(applier.Apply(scene, ParseSample("SetSelection")).error() == SceneError::UnknownType);

    Envelope event = Command("CreateEntity", {});
    event.kind = SDEngine::EditorLink::MessageKind::Event;
    CHECK(applier.Apply(scene, event).error() == SceneError::UnknownType);
}

TEST_CASE("SetFields writes a nested path, an index in brackets and an index after a dot")
{
    SDEngine::Scene::Scene scene;
    SceneCommandApplier applier;
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_child")).has_value() == false); // 親が無い
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_root")).has_value());
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_child")).has_value());
    const auto child = scene.FindEntity(SampleGuid("child"));
    REQUIRE(child.has_value());

    REQUIRE(applier
                .Apply(scene, Command("SetFields", {{"guid", CHILD},
                                                    {"component", "Transform"},
                                                    {"fields", {{"localPosition[1]", 5.0}, {"localScale.2", 3.0}}}}))
                .has_value());
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{0.0f, 5.0f, 0.0f});
    CHECK(child->Get<SDEngine::Scene::Transform>().local_scale == SDEngine::Vector3{1.0f, 1.0f, 3.0f});

    CHECK(applier
              .Apply(scene,
                     Command("SetFields",
                             {{"guid", CHILD}, {"component", "Transform"}, {"fields", {{"localPosition[3]", 1.0}}}}))
              .error() == SceneError::UnknownField);
    CHECK(
        applier
            .Apply(scene, Command("SetFields",
                                  {{"guid", CHILD}, {"component", "Transform"}, {"fields", {{"localPosition[", 1.0}}}}))
            .error() == SceneError::BadValue);
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{0.0f, 5.0f, 0.0f});
}

TEST_CASE("a Batch applies its commands in order, and keeps going after a failure")
{
    SDEngine::Scene::Scene scene;
    SceneCommandApplier applier;
    REQUIRE(applier.Apply(scene, ParseSample("Batch")).has_value());
    CHECK(scene.GetEntityCount() == 2);
    const auto child = scene.FindEntity(SampleGuid("child"));
    REQUIRE(child.has_value());
    // 作成 → 親子 → 値の順に反映された。
    CHECK(child->Get<SDEngine::Scene::Parent>().parent == SampleGuid("root"));
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{4.0f, 5.0f, 6.0f});

    nlohmann::json batch = {
        {"commands",
         {{{"type", "SetFields"},
           {"body", {{"guid", MISSING}, {"component", "Transform"}, {"fields", nlohmann::json::object()}}}},
          {{"type", "Batch"}, {"body", {{"commands", nlohmann::json::array()}}}},
          {{"type", "SetFields"},
           {"body",
            {{"guid", CHILD},
             {"component", "Transform"},
             {"fields", {{"localPosition", TransformJson({7, 8, 9})["localPosition"]}}}}}}}}};
    const auto result = applier.Apply(scene, Command("Batch", batch));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == SceneError::UnknownEntity);
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{7.0f, 8.0f, 9.0f});
}
