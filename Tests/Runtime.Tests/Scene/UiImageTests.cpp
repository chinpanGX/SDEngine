#include <string>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectTransform.h"

// Image の保存の形。ファイル上の名前と列挙の番号は、Unity の Image に合わせた値。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Color;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::ImageFillMethod;
    using SDEngine::Scene::ImageFillOrigin;
    using SDEngine::Scene::ImageType;
    using SDEngine::Tests::TestGuid;
}

TEST_CASE("ui components: image round trip")
{
    const Image defaults;
    CHECK(defaults.enabled);
    CHECK(defaults.sprite == AssetRef{});
    CHECK(defaults.color == Color{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(defaults.raycast_target);
    CHECK(defaults.type == ImageType::Simple);
    CHECK_FALSE(defaults.preserve_aspect);
    CHECK(defaults.border_left == 0.0f);
    CHECK(defaults.border_bottom == 0.0f);
    CHECK(defaults.border_right == 0.0f);
    CHECK(defaults.border_top == 0.0f);
    CHECK(defaults.fill_method == ImageFillMethod::Radial360);
    CHECK(defaults.fill_origin == ImageFillOrigin::Bottom);
    CHECK(defaults.fill_amount == 1.0f);
    CHECK(defaults.fill_clockwise);
    // 番号を詰めると、Unity のシーンと値が合わなくなる。
    CHECK(static_cast<int>(ImageType::Filled) == 3);
    CHECK(static_cast<int>(ImageFillMethod::Radial360) == 4);

    REQUIRE(SDEngine::Scene::ComponentRegistry::Get().Find("Image").has_value());

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "image"});
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(SDEngine::Scene::RectTransform{});
    Image image;
    image.enabled = false;
    image.sprite = AssetRef{.guid = TestGuid(2), .file_id = 2800000};
    image.color = {0.25f, 0.5f, 0.75f, 0.5f};
    image.raycast_target = false;
    image.type = ImageType::Filled;
    image.preserve_aspect = true;
    image.border_left = 1.0f;
    image.border_bottom = 2.0f;
    image.border_right = 3.0f;
    image.border_top = 4.0f;
    image.fill_method = ImageFillMethod::Vertical;
    image.fill_origin = ImageFillOrigin::Top;
    image.fill_amount = 0.25f;
    image.fill_clockwise = false;
    entity.Add(image);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"--- !u!114 ", "m_TypeName: \"Image\"",
                             "m_Enabled:", "m_Sprite:", "m_Color:", "m_RaycastTarget:", "m_Type: 3",
                             "m_PreserveAspect:", "m_BorderLeft:", "m_BorderBottom:", "m_BorderRight:", "m_BorderTop:",
                             "m_FillMethod: 1", "m_FillOrigin: 2", "m_FillAmount:", "m_FillClockwise:"})
    {
        CAPTURE(name);
        CHECK(text->find(name) != std::string::npos);
    }

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(loaded_entity->Has<Image>());
    const Image& read = loaded_entity->Read<Image>();
    CHECK(read.enabled == image.enabled);
    CHECK(read.sprite == image.sprite);
    CHECK(read.color == image.color);
    CHECK(read.raycast_target == image.raycast_target);
    CHECK(read.type == image.type);
    CHECK(read.preserve_aspect == image.preserve_aspect);
    CHECK(read.border_left == image.border_left);
    CHECK(read.border_bottom == image.border_bottom);
    CHECK(read.border_right == image.border_right);
    CHECK(read.border_top == image.border_top);
    CHECK(read.fill_method == image.fill_method);
    CHECK(read.fill_origin == image.fill_origin);
    CHECK(read.fill_amount == image.fill_amount);
    CHECK(read.fill_clockwise == image.fill_clockwise);
}
