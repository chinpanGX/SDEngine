#include <array>
#include <deque>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/VolumeTestComponents.h"
#include "Runtime/VolumeInputBuilder.h"
#include "Scene/EntityInfo.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/Volume.h"

using SDEngine::Tests::TestGuid;

namespace
{
    // path から Profile を返す表。
    class ProfileTable
    {
      public:
        SDEngine::RenderPipeline::VolumeProfile& Add(std::string path)
        {
            this->paths.push_back(std::move(path));
            this->profiles.emplace_back();
            return this->profiles.back();
        }

        [[nodiscard]] const SDEngine::RenderPipeline::VolumeProfile* Find(std::string_view path) const
        {
            for (const auto& [index, known] : std::views::enumerate(this->paths))
            {
                if (known == path)
                {
                    return &this->profiles[static_cast<uint32_t>(index)];
                }
            }
            return nullptr;
        }

      private:
        std::vector<std::string> paths;
        std::deque<SDEngine::RenderPipeline::VolumeProfile> profiles;
    };
}

// Runtime.exe が、ECS の Volume を VolumeManager が読む入力にする（FR-VOL-01）
TEST_CASE("BuildVolumeInputs copies the Volume, the Layer, the active flag and the world matrix")
{
    SDEngine::Scene::Scene scene;
    auto entity = *scene.CreateEntity(TestGuid(1));
    SDEngine::Scene::Volume volume;
    volume.mode = SDEngine::Scene::VolumeMode::Local;
    volume.shape = SDEngine::Scene::VolumeShape::Sphere;
    volume.blend_distance = 2.0f;
    volume.weight = 0.5f;
    volume.priority = 3.0f;
    volume.profile = "a.volumeprofile";
    volume.center = {1.0f, 2.0f, 3.0f};
    volume.radius = 4.0f;
    entity.Add(volume);
    SDEngine::Scene::EntityInfo info;
    info.layer = 7;
    entity.Add(info);
    SDEngine::Scene::Transform transform;
    transform.local_position = {10.0f, 0.0f, 0.0f};
    transform.local_scale = {2.0f, 2.0f, 2.0f};
    entity.Add(transform);
    SDEngine::Scene::UpdateTransforms(scene);

    ProfileTable profiles;
    const auto& profile = profiles.Add("a.volumeprofile");
    SDEngine::VolumeInputBuilder builder;
    std::vector<SDEngine::RenderPipeline::VolumeInput> inputs;
    builder.Build(scene, [&profiles](std::string_view path) { return profiles.Find(path); }, inputs);

    REQUIRE(inputs.size() == 1);
    const SDEngine::RenderPipeline::VolumeInput& input = inputs[0];
    CHECK(input.mode == SDEngine::RenderPipeline::VolumeMode::Local);
    CHECK(input.shape == SDEngine::RenderPipeline::VolumeShape::Sphere);
    CHECK(input.blend_distance == 2.0f);
    CHECK(input.weight == 0.5f);
    CHECK(input.priority == 3.0f);
    CHECK(input.center == SDEngine::Vector3{1.0f, 2.0f, 3.0f});
    CHECK(input.radius == 4.0f);
    CHECK(input.layer == 7);
    CHECK(input.enabled);
    CHECK(input.profile == &profile);
    CHECK(input.local_to_world.m[0][0] == 2.0f);
    CHECK(input.local_to_world.m[3][0] == 10.0f);
}

TEST_CASE("BuildVolumeInputs turns off a volume of an inactive entity or with the enabled check off")
{
    SDEngine::Scene::Scene scene;
    auto inactive = *scene.CreateEntity(TestGuid(1));
    inactive.Add(SDEngine::Scene::Volume{});
    SDEngine::Scene::EntityInfo info;
    info.is_active = false;
    inactive.Add(info);
    auto unchecked = *scene.CreateEntity(TestGuid(2));
    SDEngine::Scene::Volume off;
    off.enabled = false;
    unchecked.Add(off);
    auto plain = *scene.CreateEntity(TestGuid(3));
    plain.Add(SDEngine::Scene::Volume{});

    SDEngine::VolumeInputBuilder builder;
    std::vector<SDEngine::RenderPipeline::VolumeInput> inputs;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    REQUIRE(inputs.size() == 3);
    CHECK_FALSE(inputs[0].enabled);
    CHECK_FALSE(inputs[1].enabled);
    CHECK(inputs[2].enabled);
    CHECK(inputs[2].profile == nullptr);
    // 登録順は追加した順。
    CHECK(inputs[0].registration_order == 0);
    CHECK(inputs[2].registration_order == 2);
}

