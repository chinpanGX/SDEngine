#include <cmath>
#include <cstdint>
#include <filesystem>
#include <numbers>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Common/TestGuid.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/UiExtractSystem.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"
#include "Scene/UI/UiLayoutSystem.h"

namespace
{
    using SDEngine::Float2;
    using SDEngine::RenderPipeline::UiDrawItem;
    using SDEngine::RenderPipeline::UiDrawKind;
    using SDEngine::RenderPipeline::UiImageItem;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::CanvasScaler;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Text;

    constexpr float PIXEL_TOLERANCE = 0.01f;

    struct UiExtractFixture
    {
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::UiLayoutSystem layout;
        SDEngine::UiExtractSystem extract;
        uint32_t next_id = 1;
        // プロジェクトの無い FontLibrary。空の参照で、内蔵のフォントを引く。
        SDEngine::Asset::AssetRegistry registry;
        SDEngine::Asset::FontLibrary fonts{this->registry, std::filesystem::path(),
                                           std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources"};

        UiExtractFixture()
        {
            this->scene.SetUiScreenSize({1920, 1080});
            SDEngine::GetRenderExtractContext().fonts = &this->fonts;
            // 控えは、テストをまたいで 1 つ。前のテストの控えを使わない。
            SDEngine::GetRenderExtractContext().text_cache = {};
        }

        ~UiExtractFixture()
        {
            SDEngine::GetRenderExtractContext().fonts = nullptr;
            SDEngine::GetRenderExtractContext().text_cache = {};
        }

        UiExtractFixture(const UiExtractFixture&) = delete;
        UiExtractFixture& operator=(const UiExtractFixture&) = delete;

        Entity Make(const Entity* parent = nullptr)
        {
            Entity entity = *this->scene.CreateEntity(SDEngine::Tests::TestGuid(this->next_id++));
            entity.Add(EntityInfo{});
            entity.Add(SDEngine::Scene::Transform{});
            if (parent != nullptr)
            {
                const uint32_t index =
                    parent->Has<SDEngine::Scene::Children>()
                        ? static_cast<uint32_t>(parent->Read<SDEngine::Scene::Children>().children.size())
                        : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        Entity MakeCanvas(int32_t sorting_order)
        {
            Entity entity = this->Make();
            entity.Add(Canvas{.sorting_order = sorting_order});
            return entity;
        }

        // アンカーは親の左下、pivot は中央。
        Entity MakeImage(const Entity& parent, Float2 position, Float2 size, float red)
        {
            Entity entity = this->Make(&parent);
            entity.Add(RectTransform{.anchor_min = {0.0f, 0.0f},
                                     .anchor_max = {0.0f, 0.0f},
                                     .anchored_position = {position.x, position.y},
                                     .size_delta = {size.x, size.y}});
            entity.Add(Image{.color = {red, 0.0f, 0.0f, 1.0f}});
            return entity;
        }

        // アンカーは親の左下、pivot は中央。フォントは内蔵のもの。
        Entity MakeText(const Entity& parent, Float2 position, Float2 size, std::string text)
        {
            Entity entity = this->Make(&parent);
            entity.Add(RectTransform{.anchor_min = {0.0f, 0.0f},
                                     .anchor_max = {0.0f, 0.0f},
                                     .anchored_position = {position.x, position.y},
                                     .size_delta = {size.x, size.y}});
            entity.Add(Text{.text = std::move(text)});
            return entity;
        }

        const std::vector<UiImageItem>& Update()
        {
            this->layout.Update(this->scene);
            SDEngine::Scene::SystemContext context{this->scene, {}};
            this->extract.Update(context);
            return SDEngine::GetRenderExtractContext().ui.images;
        }
    };

    void CheckFloat2(const Float2& actual, const Float2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= PIXEL_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= PIXEL_TOLERANCE);
    }
}

TEST_CASE("ui extract: items follow the draw order")
{
    UiExtractFixture fixture;
    // 先に作った Canvas を手前にする（追加の順に並べる実装を落とす）。
    const Entity front = fixture.MakeCanvas(1);
    const Entity back = fixture.MakeCanvas(0);
    CanvasScaler scaler;
    scaler.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize;
    scaler.reference_resolution = {960.0f, 540.0f};
    back.Add(scaler);
    fixture.MakeImage(front, {300.0f, 200.0f}, {60.0f, 30.0f}, 0.25f);
    fixture.MakeImage(back, {100.0f, 50.0f}, {40.0f, 20.0f}, 0.5f);

    const std::vector<UiImageItem>& images = fixture.Update();
    REQUIRE(images.size() == 2);
    const std::vector<UiDrawItem>& order = SDEngine::GetRenderExtractContext().ui.order;
    REQUIRE(order.size() == 2);
    CHECK(order[0] == UiDrawItem{UiDrawKind::Image, 0});
    CHECK(order[1] == UiDrawItem{UiDrawKind::Image, 1});

    // 奥の Canvas は倍率 2。画面の高さ 1080 から、Y を下向きにする。
    CHECK(images[0].color.x == 0.5f);
    CheckFloat2(images[0].rect_min, {-20.0f, -10.0f});
    CheckFloat2(images[0].rect_size, {40.0f, 20.0f});
    CheckFloat2(images[0].to_pixel.x_axis, {2.0f, 0.0f});
    CheckFloat2(images[0].to_pixel.y_axis, {0.0f, -2.0f});
    CheckFloat2(images[0].to_pixel.origin, {200.0f, 980.0f});

    CHECK(images[1].color.x == 0.25f);
    CheckFloat2(images[1].rect_min, {-30.0f, -15.0f});
    CheckFloat2(images[1].to_pixel.x_axis, {1.0f, 0.0f});
    CheckFloat2(images[1].to_pixel.y_axis, {0.0f, -1.0f});
    CheckFloat2(images[1].to_pixel.origin, {300.0f, 880.0f});
}

TEST_CASE("ui extract: hidden, disabled and deleted images are left out")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity hidden_parent = fixture.Make(&canvas);
    hidden_parent.Add(RectTransform{});
    fixture.MakeImage(hidden_parent, {10.0f, 10.0f}, {10.0f, 10.0f}, 0.1f);
    Entity disabled = fixture.MakeImage(canvas, {20.0f, 20.0f}, {10.0f, 10.0f}, 0.2f);
    const Entity deleted = fixture.MakeImage(canvas, {30.0f, 30.0f}, {10.0f, 10.0f}, 0.3f);
    REQUIRE(fixture.Update().size() == 3);

