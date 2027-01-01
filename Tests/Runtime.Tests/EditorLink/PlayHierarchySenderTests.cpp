#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "EditorLink/PlayHierarchySender.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/Hierarchy.h"
#include "Scene/Light.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManagerTestScene.h"

namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::Vector3;
    using SDEngine::EditorLink::PlayEntityItem;
    using SDEngine::EditorLink::PlayHierarchy;
    using SDEngine::EditorLink::PlayHierarchySender;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::LoadSceneMode;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::SceneInfo;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::TestGuid;

    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr uint32_t A1 = 101;
    constexpr uint32_t A2 = 102;
    constexpr uint32_t A3 = 103;
    constexpr uint32_t B1 = 201;
    constexpr uint32_t B2 = 202;
    constexpr uint32_t C1 = 301;
    constexpr int32_t PERSISTENT = -1;

    constexpr std::string_view BOX_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    constexpr std::string_view BOX_PREFAB_YAML = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
                                                 "--- !u!1 &100\n"
                                                 "GameObject:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_EntityGuid: 00000000000000010000000000000064\n"
                                                 "  m_Name: \"Box\"\n"
                                                 "  m_IsActive: 1\n"
                                                 "  m_TagString: \"Untagged\"\n"
                                                 "  m_Layer: 0\n"
                                                 "  m_StaticEditorFlags: 0\n"
                                                 "  m_Component:\n"
                                                 "  - component: {fileID: 500}\n"
                                                 "--- !u!4 &500\n"
                                                 "Transform:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_GameObject: {fileID: 100}\n"
                                                 "  m_LocalPosition: {x: 0, y: 0, z: 0}\n"
                                                 "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                                 "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                                                 "  m_Father: {fileID: 0}\n";

    [[nodiscard]] std::string IdOf(uint32_t id)
    {
        return TestGuid(id).ToString();
    }

    // A から再生を始めた Scene と、送ったメッセージの控え。
    struct Rig
    {
        Rig()
            : sender([this](const SDEngine::EditorLink::Envelope& envelope) {
                  const auto message = SDEngine::EditorLink::ReadMessage<PlayHierarchy>(envelope);
                  REQUIRE(message.has_value());
                  this->sent.push_back(*message);
                  this->sizes.push_back(envelope.ToJson().size());
              })
        {
            this->fixture.AddDefaultScenes();
            const std::array<SwitchEntity, 1> scene_c = {{{.id = C1, .name = "C1"}}};
            this->fixture.AddScene("C", MakeSceneYaml(scene_c));
            this->fixture.sources.prefabs = [](std::string_view guid) -> std::optional<std::string> {
                return guid == BOX_GUID ? std::optional<std::string>(std::string(BOX_PREFAB_YAML)) : std::nullopt;
            };
            this->fixture.Start("A");
        }

        // 時刻を進めて、Update を 1 回呼ぶ。
        bool Tick(PlayState state = PlayState::Playing,
                  std::chrono::milliseconds step = PlayHierarchySender::MIN_INTERVAL)
        {
            this->now += step;
            return this->sender.Update(this->now, this->fixture.scene, this->fixture.manager, state);
        }

        // 1 フレームだけ、Simulation の段で call を呼ぶ。
        void RunWith(std::function<void(SystemContext&)> call)
        {
            this->fixture.on_stage[SIMULATION] = std::move(call);
            this->fixture.RunFrame();
            this->fixture.on_stage[SIMULATION] = {};
        }

        // done が真になるまで、フレームを進める。
        void RunUntil(const std::function<bool()>& is_done)
        {
            REQUIRE(SDEngine::Tests::WaitUntil([&]() {
                this->fixture.RunFrame();
                return is_done();
            }));
        }

        [[nodiscard]] SDEngine::Scene::Entity Get(uint32_t id)
        {
            return *this->fixture.scene.FindEntity(TestGuid(id));
        }

        // 親の無い、名前だけのエンティティを足す。
        SDEngine::Scene::Entity Create(uint32_t id)
        {
            SDEngine::Scene::Entity entity = *this->fixture.scene.CreateEntity(TestGuid(id));
            entity.Add<EntityInfo>(EntityInfo{.name = "E" + std::to_string(id)});
            return entity;
        }

        // Box を Instantiate して、作り終えるまで進める。
        Guid Spawn(const Guid& parent = {})
        {
            Guid spawned;
            this->RunWith([&](SystemContext& context) {
                spawned = context.scene.Instantiate(*Guid::Parse(BOX_GUID), Vector3{}, {}, parent);
            });
            REQUIRE(this->fixture.scene.FindEntity(spawned).has_value());
            return spawned;
        }

        // name を足して、読み終えるまで進める。
        void AddLoaded(std::string name)
        {
            const uint32_t before = this->fixture.scene.GetEntityCount();
            this->RunWith(
                [&](SystemContext& context) { context.scene_manager->LoadScene(name, LoadSceneMode::Additive); });
            this->RunUntil([&]() { return this->fixture.scene.GetEntityCount() > before; });
        }

        [[nodiscard]] const PlayHierarchy& Last() const
        {
            REQUIRE_FALSE(this->sent.empty());
            return this->sent.back();
        }

        SceneSwitchFixture fixture;
        std::vector<PlayHierarchy> sent;
        std::vector<size_t> sizes;
        PlayHierarchySender sender;
        PlayHierarchySender::Clock::time_point now{};
    };

    [[nodiscard]] const PlayEntityItem* Find(const PlayHierarchy& message, const std::string& id)
    {
        const auto found =
            std::ranges::find_if(message.entities, [&](const PlayEntityItem& item) { return item.id == id; });
        return found == message.entities.end() ? nullptr : &*found;
    }

    [[nodiscard]] std::vector<std::string> IdsOf(const PlayHierarchy& message)
    {
        std::vector<std::string> ids;
        for (const PlayEntityItem& item : message.entities)
        {
            ids.push_back(item.id);
        }
        return ids;
    }

    [[nodiscard]] std::vector<std::string> SceneNamesOf(const PlayHierarchy& message)
    {
        std::vector<std::string> names;
        for (const auto& scene : message.scenes)
        {
            names.push_back(scene.name);
        }
        return names;
    }

    using FlatRow = std::tuple<std::string, std::string, std::string>;

    // Scene を深さ優先でたどった、GUID、親、名前の並び。
    [[nodiscard]] std::vector<FlatRow> Flatten(SDEngine::Scene::Scene& scene)
    {
        std::vector<FlatRow> rows;
        const std::function<void(const Guid&, const std::string&)> visit = [&](const Guid& id,
                                                                               const std::string& parent) {
            const SDEngine::Scene::Entity entity = *scene.FindEntity(id);
            rows.emplace_back(id.ToString(), parent, entity.Read<EntityInfo>().name);
            if (entity.Has<SDEngine::Scene::Children>())
            {
                for (const Guid& child : entity.Read<SDEngine::Scene::Children>().children)
                {
                    visit(child, id.ToString());
                }
            }
        };
        for (const Guid& root : scene.GetRootGuids())
        {
            visit(root, "");
        }
        return rows;
    }

    // 受ける側と同じ順で反映する、控えの木。
    struct Mirror
    {
        void Detach(const std::string& id)
        {
            std::erase(this->children[this->parents.at(id)], id);
        }

        void Remove(const std::string& id)
        {
            const std::vector<std::string> below = this->children[id];
            for (const std::string& child : below)
            {
                this->Remove(child);
            }
            this->Detach(id);
            this->children.erase(id);
            this->parents.erase(id);
            this->names.erase(id);
        }

        void Apply(const PlayHierarchy& message)
        {
            if (message.reset)
            {
                *this = {};
            }
            for (const PlayEntityItem& item : message.entities)
            {
                if (this->parents.contains(item.id))
                {
                    this->Detach(item.id);
                    this->parents[item.id] = "";
                    this->children[""].push_back(item.id);
                }
            }
            for (const std::string& id : message.removed)
            {
                REQUIRE(this->parents.contains(id));
                this->Remove(id);
            }
            for (const PlayEntityItem& item : message.entities)
            {
                const bool has_parent = item.parent.empty() || this->parents.contains(item.parent);
                REQUIRE(has_parent);
                if (this->parents.contains(item.id))
                {
                    this->Detach(item.id);
                }
                std::vector<std::string>& siblings = this->children[item.parent];
                REQUIRE(static_cast<size_t>(item.index) <= siblings.size());
                siblings.insert(siblings.begin() + item.index, item.id);
                this->parents[item.id] = item.parent;
                this->names[item.id] = item.name;
            }
        }

        void Collect(const std::string& parent, std::vector<FlatRow>& rows)
        {
            for (const std::string& id : this->children[parent])
            {
                rows.emplace_back(id, parent, this->names.at(id));
                this->Collect(id, rows);
            }
        }

        std::map<std::string, std::vector<std::string>> children;
        std::map<std::string, std::string> parents;
        std::map<std::string, std::string> names;
    };
}

