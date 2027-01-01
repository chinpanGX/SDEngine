#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "EditorLink/PlayEntitySender.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/RectTransform.h"

namespace
{
    using SDEngine::Guid;
    using SDEngine::EditorLink::PlayEntitySender;
    using SDEngine::EditorLink::PlayEntityValues;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Light;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::TestGuid;

    constexpr uint32_t ROOT = 1;
    constexpr uint32_t MIDDLE = 2;
    constexpr uint32_t LEAF = 3;
    constexpr uint32_t OTHER = 4;

    // ROOT、MIDDLE、LEAF の順の親子と、根の OTHER。送ったメッセージを控える。
    struct EntityRig
    {
        EntityRig()
            : sender([this](const SDEngine::EditorLink::Envelope& envelope) {
                  const auto message = SDEngine::EditorLink::ReadMessage<PlayEntityValues>(envelope);
                  REQUIRE(message.has_value());
                  this->sent.push_back(*message);
              })
        {
            this->Create(ROOT, 0);
            this->Create(MIDDLE, ROOT);
            this->Create(LEAF, MIDDLE);
            this->Create(OTHER, 0);
        }

        Entity Create(uint32_t id, uint32_t parent)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add<EntityInfo>(EntityInfo{.name = "E" + std::to_string(id)});
            if (!entity.Has<Transform>())
            {
                entity.Add<Transform>(Transform{});
            }
            if (parent != 0)
            {
                REQUIRE(this->scene.SetParent(entity, this->Get(parent), 0).has_value());
            }
            return entity;
        }

        [[nodiscard]] Entity Get(uint32_t id)
        {
            return *this->scene.FindEntity(TestGuid(id));
        }

        // 時刻を進めて、id を 1 つだけ選んだ Update を 1 回呼ぶ。
        bool Tick(uint32_t id, std::chrono::milliseconds step = PlayEntitySender::MIN_INTERVAL)
        {
            this->now += step;
            const std::array<Guid, 1> selection = {TestGuid(id)};
            return this->sender.Update(this->now, this->scene, selection, PlayState::Playing);
        }

        SDEngine::Scene::Scene scene;
        PlayEntitySender::Clock::time_point now{};
        std::vector<PlayEntityValues> sent;
        PlayEntitySender sender;
    };

    [[nodiscard]] nlohmann::json SavedJsonOf(const Entity& entity, std::string_view type_name)
    {
        for (const SDEngine::Scene::ComponentOps& ops : SDEngine::Scene::ComponentRegistry::Get().GetAll())
        {
            if (ops.GetTypeName() == type_name)
            {
                return ops.ToJson(entity);
            }
        }
        return {};
    }
}

TEST_CASE("play entity: the values match the saved form")
{
    EntityRig rig;
    rig.Get(ROOT).Get<Transform>().local_position = {1.0f, 2.0f, 3.0f};
    rig.Get(ROOT).Add<Light>(Light{});

    const auto yaml = SDEngine::Scene::WriteSceneYaml(rig.scene);
    REQUIRE(yaml.has_value());
    SDEngine::Scene::Scene reloaded_scene;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(reloaded_scene, *yaml).has_value());
    const Entity reloaded = *reloaded_scene.FindEntity(TestGuid(ROOT));

    REQUIRE(rig.Tick(ROOT));
    REQUIRE(rig.sent.size() == 1);
    const PlayEntityValues& message = rig.sent[0];
    CHECK(message.entity == TestGuid(ROOT).ToString());
    CHECK(message.ancestors.empty());
    CHECK(message.components.size() == 3);
    for (const std::string_view type_name : {"EntityInfo", "Transform", "Light"})
    {
        CAPTURE(type_name);
        REQUIRE(message.components.contains(type_name));
        CHECK(message.components[type_name] == SavedJsonOf(reloaded, type_name));
    }
    CHECK(message.components["Transform"]["localPosition"] == nlohmann::json::array({1.0, 2.0, 3.0}));
    CHECK_FALSE(message.components.contains("Parent"));
    CHECK_FALSE(message.components.contains("Children"));
    CHECK_FALSE(message.components.contains("EntityGuid"));
}

TEST_CASE("play entity: nothing is sent without a selection")
{
    EntityRig rig;
    REQUIRE(rig.Tick(ROOT));
    rig.sent.clear();

    std::vector<Guid> selection;
    PlayState state = PlayState::Playing;
    SUBCASE("no selection")
    {
    }
    SUBCASE("two selected")
    {
        selection = {TestGuid(ROOT), TestGuid(OTHER)};
    }
    SUBCASE("a missing entity")
    {
        selection = {TestGuid(99)};
    }
    SUBCASE("stopped")
    {
        selection = {TestGuid(ROOT)};
        state = PlayState::Stopped;
    }

    uint64_t allocations = 0;
    for (uint32_t count = 0; count < 100; ++count)
    {
        rig.now += PlayEntitySender::MIN_INTERVAL;
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        const bool is_sent = rig.sender.Update(rig.now, rig.scene, selection, state);
        allocations += SDEngine::Tests::GetThreadAllocationCount() - before;
        CHECK_FALSE(is_sent);
    }
    CHECK(rig.sent.empty());
#ifdef NDEBUG
    CHECK(allocations == 0);
#else
    // Debug は、標準ライブラリの検査用の確保が入るので、数を出すだけにする。
    INFO("allocations: " << allocations);
#endif

    // 選び直すと、値が同じでも送り直す。前に選んだものの控えを、持ち続けていないこと。
    CHECK(rig.Tick(ROOT));
}

