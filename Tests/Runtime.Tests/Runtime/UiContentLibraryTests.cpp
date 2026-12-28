#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Asset/Font/TextLayout.h"
#include "Asset/ImageFile.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestGuid.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/UiContentLibrary.h"
#include "Runtime/UiExtractSystem.h"
#include "Runtime/UiTextCache.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiContentProvider.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"

// 本物のフォントと画像から、望ましい大きさを引く。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::UiContentLibrary;
    using SDEngine::Vector2;
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::UiLayoutResult;

    constexpr std::string_view IMAGE_GUID = "0123456789abcdef0123456789abc001";
    constexpr std::string_view BROKEN_GUID = "0123456789abcdef0123456789abc002";

    // Assets/ に 64 × 32 の PNG と、壊れた PNG を持つプロジェクト。空の参照のフォントは、内蔵のフォントになる。
    struct LibraryFixture
    {
        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        std::optional<SDEngine::Asset::FontLibrary> fonts;
        std::optional<UiContentLibrary> library;

        LibraryFixture()
        {
            const std::filesystem::path assets = this->directory.GetPath() / "Assets";
            std::filesystem::create_directories(assets);
            this->WriteImage(64, 32);
            WriteMeta(assets / "size.png.meta", IMAGE_GUID);
            SDEngine::Tests::WriteTextFile(assets / "broken.png", "not a png");
            WriteMeta(assets / "broken.png.meta", BROKEN_GUID);
            this->registry.Scan(this->directory.GetPath());
            this->fonts.emplace(this->registry, this->directory.GetPath(),
                                std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources");
            SDEngine::RenderExtractContext& context = SDEngine::GetRenderExtractContext();
            context.text_cache = {};
            context.fonts = &*this->fonts;
            this->library.emplace(this->registry, this->directory.GetPath(), *this->fonts, context.text_cache);
            SDEngine::Scene::SetUiContentProvider(&*this->library);
        }

        ~LibraryFixture()
        {
            SDEngine::Scene::SetUiContentProvider(nullptr);
            SDEngine::RenderExtractContext& context = SDEngine::GetRenderExtractContext();
            context.fonts = nullptr;
            context.text_cache = {};
        }

        LibraryFixture(const LibraryFixture&) = delete;
        LibraryFixture& operator=(const LibraryFixture&) = delete;

        void WriteImage(uint32_t width, uint32_t height) const
        {
            const std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4, 255);
            REQUIRE(
                SDEngine::Asset::SaveImagePng(this->directory.GetPath() / "Assets" / "size.png", pixels, width, height)
                    .has_value());
        }

        static void WriteMeta(const std::filesystem::path& file, std::string_view guid)
        {
            SDEngine::Tests::WriteTextFile(file, "fileFormatVersion: 2\nguid: " + std::string(guid) +
                                                     "\nTextureImporter:\n  userData: \"\"\n");
        }

        [[nodiscard]] static AssetRef MakeRef(std::string_view guid)
        {
            return AssetRef{.guid = AssetGuid::Parse(guid)->GetGuid(), .file_id = 0};
        }
    };
}

TEST_CASE("ui content library: image size is cached and reloaded")
{
    LibraryFixture fixture;
    UiContentLibrary& library = *fixture.library;
    const AssetRef image = LibraryFixture::MakeRef(IMAGE_GUID);

    for (int32_t index = 0; index < 2; ++index)
    {
        const auto size = library.GetImageSize(image);
        REQUIRE(size.has_value());
        CHECK(*size == Vector2{64.0f, 32.0f});
    }
    CHECK(library.GetImageReadCount() == 1);

    // 変わった画像は、忘れさせたあとに読み直す。
    fixture.WriteImage(16, 8);
    CHECK(*library.GetImageSize(image) == Vector2{64.0f, 32.0f});
    library.ForgetImage(AssetGuid(image.guid));
    const auto reloaded = library.GetImageSize(image);
    REQUIRE(reloaded.has_value());
    CHECK(*reloaded == Vector2{16.0f, 8.0f});
    CHECK(library.GetImageReadCount() == 2);

    const AssetRef broken = LibraryFixture::MakeRef(BROKEN_GUID);
    CHECK_FALSE(library.GetImageSize(broken).has_value());
    CHECK_FALSE(library.GetImageSize(broken).has_value());
    CHECK(library.GetImageReadCount() == 3);

    CHECK_FALSE(library.GetImageSize(AssetRef{}).has_value());
    CHECK_FALSE(library.GetImageSize(AssetRef{.guid = SDEngine::Tests::TestGuid(77), .file_id = 0}).has_value());
    CHECK(library.GetImageReadCount() == 3);
}