TEST_CASE("play hierarchy: the first update sends everything")
{
    Rig rig;
    REQUIRE(rig.Tick());

    REQUIRE(rig.sent.size() == 1);
    const PlayHierarchy& message = rig.sent[0];
    CHECK(message.reset);
    CHECK_FALSE(message.more);
    CHECK(message.removed.empty());
    REQUIRE(message.scenes.size() == 1);
    CHECK(message.scenes[0].name == "A");
    CHECK(message.scenes[0].handle == 0);
    CHECK(message.scenes[0].is_loaded);
    CHECK(message.scenes[0].is_active);
    // 親が先。
    CHECK(IdsOf(message) == std::vector<std::string>{IdOf(A1), IdOf(A3), IdOf(A2)});
    CHECK(message.entities[0].parent.empty());
    CHECK(message.entities[0].name == "A1");
    CHECK(message.entities[0].components == std::vector<std::string>{"Transform"});
    CHECK(message.entities[1].parent == IdOf(A1));
    CHECK(message.entities[2].index == 1);
}

TEST_CASE("play hierarchy: creating sends only the new entities")
{
    Rig rig;
    REQUIRE(rig.Tick());
    const Guid box = rig.Spawn();
    const Guid child = rig.Spawn(box);

    REQUIRE(rig.Tick());
    const PlayHierarchy& message = rig.Last();
    CHECK_FALSE(message.reset);
    CHECK(message.removed.empty());
    CHECK(IdsOf(message) == std::vector<std::string>{box.ToString(), child.ToString()});
    CHECK(message.entities[0].index == 2);
    CHECK(message.entities[1].parent == box.ToString());
}

