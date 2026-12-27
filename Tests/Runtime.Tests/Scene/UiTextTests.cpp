#include <string>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"

// Text の保存の形。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Color;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Text;
    using SDEngine::Scene::TextHorizontalAlignment;
    using SDEngine::Scene::TextOverflow;
    using SDEngine::Scene::TextVerticalAlignment;
    using SDEngine::Tests::TestGuid;
}

TEST_CASE("ui components: text round trip")
{
    const Text defaults;
    CHECK(defaults.enabled);
    CHECK(defaults.text.empty());
    CHECK(defaults.font == AssetRef{});
    CHECK(defaults.font_size == 14.0f);
    CHECK(defaults.color == Color{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(defaults.horizontal_alignment == TextHorizontalAlignment::Left);
    CHECK(defaults.vertical_alignment == TextVerticalAlignment::Top);
    CHECK(defaults.wrap);
    CHECK(defaults.overflow == TextOverflow::Overflow);
    CHECK(defaults.line_spacing == 1.0f);
    CHECK(defaults.raycast_target);
    CHECK(static_cast<int>(TextHorizontalAlignment::Right) == 2);
    CHECK(static_cast<int>(TextVerticalAlignment::Bottom) == 2);
    CHECK(static_cast<int>(TextOverflow::Ellipsis) == 2);

    REQUIRE(SDEngine::Scene::ComponentRegistry::Get().Find("Text").has_value());

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "text"});
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(SDEngine::Scene::RectTransform{});
    Text text;
    text.enabled = false;
    // 改行を失う保存を落とす。
    text.text = "得点\n100";
    text.font = AssetRef{.guid = TestGuid(2), .file_id = 0};
    text.font_size = 32.0f;
    text.color = {0.25f, 0.5f, 0.75f, 0.5f};
    text.horizontal_alignment = TextHorizontalAlignment::Right;
    text.vertical_alignment = TextVerticalAlignment::Middle;
    text.wrap = false;
    text.overflow = TextOverflow::Ellipsis;
    text.line_spacing = 1.5f;
    text.raycast_target = false;
    entity.Add(text);

    const auto yaml = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(yaml.has_value());
    CAPTURE(*yaml);
    for (const char* name : {"--- !u!114 ", "m_TypeName: \"Text\"", "m_Enabled:", "m_Text:", "m_Font:", "m_FontSize:",
                             "m_Color:", "m_HorizontalAlignment: 2", "m_VerticalAlignment: 1",
                             "m_Wrap:", "m_Overflow: 2", "m_LineSpacing:", "m_RaycastTarget:"})
    {
        CAPTURE(name);
        CHECK(yaml->find(name) != std::string::npos);
    }

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *yaml);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(loaded_entity->Has<Text>());
    const Text& read = loaded_entity->Read<Text>();
    CHECK(read.enabled == text.enabled);
    CHECK(read.text == text.text);
    CHECK(read.font == text.font);
    CHECK(read.font_size == text.font_size);
    CHECK(read.color == text.color);
    CHECK(read.horizontal_alignment == text.horizontal_alignment);
    CHECK(read.vertical_alignment == text.vertical_alignment);
    CHECK(read.wrap == text.wrap);
    CHECK(read.overflow == text.overflow);
    CHECK(read.line_spacing == text.line_spacing);
    CHECK(read.raycast_target == text.raycast_target);
}