    hidden_parent.Get<EntityInfo>().is_active = false;
    disabled.Get<Image>().enabled = false;
    fixture.scene.DestroyEntity(deleted);
    CHECK(fixture.Update().empty());
    CHECK(SDEngine::GetRenderExtractContext().ui.order.empty());

    fixture.MakeImage(canvas, {40.0f, 40.0f}, {10.0f, 10.0f}, 0.4f);
    const std::vector<UiImageItem>& images = fixture.Update();
    REQUIRE(images.size() == 1);
    CHECK(images[0].color.x == 0.4f);
    // 消えた Image を order に残すと、ここで 2 件以上になる。
    const std::vector<UiDrawItem>& order = SDEngine::GetRenderExtractContext().ui.order;
    REQUIRE(order.size() == 1);
    CHECK(order[0] == UiDrawItem{UiDrawKind::Image, 0});
}

TEST_CASE("ui extract: empty text is not an item")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    fixture.MakeText(canvas, {100.0f, 100.0f}, {200.0f, 60.0f}, "");
    Entity zero = fixture.MakeText(canvas, {100.0f, 200.0f}, {200.0f, 60.0f}, "abc");
    zero.Get<Text>().font_size = 0.0f;
    fixture.Update();
    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    CHECK(ui.texts.empty());
    CHECK(ui.order.empty());
    CHECK(ui.IsEmpty());

    // 字があれば入る（上の 2 つが、別の理由で落ちていないことを確かめる）。
    zero.Get<Text>().font_size = 14.0f;
    fixture.Update();
    CHECK(ui.order.size() == 1);
}