TEST_CASE("play hierarchy: destroying sends only the top")
{
    Rig rig;
    REQUIRE(rig.Tick());
    rig.RunWith([](SystemContext& context) { context.scene.Destroy(TestGuid(A1)); });
    REQUIRE_FALSE(rig.fixture.scene.FindEntity(TestGuid(A3)).has_value());

    REQUIRE(rig.Tick());
    CHECK(rig.Last().removed == std::vector<std::string>{IdOf(A1)});
    CHECK(rig.Last().entities.empty());
    CHECK_FALSE(rig.Last().reset);
}

TEST_CASE("play hierarchy: reparenting sends the moved entity")
{
    Rig rig;
    REQUIRE(rig.Tick());
    REQUIRE(rig.fixture.scene.SetParent(rig.Get(A3), rig.Get(A2), 0).has_value());

    REQUIRE(rig.Tick());
    const PlayHierarchy& message = rig.Last();
    CHECK(message.removed.empty());
    REQUIRE(IdsOf(message) == std::vector<std::string>{IdOf(A3)});
    CHECK(message.entities[0].parent == IdOf(A2));
    CHECK(message.entities[0].index == 0);
}

TEST_CASE("play hierarchy: renaming sends the renamed entity")
{
    Rig rig;
    REQUIRE(rig.Tick());
    SUBCASE("name")
    {
        rig.Get(A2).Get<EntityInfo>().name = "Renamed";
        REQUIRE(rig.Tick());
        REQUIRE(IdsOf(rig.Last()) == std::vector<std::string>{IdOf(A2)});
        CHECK(rig.Last().entities[0].name == "Renamed");
    }
    SUBCASE("active")
    {
        rig.Get(A2).Get<EntityInfo>().is_active = false;
        REQUIRE(rig.Tick());
        REQUIRE(IdsOf(rig.Last()) == std::vector<std::string>{IdOf(A2)});
        CHECK_FALSE(rig.Last().entities[0].is_active);
    }
    SUBCASE("component")
    {
        rig.Get(A2).Add<SDEngine::Scene::Light>(SDEngine::Scene::Light{});
        REQUIRE(rig.Tick());
        REQUIRE(IdsOf(rig.Last()) == std::vector<std::string>{IdOf(A2)});
        CHECK(rig.Last().entities[0].components == std::vector<std::string>{"Light", "Transform"});
    }
    CHECK(rig.Last().removed.empty());
    CHECK(rig.Last().entities[0].index == 1);
}

