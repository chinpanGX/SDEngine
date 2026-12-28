#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/SyncTestData.h"
#include "Common/TestData.h"
#include "Common/TestGuid.h"
#include "Core/Hash64.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Scene/DocumentDigest.h"
#include "Scene/SceneDigest.h"
#include "Scene/TestComponents.h"
#include "Scene/Transform.h"
#include "Scene/WorldSwap.h"

namespace
{
    std::unique_ptr<SDEngine::Scene::Scene> LoadSample()
    {
        auto scene = SDEngine::Scene::RebuildFromSceneYaml(SDEngine::Tests::ReadSyncData("digest_scene.scene"));
        REQUIRE(scene.has_value());
        return std::move(*scene);
    }

    std::unique_ptr<SDEngine::Scene::Scene> LoadParticleSample()
    {
        std::ifstream stream(SDEngine::Tests::TestDataPath("Particles/minmax_component.scene"), std::ios::binary);
        REQUIRE(stream);
        std::ostringstream text;
        text << stream.rdbuf();
        auto scene = SDEngine::Scene::RebuildFromSceneYaml(text.str());
        REQUIRE(scene.has_value());
        return std::move(*scene);
    }

    uint64_t ProfileDigest(const std::string& yaml)
    {
        const auto profile = SDEngine::RenderPipeline::ParseVolumeProfile(yaml);
        REQUIRE(profile.has_value());
        return SDEngine::RenderPipeline::ComputeVolumeProfileDigest(*profile);
    }

    std::string HexOf(uint64_t value)
    {
        return SDEngine::FormatHash(value);
    }
}

// C# の SceneDigest と同じ値（Tests/Data/Sync/digest_expected.json は C# のテストが作る）
TEST_CASE("the scene digest equals the value that the C# implementation recorded")
{
    const nlohmann::json expected = SDEngine::Tests::ReadSyncJson("digest_expected.json");
    const auto scene = LoadSample();
    const SDEngine::Scene::SceneDigest digest = SDEngine::Scene::ComputeSceneDigest(*scene);
    CHECK(digest.entity_count == expected["entityCount"].get<uint32_t>());
    CHECK(HexOf(digest.value) == expected["sceneDigest"].get<std::string>());
}

TEST_CASE("the Volume Profile digest equals the value that the C# implementation recorded")
{
    const nlohmann::json expected = SDEngine::Tests::ReadSyncJson("digest_expected.json");
    CHECK(HexOf(ProfileDigest(SDEngine::Tests::ReadSyncData("digest_profile.volumeprofile"))) ==
          expected["profileDigest"].get<std::string>());
}

TEST_CASE("the scene digest with the referenced profile equals the C# value, and a profile change changes it")
{
    const nlohmann::json expected = SDEngine::Tests::ReadSyncJson("digest_expected.json");
    const std::string yaml = SDEngine::Tests::ReadSyncData("digest_profile.volumeprofile");
    const std::string guid = expected["profileGuid"].get<std::string>();
    const auto scene = LoadSample();

    uint64_t profile_digest = ProfileDigest(yaml);
    SDEngine::Scene::DocumentDigestRegistry registry;
    registry.Register("VolumeProfile", [&](std::string_view requested) -> std::optional<uint64_t> {
        return requested == guid ? std::optional<uint64_t>(profile_digest) : std::nullopt;
    });
    const auto with_profile = SDEngine::Scene::ComputeSceneDigest(*scene, &registry);
    CHECK(HexOf(with_profile.value) == expected["sceneDigestWithProfile"].get<std::string>());

    // 同じエンティティで、参照先の Profile の値だけを変える。
    std::string changed = yaml;
    const size_t position = changed.find("m_Value: 0.5");
    REQUIRE(position != std::string::npos);
    changed.replace(position, 12, "m_Value: 0.25");
    profile_digest = ProfileDigest(changed);
    CHECK(SDEngine::Scene::ComputeSceneDigest(*scene, &registry).value != with_profile.value);
}