TEST_CASE("ui content library: layout uses the real text and image size")
{
    LibraryFixture fixture;
    SDEngine::Scene::Scene scene;
    scene.SetUiScreenSize({800, 600});
    SDEngine::Scene::UiLayoutSystem layout;
    SDEngine::UiExtractSystem extract;
    uint32_t next_id = 1;
    const auto make = [&](const Entity* parent) {
        Entity entity = *scene.CreateEntity(SDEngine::Tests::TestGuid(next_id++));
        entity.Add(SDEngine::Scene::EntityInfo{});
        entity.Add(SDEngine::Scene::Transform{});
        if (parent != nullptr)
        {
            const uint32_t index =
                parent->Has<SDEngine::Scene::Children>()
                    ? static_cast<uint32_t>(parent->Read<SDEngine::Scene::Children>().children.size())
                    : 0;
            REQUIRE(scene.SetParent(entity, *parent, index).has_value());
        }
        return entity;
    };

    const Entity canvas = make(nullptr);
    canvas.Add(SDEngine::Scene::Canvas{});
    const Entity parent = make(&canvas);
    parent.Add(SDEngine::Scene::RectTransform{.size_delta = {100.0f, 300.0f}});
    SDEngine::Scene::VerticalLayoutGroup group;
    group.spacing = 5.0f;
    group.child_control_width = true;
    group.child_control_height = true;
    group.child_force_expand_width = false;
    group.child_force_expand_height = false;
    parent.Add(group);

    SDEngine::Scene::Text text;
    text.text = "あ漢字Ag8あ漢字Ag8";
    text.font_size = 20.0f;
    const Entity text_entity = make(&parent);
    text_entity.Add(SDEngine::Scene::RectTransform{});
    text_entity.Add(text);
    const Entity image_entity = make(&parent);
    image_entity.Add(SDEngine::Scene::RectTransform{});
    image_entity.Add(SDEngine::Scene::Image{.sprite = LibraryFixture::MakeRef(IMAGE_GUID)});

    // 期待値は、同じ値と幅 100 で、控えを通さずに並べた高さ。
    SDEngine::Asset::TextLayouter layouter;
    const auto expected =
        layouter.Layout(text.text, SDEngine::Asset::TextLayoutDesc{.font = fixture.fonts->Resolve(text.font),
                                                                   .fallback_font = fixture.fonts->Resolve(AssetRef{}),
                                                                   .font_size = text.font_size,
                                                                   .width = 100.0f});
    REQUIRE(expected.has_value());
    REQUIRE(expected->line_count >= 2);
    const float text_height = expected->preferred_size.y;

    // 親の左上から見た (左, 上, 幅, 高さ)。
    const auto check_box = [&](Entity entity, float left, float top, float width, float height) {
        REQUIRE(entity.Has<UiLayoutResult>());
        const UiLayoutResult& own = entity.Read<UiLayoutResult>();
        const UiLayoutResult& outer = parent.Read<UiLayoutResult>();
        const float own_left = own.world._41 + own.rect.min.x;
        const float own_top = own.world._42 + own.rect.min.y + own.rect.size.y;
        const float outer_left = outer.world._41 + outer.rect.min.x;
        const float outer_top = outer.world._42 + outer.rect.min.y + outer.rect.size.y;
        CHECK(own_left - outer_left == doctest::Approx(left).epsilon(0.0001));
        CHECK(outer_top - own_top == doctest::Approx(top).epsilon(0.0001));
        CHECK(own.rect.size.x == doctest::Approx(width).epsilon(0.0001));
        CHECK(own.rect.size.y == doctest::Approx(height).epsilon(0.0001));
    };

    for (int32_t frame = 0; frame < 3; ++frame)
    {
        CAPTURE(frame);
        layout.Update(scene);
        SDEngine::Scene::SystemContext context{scene, {}};
        extract.Update(context);
        check_box(text_entity, 0.0f, 0.0f, 100.0f, text_height);
        check_box(image_entity, 0.0f, text_height + 5.0f, 64.0f, 32.0f);
    }
    CHECK(SDEngine::GetRenderExtractContext().text_cache.GetMeasureCount() == 2);
    CHECK(extract.GetTextLayoutCount() == 1);
    CHECK(fixture.library->GetImageReadCount() == 1);
}