TEST_CASE("play hierarchy: a switch replaces the scene")
{
    Rig rig;
    REQUIRE(rig.Tick());
    rig.RunWith([](SystemContext& context) { context.scene_manager->LoadScene("B"); });
    rig.RunUntil([&]() { return rig.fixture.scene.FindEntity(TestGuid(B1)).has_value(); });

    REQUIRE(rig.Tick());
    const PlayHierarchy& message = rig.Last();
    CHECK(message.removed == std::vector<std::string>{IdOf(A1), IdOf(A2)});
    CHECK(IdsOf(message) == std::vector<std::string>{IdOf(B1), IdOf(B2)});
    CHECK(SceneNamesOf(message) == std::vector<std::string>{"B"});
    CHECK(message.entities[0].scene == message.scenes[0].handle);
}

TEST_CASE("play hierarchy: moving one root sends one entity")
{
    Rig rig;
    rig.Create(111);
    rig.Create(112);
    rig.Create(113);
    REQUIRE(rig.Tick());
    SUBCASE("the last root to the front")
    {
        rig.fixture.scene.MoveToRoot(rig.Get(113), 0);
        REQUIRE(rig.Tick());
        REQUIRE(IdsOf(rig.Last()) == std::vector<std::string>{IdOf(113)});
        CHECK(rig.Last().entities[0].index == 0);
    }
    SUBCASE("the first root to the back")
    {
        rig.fixture.scene.MoveToRoot(rig.Get(A1), 99);
        REQUIRE(rig.Tick());
        // 子の A3 は、親も兄弟の中の位置も同じなので送らない。
        REQUIRE(IdsOf(rig.Last()) == std::vector<std::string>{IdOf(A1)});
        CHECK(rig.Last().entities[0].index == 4);
    }
    CHECK(rig.Last().removed.empty());
}

TEST_CASE("play hierarchy: keeping the first root sends only its subtree")
{
    Rig rig;
    rig.Spawn();
    REQUIRE(rig.Tick());
    rig.fixture.manager.DontDestroyOnLoad(rig.Get(A1));

    REQUIRE(rig.Tick());
    const PlayHierarchy& message = rig.Last();
    CHECK(message.removed.empty());
    REQUIRE(IdsOf(message) == std::vector<std::string>{IdOf(A1), IdOf(A3)});
    CHECK(message.entities[0].scene == PERSISTENT);
    CHECK(message.entities[0].index == 2);
    CHECK(message.entities[1].scene == PERSISTENT);
    REQUIRE(message.scenes.size() == 2);
    CHECK(message.scenes[1].handle == PERSISTENT);
    CHECK(message.scenes[1].name == "DontDestroyOnLoad");
    CHECK_FALSE(message.scenes[1].is_active);
}