TEST_CASE("ui extract: hidden, disabled and deleted texts are left out")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity hidden_parent = fixture.Make(&canvas);
    hidden_parent.Add(RectTransform{});
    fixture.MakeText(hidden_parent, {10.0f, 10.0f}, {100.0f, 30.0f}, "a");
    Entity disabled = fixture.MakeText(canvas, {20.0f, 20.0f}, {100.0f, 30.0f}, "b");
    const Entity deleted = fixture.MakeText(canvas, {30.0f, 30.0f}, {100.0f, 30.0f}, "c");
    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    fixture.Update();
    REQUIRE(ui.texts.size() == 3);
    REQUIRE(ui.order.size() == 3);

    hidden_parent.Get<EntityInfo>().is_active = false;
    disabled.Get<Text>().enabled = false;
    fixture.scene.DestroyEntity(deleted);
    fixture.Update();
    CHECK(ui.texts.empty());
    CHECK(ui.order.empty());

    fixture.MakeText(canvas, {40.0f, 40.0f}, {100.0f, 30.0f}, "d");
    fixture.Update();
    CHECK(ui.texts.size() == 1);
    REQUIRE(ui.order.size() == 1);
    CHECK(ui.order[0] == UiDrawItem{UiDrawKind::Text, 0});
}

TEST_CASE("ui extract: moving or scaling a text does not relayout")
{
    UiExtractFixture fixture;
    Entity canvas = fixture.MakeCanvas(0);
    CanvasScaler scaler;
    scaler.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize;
    scaler.reference_resolution = {1920.0f, 1080.0f};
    canvas.Add(scaler);
    Entity text = fixture.MakeText(canvas, {300.0f, 200.0f}, {200.0f, 60.0f}, "あ漢字Ag8");
    const auto& ui = SDEngine::GetRenderExtractContext().ui;

    SDEngine::RenderPipeline::UiPixelTransform previous;
    // 変えた値が抽出に届いたことを、to_pixel の変化で確かめる。
    const auto step = [&](const char* name, uint32_t expected_count, bool moves) {
        CAPTURE(name);
        fixture.Update();
        REQUIRE(ui.texts.size() == 1);
        REQUIRE(ui.texts[0].layout != nullptr);
        CHECK(ui.texts[0].layout->glyphs.size() == 6);
        CHECK(fixture.extract.GetTextLayoutCount() == expected_count);
        const SDEngine::RenderPipeline::UiPixelTransform& now = ui.texts[0].to_pixel;
        const bool is_same = now.x_axis.x == previous.x_axis.x && now.x_axis.y == previous.x_axis.y &&
                             now.y_axis.x == previous.y_axis.x && now.y_axis.y == previous.y_axis.y &&
                             now.origin.x == previous.origin.x && now.origin.y == previous.origin.y;
        CHECK(is_same != moves);
        previous = now;
    };
    step("first frame", 1, true);
    step("no change", 1, false);
    text.Get<RectTransform>().anchored_position = {400.0f, 250.0f};
    step("anchored position", 1, true);
    const float half = 15.0f * std::numbers::pi_v<float> / 180.0f;
    text.Get<SDEngine::Scene::Transform>().local_rotation = {0.0f, 0.0f, std::sin(half), std::cos(half)};
    step("rotation", 1, true);
    text.Get<SDEngine::Scene::Transform>().local_scale = {2.0f, 2.0f, 1.0f};
    step("scale", 1, true);
    canvas.Get<CanvasScaler>().reference_resolution = {960.0f, 540.0f};
    step("reference resolution", 1, true);
    fixture.scene.SetUiScreenSize({1280, 720});
    step("screen size", 1, true);
    text.Get<RectTransform>().size_delta.x = 100.0f;
    step("width", 2, false);
}