TEST_CASE("the inputs of a Scene drive VolumeManager through the whole path")
{
    SDEngine::Scene::Scene scene;
    for (uint32_t index = 0; index < 2; ++index)
    {
        auto entity = *scene.CreateEntity(TestGuid(index + 1));
        SDEngine::Scene::Volume volume;
        volume.profile = index == 0 ? "low.volumeprofile" : "high.volumeprofile";
        entity.Add(volume);
        SDEngine::Scene::EntityInfo info;
        info.layer = static_cast<int32_t>(index);
        entity.Add(info);
    }

    ProfileTable profiles;
    auto& low = profiles.Add("low.volumeprofile").Add<TestVolumeAll>();
    low.float_value.value = 3.0f;
    low.float_value.override_state = true;
    auto& high = profiles.Add("high.volumeprofile").Add<TestVolumeAll>();
    high.float_value.value = 9.0f;
    high.float_value.override_state = true;

    SDEngine::VolumeInputBuilder builder;
    std::vector<SDEngine::RenderPipeline::VolumeInput> inputs;
    builder.Build(scene, [&profiles](std::string_view path) { return profiles.Find(path); }, inputs);

    SDEngine::RenderPipeline::VolumeManager manager;
    SDEngine::RenderPipeline::VolumeStack stack;
    // 同じ priority なので、後に追加した high が勝つ。
    manager.Update(stack, inputs, SDEngine::Vector3{}, SDEngine::LayerMask{});
    CHECK(stack.Get<TestVolumeAll>().float_value.value == 9.0f);
    // Layer 1（high）を外したカメラでは、low だけが効く。
    manager.Update(stack, inputs, SDEngine::Vector3{}, SDEngine::LayerMask{0xFFFFFFFDu});
    CHECK(stack.Get<TestVolumeAll>().float_value.value == 3.0f);
}

namespace
{
    // GUID の entity の registration_order を返す。入力に無ければ UINT32_MAX。
    uint32_t OrderOf(const std::vector<SDEngine::RenderPipeline::VolumeInput>& inputs, SDEngine::Scene::Scene& scene,
                     uint32_t guid_seed)
    {
        uint32_t position = 0;
        uint32_t result = UINT32_MAX;
        scene.ForEach<SDEngine::Scene::Volume>([&](SDEngine::Scene::Entity entity) {
            if (entity.GetGuid() == TestGuid(guid_seed))
            {
                result = inputs[position].registration_order;
            }
            ++position;
        });
        return result;
    }
}

// 登録順は「有効になった順」（13_Volume §3.1、§3.2）
TEST_CASE("BuildVolumeInputs puts a volume that is turned on again last among the others")
{
    SDEngine::Scene::Scene scene;
    for (uint32_t index = 1; index <= 3; ++index)
    {
        auto entity = *scene.CreateEntity(TestGuid(index));
        entity.Add(SDEngine::Scene::Volume{});
    }
    SDEngine::VolumeInputBuilder builder;
    std::vector<SDEngine::RenderPipeline::VolumeInput> inputs;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    CHECK(OrderOf(inputs, scene, 1) < OrderOf(inputs, scene, 2));
    CHECK(OrderOf(inputs, scene, 2) < OrderOf(inputs, scene, 3));

    // enabled を外して戻した Volume は、最後になる。
    auto first = *scene.FindEntity(TestGuid(1));
    first.Get<SDEngine::Scene::Volume>().enabled = false;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    first.Get<SDEngine::Scene::Volume>().enabled = true;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    CHECK(OrderOf(inputs, scene, 1) > OrderOf(inputs, scene, 3));
    CHECK(OrderOf(inputs, scene, 2) < OrderOf(inputs, scene, 3));

    // エンティティを非アクティブにして戻しても、最後になる。
    auto second = *scene.FindEntity(TestGuid(2));
    second.Add(SDEngine::Scene::EntityInfo{});
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    second.Get<SDEngine::Scene::EntityInfo>().is_active = false;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    second.Get<SDEngine::Scene::EntityInfo>().is_active = true;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    CHECK(OrderOf(inputs, scene, 2) > OrderOf(inputs, scene, 1));
    CHECK(OrderOf(inputs, scene, 2) > OrderOf(inputs, scene, 3));
}