TEST_CASE("play hierarchy: added scenes and kept entities get their own headers")
{
    Rig rig;
    // 再生が始まる（最初のフレーム）までは、残す依頼を受けない。
    rig.fixture.RunFrame();
    rig.fixture.manager.DontDestroyOnLoad(rig.Get(A1));
    rig.AddLoaded("B");
    REQUIRE(rig.Tick());

    const PlayHierarchy& first = rig.Last();
    CHECK(SceneNamesOf(first) == std::vector<std::string>{"A", "B", "DontDestroyOnLoad"});
    REQUIRE(first.scenes.size() == 3);
    CHECK(first.scenes[2].handle == PERSISTENT);
    // 根は、見出しの順に A2、B1、A1。
    CHECK(IdsOf(first) == std::vector<std::string>{IdOf(A2), IdOf(B1), IdOf(B2), IdOf(A1), IdOf(A3)});
    CHECK(Find(first, IdOf(A2))->scene == first.scenes[0].handle);
    CHECK(Find(first, IdOf(A2))->index == 0);
    CHECK(Find(first, IdOf(B1))->scene == first.scenes[1].handle);
    CHECK(Find(first, IdOf(B1))->index == 1);
    CHECK(Find(first, IdOf(A1))->scene == PERSISTENT);
    CHECK(Find(first, IdOf(A1))->index == 2);

    rig.RunWith([](SystemContext& context) { context.scene.Destroy(TestGuid(A1)); });
    REQUIRE(rig.Tick());
    CHECK(SceneNamesOf(rig.Last()) == std::vector<std::string>{"A", "B"});
    CHECK(rig.Last().removed == std::vector<std::string>{IdOf(A1)});
}

TEST_CASE("play hierarchy: changing the active scene updates only the headers")
{
    Rig rig;
    rig.AddLoaded("B");
    REQUIRE(rig.Tick());
    bool has_changed = false;
    rig.RunWith([&](SystemContext& context) {
        const SceneInfo target = *context.scene_manager->GetSceneAt(1);
        has_changed = context.scene_manager->SetActiveScene(context.scene, target);
    });
    REQUIRE(has_changed);

    REQUIRE(rig.Tick());
    REQUIRE(rig.sent.size() == 2);
    const PlayHierarchy& message = rig.Last();
    CHECK(SceneNamesOf(message) == std::vector<std::string>{"A", "B"});
    CHECK_FALSE(message.scenes[0].is_active);
    CHECK(message.scenes[1].is_active);
    CHECK(message.entities.empty());
    CHECK(message.removed.empty());
    CHECK_FALSE(message.reset);
}

TEST_CASE("play hierarchy: scenes that are not loaded are marked")
{
    Rig rig;
    std::shared_ptr<SDEngine::Scene::SceneLoadOperation> operation;
    bool closes_c = false;
    LoadSceneMode mode = LoadSceneMode::Additive;
    SUBCASE("additive")
    {
    }
    SUBCASE("single")
    {
        mode = LoadSceneMode::Single;
    }
    SUBCASE("closing another scene")
    {
        rig.AddLoaded("C");
        closes_c = true;
    }
    REQUIRE(rig.Tick());
    rig.RunWith([&](SystemContext& context) {
        operation = context.scene_manager->LoadSceneAsync("B", mode);
        REQUIRE(operation != nullptr);
        operation->SetSceneActivationAllowed(false);
        if (closes_c)
        {
            const SceneInfo target = *context.scene_manager->GetSceneAt(1);
            context.scene_manager->UnloadSceneAsync(context.scene, target);
        }
    });

    REQUIRE(rig.Tick());
    const PlayHierarchy waiting = rig.Last();
    REQUIRE(waiting.scenes.size() == (closes_c ? 3 : 2));
    CHECK(waiting.scenes[0].name == "A");
    CHECK(waiting.scenes[0].is_loaded);
    CHECK(waiting.scenes.back().name == "B");
    CHECK_FALSE(waiting.scenes.back().is_loaded);
    if (closes_c)
    {
        CHECK(waiting.scenes[1].name == "C");
        CHECK_FALSE(waiting.scenes[1].is_loaded);
    }

    operation->SetSceneActivationAllowed(true);
    rig.RunUntil([&]() { return operation->IsDone(); });
    REQUIRE(rig.Tick());
    CHECK(rig.Last().scenes.back().name == "B");
    CHECK(rig.Last().scenes.back().is_loaded);
}

TEST_CASE("play hierarchy: a created root comes last in the active scene")
{
    Rig rig;
    rig.AddLoaded("B");
    REQUIRE(rig.Tick());
    const Guid box = rig.Spawn();

    REQUIRE(rig.Tick());
    const PlayHierarchy& message = rig.Last();
    REQUIRE(IdsOf(message) == std::vector<std::string>{box.ToString()});
    CHECK(message.entities[0].scene == message.scenes[0].handle);
    CHECK(message.scenes[0].name == "A");
    // A の根は A1、A2。その次に入る。
    CHECK(message.entities[0].index == 2);
}