TEST_CASE("play entity: an unchanged entity is sent once")
{
    EntityRig rig;
    bool is_touched = false;
    SUBCASE("untouched")
    {
    }
    SUBCASE("written with the same values")
    {
        is_touched = true;
    }

    REQUIRE(rig.Tick(LEAF));
    uint64_t allocations = 0;
    for (uint32_t count = 0; count < 100; ++count)
    {
        if (is_touched)
        {
            static_cast<void>(rig.Get(LEAF).Get<Transform>());
            static_cast<void>(rig.Get(MIDDLE).Get<Transform>());
        }
        rig.now += PlayEntitySender::MIN_INTERVAL;
        const std::array<Guid, 1> selection = {TestGuid(LEAF)};
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        const bool is_sent = rig.sender.Update(rig.now, rig.scene, selection, PlayState::Playing);
        allocations += SDEngine::Tests::GetThreadAllocationCount() - before;
        CHECK_FALSE(is_sent);
    }
    CHECK(rig.sent.size() == 1);
    CHECK(rig.sent[0].ancestors.size() == 2);
    if (!is_touched)
    {
#ifdef NDEBUG
        CHECK(allocations == 0);
#else
        INFO("allocations: " << allocations);
#endif
    }
}

TEST_CASE("play entity: changes wait for the interval")
{
    EntityRig rig;
    REQUIRE(rig.Tick(ROOT));
    std::vector<float> sent_x;
    for (int32_t elapsed = 10; elapsed <= 300; elapsed += 10)
    {
        rig.Get(ROOT).Get<Transform>().local_position.x = static_cast<float>(elapsed);
        if (rig.Tick(ROOT, std::chrono::milliseconds(10)))
        {
            sent_x.push_back(rig.sent.back().components["Transform"]["localPosition"][0].get<float>());
        }
    }
    CHECK(sent_x == std::vector<float>{100.0f, 200.0f, 300.0f});
    CHECK(rig.sent.size() == 4);
}

TEST_CASE("play entity: a new selection is sent at once")
{
    EntityRig rig;
    REQUIRE(rig.Tick(ROOT));
    CHECK(rig.Tick(OTHER, std::chrono::milliseconds(10)));
    REQUIRE(rig.sent.size() == 2);
    CHECK(rig.sent[1].entity == TestGuid(OTHER).ToString());
    CHECK(rig.sent[1].components["EntityInfo"]["name"] == "E4");
}

TEST_CASE("play entity: ancestors carry the values the inspector reads")
{
    // ROOT が Canvas、MIDDLE が Panel、LEAF が Child。
    EntityRig rig;
    rig.Get(ROOT).Add<RectTransform>(RectTransform{});
    rig.Get(ROOT).Add<SDEngine::Scene::Canvas>(SDEngine::Scene::Canvas{});
    rig.Get(ROOT).Add<SDEngine::Scene::CanvasScaler>(SDEngine::Scene::CanvasScaler{});
    rig.Get(MIDDLE).Add<RectTransform>(RectTransform{.size_delta = {400.0f, 200.0f}});
    rig.Get(MIDDLE).Add<Light>(Light{});
    rig.Get(LEAF).Add<RectTransform>(RectTransform{});

    REQUIRE(rig.Tick(LEAF));
    {
        const PlayEntityValues& message = rig.sent.back();
        REQUIRE(message.ancestors.size() == 2);
        CHECK(message.ancestors[0].entity == TestGuid(MIDDLE).ToString());
        CHECK(message.ancestors[1].entity == TestGuid(ROOT).ToString());
        const nlohmann::json& panel = message.ancestors[0].components;
        CHECK(panel.size() == 2);
        CHECK(panel.contains("EntityInfo"));
        REQUIRE(panel.contains("RectTransform"));
        CHECK(panel["RectTransform"]["sizeDelta"] == nlohmann::json::array({400.0, 200.0}));
        CHECK(message.ancestors[1].components.contains("Canvas"));
        CHECK(message.ancestors[1].components.contains("CanvasScaler"));
        CHECK_FALSE(message.ancestors[1].components.contains("Transform"));
    }

    rig.Get(MIDDLE).Get<RectTransform>().size_delta.x = 300.0f;
    REQUIRE(rig.Tick(LEAF));
    CHECK(rig.sent.back().ancestors[0].components["RectTransform"]["sizeDelta"] ==
          nlohmann::json::array({300.0, 200.0}));

    rig.Get(MIDDLE).Get<Transform>().local_position.x = 9.0f;
    CHECK_FALSE(rig.Tick(LEAF));

    REQUIRE(rig.scene.SetParent(rig.Get(LEAF), rig.Get(ROOT), 0).has_value());
    REQUIRE(rig.Tick(LEAF));
    REQUIRE(rig.sent.back().ancestors.size() == 1);
    CHECK(rig.sent.back().ancestors[0].entity == TestGuid(ROOT).ToString());
}