// C# の SceneDigestTests.GradientAndStruct_MatchTheSharedFile が作ったファイルと比べる。
TEST_CASE("Digest: gradient and struct match")
{
    const auto scene = LoadParticleSample();
    std::ifstream stream(SDEngine::Tests::TestDataPath("Particles/minmax_expected.json"), std::ios::binary);
    REQUIRE(stream);
    const nlohmann::json expected = nlohmann::json::parse(stream);
    const SDEngine::Scene::SceneDigest digest = SDEngine::Scene::ComputeSceneDigest(*scene);
    CHECK(digest.entity_count == expected["entityCount"].get<uint32_t>());
    CHECK(HexOf(digest.value) == expected["sceneDigest"].get<std::string>());
}

TEST_CASE("Digest: every gradient field changes the value")
{
    const auto before = SDEngine::Scene::ComputeSceneDigest(*LoadParticleSample());
    const std::array<void (*)(SDEngine::Gradient&), 5> edits{{
        [](SDEngine::Gradient& ramp) { ramp.mode = SDEngine::GradientMode::Blend; },
        [](SDEngine::Gradient& ramp) { ramp.color_keys[1].time = 0.5f; },
        [](SDEngine::Gradient& ramp) { ramp.color_keys[1].color.b = 0.125f; },
        [](SDEngine::Gradient& ramp) { ramp.alpha_keys[0].time = 0.5f; },
        [](SDEngine::Gradient& ramp) { ramp.alpha_keys[0].alpha = 0.75f; },
    }};
    for (size_t index = 0; index < edits.size(); ++index)
    {
        CAPTURE(index);
        const auto scene = LoadParticleSample();
        const auto entity = scene->FindEntity(*SDEngine::Guid::Parse("c3c3c3c3c3c3c3c3c3c3c3c3c3c3c301"));
        REQUIRE(entity);
        edits[index](entity->Get<TestParticleValues>().ramp);
        CHECK_FALSE(before == SDEngine::Scene::ComputeSceneDigest(*scene));
    }
}

TEST_CASE("the digest changes with a field value, and does not change when the scene is rebuilt")
{
    const auto first = LoadSample();
    const auto second = LoadSample();
    const auto before = SDEngine::Scene::ComputeSceneDigest(*first);
    CHECK(before == SDEngine::Scene::ComputeSceneDigest(*second));

    first->ForEach<SDEngine::Scene::Transform>(
        [](SDEngine::Scene::Entity entity) { entity.Get<SDEngine::Scene::Transform>().local_position.x += 1.0f; });
    CHECK_FALSE(before == SDEngine::Scene::ComputeSceneDigest(*first));
}

// 変わったエンティティだけ計算し直す控え。結果は、控え無しで計算した値と同じ。
TEST_CASE("the digest cache recomputes only the changed entities and matches the uncached value")
{
    const auto scene = LoadSample();
    SDEngine::Scene::SceneDigestCache cache;
    const auto first = SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache);
    CHECK(first == SDEngine::Scene::ComputeSceneDigest(*scene));
    CHECK(cache.GetRecomputedCount() == first.entity_count);

    // 何も変えなければ、1 つも計算し直さない。
    CHECK(SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache) == first);
    CHECK(cache.GetRecomputedCount() == 0);

    // Transform を持つエンティティを 1 つ書き換えると、その 1 つだけ計算し直す。
    bool changed = false;
    scene->ForEach<SDEngine::Scene::Transform>([&changed](SDEngine::Scene::Entity entity) {
        if (!changed)
        {
            entity.Get<SDEngine::Scene::Transform>().local_position.x += 1.0f;
            changed = true;
        }
    });
    const auto moved = SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache);
    CHECK(cache.GetRecomputedCount() == 1);
    CHECK_FALSE(moved == first);
    CHECK(moved == SDEngine::Scene::ComputeSceneDigest(*scene));

    // エンティティの追加と削除も、控え無しの値と同じになる。
    auto added = scene->CreateEntity(SDEngine::Tests::TestGuid(900));
    REQUIRE(added.has_value());
    added->Add(SDEngine::Scene::Transform{});
    const auto with_added = SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache);
    CHECK(with_added.entity_count == first.entity_count + 1);
    CHECK(with_added == SDEngine::Scene::ComputeSceneDigest(*scene));
    scene->DestroyEntity(*added);
    CHECK(SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache) == moved);
}