TEST_CASE("play hierarchy: a steady frame sends nothing and does not allocate")
{
    Rig rig;
    REQUIRE(rig.Tick());
    uint64_t allocations = 0;
    bool has_sent = false;
    for (int32_t step = 0; step < 100; ++step)
    {
        rig.Get(A1).Get<SDEngine::Scene::Transform>().local_position.x += 1.0f;
        rig.now += PlayHierarchySender::MIN_INTERVAL;
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        const bool is_sent = rig.sender.Update(rig.now, rig.fixture.scene, rig.fixture.manager, PlayState::Playing);
        allocations += SDEngine::Tests::GetThreadAllocationCount() - before;
        has_sent = has_sent || is_sent;
    }
    CHECK_FALSE(has_sent);
    CHECK(rig.sent.size() == 1);
#ifdef NDEBUG
    CHECK(allocations == 0);
#else
    // Debug は、標準ライブラリの検査用の確保が入るので、数を出すだけにする。
    MESSAGE("Update の 100 回のヒープ確保: " << allocations);
#endif
}

TEST_CASE("play hierarchy: changes wait for the interval")
{
    Rig rig;
    REQUIRE(rig.Tick());
    for (uint32_t step = 0; step < 9; ++step)
    {
        rig.Create(400 + step);
        CHECK_FALSE(rig.Tick(PlayState::Playing, std::chrono::milliseconds(10)));
    }
    rig.Create(409);
    CHECK(rig.Tick(PlayState::Playing, std::chrono::milliseconds(10)));

    REQUIRE(rig.sent.size() == 2);
    CHECK(rig.Last().entities.size() == 10);
}

TEST_CASE("play hierarchy: paused sends and stopped resets")
{
    Rig rig;
    REQUIRE(rig.Tick());
    SUBCASE("paused")
    {
        rig.Get(A2).Get<EntityInfo>().name = "Paused";
        CHECK(rig.Tick(PlayState::Paused));
        REQUIRE(rig.sent.size() == 2);
        CHECK_FALSE(rig.Last().reset);
        CHECK(IdsOf(rig.Last()) == std::vector<std::string>{IdOf(A2)});
    }
    SUBCASE("stopped")
    {
        rig.Get(A2).Get<EntityInfo>().name = "Stopped";
        CHECK_FALSE(rig.Tick(PlayState::Stopped));
        CHECK_FALSE(rig.Tick(PlayState::Stopped));
        CHECK(rig.sent.size() == 1);
        // 止めた直後でも、次の再生の最初の 1 回はすぐ送る。
        CHECK(rig.Tick(PlayState::Playing, std::chrono::milliseconds(1)));
        REQUIRE(rig.sent.size() == 2);
        CHECK(rig.Last().reset);
        CHECK(rig.Last().entities.size() == 3);
    }
}