TEST_CASE("ui extract: image and text of one entity keep the order")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity both = fixture.MakeImage(canvas, {100.0f, 100.0f}, {200.0f, 60.0f}, 0.25f);
    both.Add(Text{.text = "Ag"});
    fixture.MakeImage(canvas, {120.0f, 100.0f}, {40.0f, 40.0f}, 0.5f);

    const std::vector<UiImageItem>& images = fixture.Update();
    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(images.size() == 2);
    REQUIRE(ui.texts.size() == 1);
    REQUIRE(ui.order.size() == 3);
    // Text を全部の Image のあとに足す実装では、手前の兄弟の Image が文字に隠れる。
    CHECK(ui.order[0] == UiDrawItem{UiDrawKind::Image, 0});
    CHECK(ui.order[1] == UiDrawItem{UiDrawKind::Text, 0});
    CHECK(ui.order[2] == UiDrawItem{UiDrawKind::Image, 1});
    CHECK(images[0].color.x == 0.25f);
    CheckFloat2(ui.texts[0].rect_min, images[0].rect_min);
    CheckFloat2(ui.texts[0].to_pixel.x_axis, images[0].to_pixel.x_axis);
    CheckFloat2(ui.texts[0].to_pixel.y_axis, images[0].to_pixel.y_axis);
    CheckFloat2(ui.texts[0].to_pixel.origin, images[0].to_pixel.origin);
}

TEST_CASE("ui extract: texts are skipped without a font library")
{
    UiExtractFixture fixture;
    SDEngine::GetRenderExtractContext().fonts = nullptr;
    const Entity canvas = fixture.MakeCanvas(0);
    fixture.MakeImage(canvas, {100.0f, 100.0f}, {40.0f, 40.0f}, 0.25f);
    fixture.MakeText(canvas, {200.0f, 100.0f}, {200.0f, 60.0f}, "Ag");

    fixture.Update();
    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    CHECK(ui.texts.empty());
    REQUIRE(ui.order.size() == 1);
    CHECK(ui.order[0] == UiDrawItem{UiDrawKind::Image, 0});
}

TEST_CASE("ui extract: tint multiplies the color")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity tinted = fixture.MakeImage(canvas, {100.0f, 100.0f}, {40.0f, 20.0f}, 0.5f);
    tinted.Get<Image>().color = {0.5f, 1.0f, 1.0f, 1.0f};
    tinted.Add(SDEngine::Scene::UiGraphicTint{.color = {0.5f, 0.5f, 1.0f, 0.5f}});
    Entity hidden = fixture.MakeImage(canvas, {200.0f, 100.0f}, {40.0f, 20.0f}, 0.75f);
    hidden.Add(SDEngine::Scene::UiGraphicTint{.is_hidden = true});

    const std::vector<UiImageItem>& images = fixture.Update();
    REQUIRE(images.size() == 1);
    CHECK(images[0].color.x == 0.25f);
    CHECK(images[0].color.y == 0.5f);
    CHECK(images[0].color.z == 1.0f);
    CHECK(images[0].color.w == 0.5f);
    CHECK(SDEngine::GetRenderExtractContext().ui.order.size() == 1);
    // 元の色は変えない。
    CHECK(tinted.Read<Image>().color == SDEngine::Color{0.5f, 1.0f, 1.0f, 1.0f});

    hidden.Get<SDEngine::Scene::UiGraphicTint>().is_hidden = false;
    CHECK(fixture.Update().size() == 2);
}

TEST_CASE("ui extract: tint applies to text")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity text = fixture.MakeText(canvas, {100.0f, 100.0f}, {200.0f, 60.0f}, "A");
    text.Get<Text>().color = {0.5f, 1.0f, 1.0f, 1.0f};
    text.Add(SDEngine::Scene::UiGraphicTint{.color = {0.5f, 0.5f, 1.0f, 0.5f}});
    const auto& ui = SDEngine::GetRenderExtractContext().ui;

    fixture.Update();
    REQUIRE(ui.texts.size() == 1);
    CHECK(ui.order.size() == 1);
    CHECK(ui.texts[0].color.x == 0.25f);
    CHECK(ui.texts[0].color.y == 0.5f);
    CHECK(ui.texts[0].color.z == 1.0f);
    CHECK(ui.texts[0].color.w == 0.5f);

    text.Get<SDEngine::Scene::UiGraphicTint>().is_hidden = true;
    fixture.Update();
    CHECK(ui.texts.empty());
    CHECK(ui.order.empty());
}