TEST_CASE("BuildVolumeInputs keeps the order of the others when a volume is removed")
{
    SDEngine::Scene::Scene scene;
    for (uint32_t index = 1; index <= 3; ++index)
    {
        auto entity = *scene.CreateEntity(TestGuid(index));
        entity.Add(SDEngine::Scene::Volume{});
    }
    SDEngine::VolumeInputBuilder builder;
    std::vector<SDEngine::RenderPipeline::VolumeInput> inputs;
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    const uint32_t order_2 = OrderOf(inputs, scene, 2);
    const uint32_t order_3 = OrderOf(inputs, scene, 3);

    // 先頭を消すと、ストレージの最後の 1 つが空いた位置に入るが、登録順は変わらない。
    scene.DestroyEntity(*scene.FindEntity(TestGuid(1)));
    builder.Build(scene, [](std::string_view) { return nullptr; }, inputs);
    REQUIRE(inputs.size() == 2);
    CHECK(OrderOf(inputs, scene, 2) == order_2);
    CHECK(OrderOf(inputs, scene, 3) == order_3);
    CHECK(order_2 < order_3);
}

// FR-PRJ-05（D-VOL-11）: Volume の profile は GUID の参照で、AssetRegistry でパスにして Profile を引く
TEST_CASE("BuildVolumeInputs resolves the profile of a Volume by GUID through the AssetRegistry")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    constexpr std::string_view GUID_SKY = "0123456789abcdef0123456789abcdef";
    {
        std::filesystem::create_directories(root / "Assets/Profiles");
        std::ofstream(root / "Assets/Profiles/Sky.volumeprofile") << "x";
        std::ofstream(root / "Assets/Profiles/Sky.volumeprofile.meta")
            << "fileFormatVersion: 2\nguid: " << GUID_SKY << "\nNativeFormatImporter:\n  mainObjectFileID: 11400000\n";
    }
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(root);
    ProfileTable table;
    auto& profile = table.Add("Assets/Profiles/Sky.volumeprofile");
    const auto resolver =
        SDEngine::MakeGuidProfileResolver(registry, [&table](std::string_view path) { return table.Find(path); });

    SDEngine::Scene::Scene scene;
    const std::array<std::string, 4> references = {std::string(GUID_SKY), "ffffffffffffffffffffffffffffffff",
                                                   "Assets/Profiles/Sky.volumeprofile", ""};
    for (uint32_t index = 0; index < references.size(); ++index)
    {
        auto entity = *scene.CreateEntity(TestGuid(index + 1));
        SDEngine::Scene::Volume volume;
        volume.profile = references[index];
        entity.Add(volume);
    }
    SDEngine::VolumeInputBuilder builder;
    std::vector<SDEngine::RenderPipeline::VolumeInput> inputs;
    builder.Build(scene, resolver, inputs);

    REQUIRE(inputs.size() == 4);
    // 入力は、ForEach の並びと同じ順。
    const auto profile_of = [&](uint32_t id) {
        const SDEngine::RenderPipeline::VolumeProfile* result = nullptr;
        uint32_t position = 0;
        scene.ForEach<SDEngine::Scene::Volume>([&](SDEngine::Scene::Entity entity) {
            if (entity.GetGuid() == TestGuid(id))
            {
                result = inputs[position].profile;
            }
            ++position;
        });
        return result;
    };
    CHECK(profile_of(1) == &profile); // GUID は引ける
    CHECK(profile_of(2) == nullptr);  // 表に無い GUID は見つからない
    CHECK(profile_of(3) == nullptr);  // パスで保存した古い値は、移行されていなければ見つからない
    CHECK(profile_of(4) == nullptr);  // 割り当て無し
    std::filesystem::remove_all(root);
}