TEST_CASE("play hierarchy: overlapping changes rebuild the same tree")
{
    Rig rig;
    SDEngine::Scene::Scene& scene = rig.fixture.scene;
    std::mt19937 random(1);
    uint32_t next_id = 1000;
    const auto pick = [&](uint32_t count) { return static_cast<uint32_t>(random() % count); };
    const auto pick_entity = [&]() {
        const std::vector<FlatRow> rows = Flatten(scene);
        return *scene.FindEntity(*Guid::Parse(std::get<0>(rows[pick(static_cast<uint32_t>(rows.size()))])));
    };
    // parent が、child か child の子孫か。
    const auto is_below = [&](SDEngine::Scene::Entity parent, const SDEngine::Scene::Entity& child) {
        while (true)
        {
            if (parent.GetGuid() == child.GetGuid())
            {
                return true;
            }
            if (!parent.Has<SDEngine::Scene::Parent>())
            {
                return false;
            }
            parent = *scene.FindEntity(parent.Read<SDEngine::Scene::Parent>().parent);
        }
    };
    // 根を 5 つ、子を 10 個にする。
    for (uint32_t count = 0; count < 3; ++count)
    {
        rig.Create(next_id++);
    }
    for (uint32_t count = 0; count < 9; ++count)
    {
        const SDEngine::Scene::Entity parent = pick_entity();
        REQUIRE(scene.SetParent(rig.Create(next_id++), parent, 0).has_value());
    }
    REQUIRE(scene.GetRootGuids().size() == 5);
    REQUIRE(scene.GetEntityCount() == 15);

    Mirror mirror;
    size_t applied = 0;
    for (int32_t round = 0; round < 200; ++round)
    {
        CAPTURE(round);
        const uint32_t operation_count = round == 0 ? 0 : 1 + pick(5);
        for (uint32_t operation = 0; operation < operation_count; ++operation)
        {
            // 全部を消したあとは、作るだけにする。
            switch (scene.GetEntityCount() == 0 ? 0 : pick(5))
            {
            case 0:
                rig.Create(next_id++);
                break;
            case 1:
                if (scene.GetEntityCount() > 1)
                {
                    scene.DestroyEntity(pick_entity());
                }
                break;
            case 2: {
                const SDEngine::Scene::Entity child = pick_entity();
                const SDEngine::Scene::Entity parent = pick_entity();
                if (!is_below(parent, child))
                {
                    REQUIRE(scene.SetParent(child, parent, pick(4)).has_value());
                }
                break;
            }
            case 3:
                scene.MoveToRoot(pick_entity(), pick(6));
                break;
            default:
                pick_entity().Get<EntityInfo>().name = "N" + std::to_string(next_id++);
                break;
            }
        }
        rig.Tick();
        for (; applied < rig.sent.size(); ++applied)
        {
            mirror.Apply(rig.sent[applied]);
        }
        std::vector<FlatRow> rebuilt;
        mirror.Collect("", rebuilt);
        REQUIRE(rebuilt == Flatten(scene));
    }
    // 全部を送り直していないこと。
    CHECK(std::ranges::count_if(rig.sent, [](const PlayHierarchy& message) { return message.reset; }) == 1);
}

TEST_CASE("play hierarchy: a large scene is split")
{
    Rig rig;
    constexpr uint32_t TOTAL = 10000;
    SDEngine::Scene::Entity parent = rig.Get(A2);
    for (uint32_t id = 0; rig.fixture.scene.GetEntityCount() < TOTAL; ++id)
    {
        SDEngine::Scene::Entity entity = rig.Create(10000 + id);
        entity.Add<SDEngine::Scene::Transform>(SDEngine::Scene::Transform{});
        if (id % 10 == 0)
        {
            parent = entity;
        }
        else
        {
            REQUIRE(rig.fixture.scene.SetParent(entity, parent, 0).has_value());
        }
    }

    REQUIRE(rig.Tick());
    REQUIRE(rig.sent.size() == 3);
    size_t entity_count = 0;
    for (size_t part = 0; part < rig.sent.size(); ++part)
    {
        CAPTURE(part);
        CHECK(rig.sent[part].more == (part + 1 < rig.sent.size()));
        CHECK(rig.sent[part].reset == (part == 0));
        CHECK(rig.sent[part].removed.empty());
        CHECK(rig.sent[part].scenes.size() == 1);
        CHECK(rig.sizes[part] < SDEngine::EditorLink::MAX_FRAME_BODY_BYTES);
        CHECK(rig.sent[part].entities.size() <= PlayHierarchySender::MAX_ENTITIES_PER_MESSAGE);
        entity_count += rig.sent[part].entities.size();
    }
    CHECK(entity_count == TOTAL);

    rig.now += PlayHierarchySender::MIN_INTERVAL;
    const auto before = std::chrono::steady_clock::now();
    const bool is_sent = rig.sender.Update(rig.now, rig.fixture.scene, rig.fixture.manager, PlayState::Playing);
    const auto elapsed = std::chrono::steady_clock::now() - before;
    CHECK_FALSE(is_sent);
    MESSAGE("1 万エンティティの、変わらない 1 回の比べ: "
            << std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()
            << " us。最初の送り: " << rig.sizes[0] + rig.sizes[1] + rig.sizes[2] << " バイト");
}