TEST_CASE("the digest cache follows reparenting and a different scene")
{
    const auto scene = LoadSample();
    SDEngine::Scene::SceneDigestCache cache;
    static_cast<void>(SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache));

    auto first = scene->CreateEntity(SDEngine::Tests::TestGuid(901));
    auto second = scene->CreateEntity(SDEngine::Tests::TestGuid(902));
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache) == SDEngine::Scene::ComputeSceneDigest(*scene));
    REQUIRE(scene->SetParent(*second, *first, 0).has_value());
    CHECK(SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache) == SDEngine::Scene::ComputeSceneDigest(*scene));
    scene->MoveToRoot(*second, 0);
    CHECK(SDEngine::Scene::ComputeSceneDigest(*scene, nullptr, &cache) == SDEngine::Scene::ComputeSceneDigest(*scene));

    // 別の Scene に同じ控えを使っても、その Scene の値になる。
    const auto other = LoadSample();
    CHECK(SDEngine::Scene::ComputeSceneDigest(*other, nullptr, &cache) == SDEngine::Scene::ComputeSceneDigest(*other));
}

// 実装で確かめること: 数百エンティティで digest の計算時間を測って記録する。
// 1 ms を超えたら、エンティティごとのハッシュをキャッシュする。値は暫定。合否は大きく外れたときだけ見る。
// 控え無し（全部計算）、控え有りで何も変えない、控え有りで 1 つだけ変える、の 3 つを測る。
TEST_CASE("the digest of five hundred entities is computed in a recorded time")
{
    SDEngine::Scene::Scene scene;
    for (uint32_t index = 1; index <= 500; ++index)
    {
        auto entity = scene.CreateEntity(SDEngine::Tests::TestGuid(index));
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::Transform{});
    }
    const auto measure = [&scene](SDEngine::Scene::SceneDigestCache* cache, bool change_one) {
        double worst_ms = 0.0;
        for (uint32_t repeat = 0; repeat < 5; ++repeat)
        {
            if (change_one)
            {
                scene.FindEntity(SDEngine::Tests::TestGuid(1 + repeat))
                    ->Get<SDEngine::Scene::Transform>()
                    .local_position.x += 1.0f;
            }
            const auto start = std::chrono::steady_clock::now();
            const auto digest = SDEngine::Scene::ComputeSceneDigest(scene, nullptr, cache);
            const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
            worst_ms = std::max(worst_ms, elapsed.count());
            CHECK(digest.entity_count == 500);
        }
        return worst_ms;
    };

    static_cast<void>(SDEngine::Scene::ComputeSceneDigest(scene));
    const double uncached_ms = measure(nullptr, false);
    SDEngine::Scene::SceneDigestCache cache;
    static_cast<void>(SDEngine::Scene::ComputeSceneDigest(scene, nullptr, &cache));
    const double unchanged_ms = measure(&cache, false);
    const double one_changed_ms = measure(&cache, true);
    MESSAGE("digest 500 entities worst of 5: uncached " << uncached_ms << " ms, cached unchanged " << unchanged_ms
                                                        << " ms, cached one changed " << one_changed_ms << " ms");
    std::cout << "[measure] digest 500 entities worst of 5: uncached " << uncached_ms << " ms, cached unchanged "
              << unchanged_ms << " ms, cached one changed " << one_changed_ms << " ms\n";
    // Debug は最適化が無く、全部を計算すると 100 ms を超える。そのため、Debug だけ上限を広げる。
    const double uncached_limit_ms = SDEngine::IS_DEBUG ? 200.0 : 100.0;
    CHECK(uncached_ms < uncached_limit_ms);
    CHECK(unchanged_ms < 100.0);
    CHECK(one_changed_ms < 100.0);
}
