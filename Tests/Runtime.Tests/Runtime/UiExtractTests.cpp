#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Common/TestGuid.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiGeometry.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/UiExtractSystem.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/UI/UiInputFieldDraw.h"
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
            // World Space の Canvas の配置は LocalToWorld を読む。
            SDEngine::Scene::UpdateTransforms(this->scene);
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

// Rect Mask 2D。画面は 400 x 300、倍率は 1。枠は中心 (200, 150) の 100 x 100 で、Canvas の X は 150〜250、Y は
// 100〜200。 位置は Canvas の座標（左下が原点）で書く。
namespace
{
    using SDEngine::Scene::RectMask2D;

    constexpr Float2 FRAME_CENTER{200.0f, 150.0f};
    constexpr Float2 FRAME_SIZE{100.0f, 100.0f};
    // Z まわりの 45 度と 90 度。
    constexpr SDEngine::Quaternion TURN_45{0.0f, 0.0f, 0.38268343f, 0.92387953f};
    constexpr SDEngine::Quaternion TURN_90{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    struct MaskScene
    {
        UiExtractFixture fixture;
        Entity canvas;
        Entity frame;

        explicit MaskScene(Float2 center = FRAME_CENTER, Float2 size = FRAME_SIZE)
            : canvas(this->fixture.MakeCanvas(0)), frame(this->fixture.Make(&this->canvas))
        {
            this->fixture.scene.SetUiScreenSize({400, 300});
            this->frame.Add(RectTransform{.anchor_min = {0.0f, 0.0f},
                                          .anchor_max = {0.0f, 0.0f},
                                          .anchored_position = {center.x, center.y},
                                          .size_delta = {size.x, size.y}});
            this->frame.Add(RectMask2D{});
            this->frame_min = {center.x - size.x * 0.5f, center.y - size.y * 0.5f};
        }

        // center は Canvas の座標。
        Entity MakeImage(Float2 center, Float2 size, float red)
        {
            return this->fixture.MakeImage(this->frame, {center.x - this->frame_min.x, center.y - this->frame_min.y},
                                           size, red);
        }

        // 左、上、折り返しなし、Overflow。
        Entity MakeText(Float2 center, Float2 size, std::string text, float font_size)
        {
            Entity entity = this->fixture.MakeText(
                this->frame, {center.x - this->frame_min.x, center.y - this->frame_min.y}, size, std::move(text));
            entity.Get<Text>().font_size = font_size;
            entity.Get<Text>().wrap = false;
            return entity;
        }

        void MoveTo(Entity entity, Float2 center)
        {
            entity.Get<RectTransform>().anchored_position = {center.x - this->frame_min.x,
                                                             center.y - this->frame_min.y};
        }

        const SDEngine::RenderPipeline::UiDrawList& Update()
        {
            this->fixture.Update();
            return SDEngine::GetRenderExtractContext().ui;
        }

      private:
        Float2 frame_min;
    };
}

TEST_CASE("ui extract: clip is converted to pixels")
{
    // 画面 800 x 600 に、Reference Resolution 400 x 300 で、倍率 2。枠は Canvas の X 150〜250、Y 90〜150。
    MaskScene mask({200.0f, 120.0f}, {100.0f, 60.0f});
    mask.fixture.scene.SetUiScreenSize({800, 600});
    mask.canvas.Add(CanvasScaler{.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize,
                                 .reference_resolution = {400.0f, 300.0f}});
    mask.MakeImage({200.0f, 120.0f}, {40.0f, 40.0f}, 1.0f);
    mask.MakeText({200.0f, 120.0f}, {100.0f, 60.0f}, "■", 32.0f);
    const auto& ui = mask.Update();

    REQUIRE(ui.images.size() == 1);
    REQUIRE(ui.texts.size() == 1);
    // px は Y が下向きなので、上の辺の 600 - 2 x 150 が min.y になる。
    for (const SDEngine::RenderPipeline::UiClip& clip : {ui.images[0].clip, ui.texts[0].clip})
    {
        CHECK(clip.enabled);
        CheckFloat2(clip.min, {300.0f, 300.0f});
        CheckFloat2(clip.max, {500.0f, 420.0f});
    }
}

TEST_CASE("ui extract: fully clipped items are dropped")
{
    MaskScene mask;
    mask.MakeImage({330.0f, 150.0f}, {100.0f, 100.0f}, 0.1f);
    mask.MakeImage({260.0f, 150.0f}, {100.0f, 100.0f}, 0.2f);
    mask.MakeImage({200.0f, 150.0f}, {50.0f, 50.0f}, 0.3f);
    // 左の辺が、枠の右の辺に触れるだけ。
    mask.MakeImage({300.0f, 150.0f}, {100.0f, 100.0f}, 0.4f);
    // X と Y の範囲では重なるが、枠の角 (250, 200) の外にある。
    const Entity corner = mask.MakeImage({280.0f, 230.0f}, {60.0f, 60.0f}, 0.5f);
    corner.Get<SDEngine::Scene::Transform>().local_rotation = TURN_45;
    const auto& ui = mask.Update();

    REQUIRE(ui.images.size() == 2);
    CHECK(ui.images[0].color.x == 0.2f);
    CHECK(ui.images[1].color.x == 0.3f);
    CHECK(ui.order.size() == 2);
}

TEST_CASE("ui extract: empty clip drops everything")
{
    MaskScene mask;
    mask.MakeImage(FRAME_CENTER, {80.0f, 80.0f}, 1.0f);
    mask.MakeText(FRAME_CENTER, {80.0f, 80.0f}, "■", 32.0f);
    {
        const auto& ui = mask.Update();
        CHECK(ui.images.size() == 1);
        CHECK(ui.texts.size() == 1);
    }
    // 90 度では、切り取る四角の幅が負になる。
    mask.frame.Get<SDEngine::Scene::Transform>().local_rotation = TURN_90;
    const auto& ui = mask.Update();
    CHECK(ui.images.empty());
    CHECK(ui.texts.empty());
    CHECK(ui.order.empty());
}

TEST_CASE("ui extract: overflowing text stays when it is visible")
{
    struct Case
    {
        const char* name;
        const char* text;
        float font_size;
        Float2 center;
        Float2 size;
        bool is_drawn;
    };
    // 字の形は、em の値で x が 0.1〜0.9。送り幅は 1。
    const Case cases[] = {
        // 四角は X 60〜140 で枠の外。4 つ目の字が X 159.2〜184.8 で、枠の中に見える。
        {"overflows into the frame", "■■■■■■", 32.0f, {100.0f, 150.0f}, {80.0f, 40.0f}, true},
        // 字は X 253.2〜278.8。Font Size だけ広げた範囲では、枠に掛かる。
        {"just outside", "■", 32.0f, {290.0f, 150.0f}, {80.0f, 40.0f}, false},
        // 四角は X 100〜200 で枠に掛かるが、字は X 103.2〜128.8。
        {"only the rect overlaps", "■", 32.0f, {150.0f, 150.0f}, {100.0f, 40.0f}, false},
        // 字は X 30〜110 と 330〜410。2 つ目の空白の基準点 (220, 134) は、枠の中にある。
        {"spaces across the frame", "■　　■", 100.0f, {70.0f, 200.0f}, {100.0f, 100.0f}, false},
    };
    for (const Case& item : cases)
    {
        CAPTURE(item.name);
        MaskScene mask;
        mask.MakeText(item.center, item.size, item.text, item.font_size);
        const auto& ui = mask.Update();
        CHECK(ui.texts.size() == (item.is_drawn ? 1 : 0));
    }
}

TEST_CASE("ui extract: clipped text is not laid out again")
{
    SUBCASE("moved out of the frame and back")
    {
        MaskScene mask;
        const Entity text = mask.MakeText(FRAME_CENTER, {80.0f, 40.0f}, "■", 32.0f);
        const std::pair<Float2, size_t> steps[] = {{FRAME_CENTER, 1}, {{290.0f, 150.0f}, 0}, {FRAME_CENTER, 1}};
        for (const auto& [center, count] : steps)
        {
            mask.MoveTo(text, center);
            CHECK(mask.Update().texts.size() == count);
            // 枠の外でも控えを残す。消すと、戻ったときに並べ直して 2 になる。
            CHECK(mask.fixture.extract.GetTextLayoutCount() == 1);
        }
    }
    SUBCASE("frame turned to an empty clip and back")
    {
        MaskScene mask;
        mask.MakeText(FRAME_CENTER, {80.0f, 40.0f}, "■", 32.0f);
        const std::pair<SDEngine::Quaternion, size_t> steps[] = {{{}, 1}, {TURN_90, 0}, {{}, 1}};
        for (const auto& [rotation, count] : steps)
        {
            mask.frame.Get<SDEngine::Scene::Transform>().local_rotation = rotation;
            CHECK(mask.Update().texts.size() == count);
            CHECK(mask.fixture.extract.GetTextLayoutCount() == 1);
        }
    }
}

namespace
{
    using SDEngine::Scene::UiInputFieldDraw;
    using SDEngine::Scene::UiRect;

    constexpr float FIELD_TOLERANCE = 0.01f;

    // 内蔵のフォント、大きさ 20 で、200 × 40 の枠に並べる。
    std::shared_ptr<const SDEngine::Asset::TextLayoutResult> MakeFieldLayout(UiExtractFixture& fixture,
                                                                             std::string_view text)
    {
        SDEngine::Asset::TextLayouter layouter;
        const auto font = fixture.fonts.Resolve(SDEngine::AssetRef{});
        REQUIRE(font != nullptr);
        auto result = layouter.Layout(text, {.font = font,
                                             .fallback_font = font,
                                             .font_size = 20.0f,
                                             .width = 200.0f,
                                             .height = 40.0f,
                                             .horizontal = SDEngine::Asset::TextHorizontalAlignment::Center,
                                             .vertical = SDEngine::Asset::TextVerticalAlignment::Middle,
                                             .wrap = false});
        REQUIRE(result.has_value());
        return std::make_shared<const SDEngine::Asset::TextLayoutResult>(std::move(*result));
    }

    // 選択 1 つ、字、カーソルを持つ。四角は、どれも枠の中央の近く。
    UiInputFieldDraw MakeFieldDraw(UiExtractFixture& fixture)
    {
        UiInputFieldDraw draw;
        draw.layout = MakeFieldLayout(fixture, "田中");
        draw.clip = UiRect{.min = {-100.0f, -20.0f}, .size = {200.0f, 40.0f}};
        draw.selections = {UiRect{.min = {-20.0f, -10.0f}, .size = {20.0f, 20.0f}}};
        draw.caret = UiRect{.min = {0.0f, -10.0f}, .size = {2.0f, 20.0f}};
        return draw;
    }

    void CheckFieldClip(const SDEngine::RenderPipeline::UiClip& clip, Float2 min, Float2 max)
    {
        CHECK(clip.enabled);
        CHECK(std::abs(clip.min.x - min.x) <= FIELD_TOLERANCE);
        CHECK(std::abs(clip.min.y - min.y) <= FIELD_TOLERANCE);
        CHECK(std::abs(clip.max.x - max.x) <= FIELD_TOLERANCE);
        CHECK(std::abs(clip.max.y - max.y) <= FIELD_TOLERANCE);
    }
}

TEST_CASE("ui extract: input field parts are drawn in order")
{
    UiExtractFixture fixture;
    // 先に作った Canvas を手前にする。
    const Entity front = fixture.MakeCanvas(1);
    const Entity back = fixture.MakeCanvas(0);
    fixture.MakeImage(front, {600.0f, 600.0f}, {40.0f, 40.0f}, 0.5f);
    Entity field = fixture.MakeText(back, {200.0f, 120.0f}, {200.0f, 40.0f}, "");
    field.Add(Image{.color = {1.0f, 0.0f, 0.0f, 1.0f}});
    UiInputFieldDraw draw = MakeFieldDraw(fixture);
    draw.selections.push_back(UiRect{.min = {10.0f, -10.0f}, .size = {20.0f, 20.0f}});
    field.Add(draw);
    fixture.Update();
    const auto& ui = SDEngine::GetRenderExtractContext().ui;

    // 種類で並べる実装では、選択とカーソルが、どちらも字の奥になる。
    constexpr UiDrawKind KINDS[] = {UiDrawKind::Image, UiDrawKind::Image, UiDrawKind::Image,
                                    UiDrawKind::Text,  UiDrawKind::Image, UiDrawKind::Image};
    REQUIRE(ui.order.size() == std::size(KINDS));
    for (size_t index = 0; index < std::size(KINDS); ++index)
    {
        CAPTURE(index);
        CHECK(ui.order[index].kind == KINDS[index]);
    }
    const auto image_at = [&ui](size_t index) -> const UiImageItem& { return ui.images[ui.order[index].index]; };
    // 赤い Image、選択、選択、字、カーソル、手前の Image。
    CHECK(image_at(0).color.x == 1.0f);
    CHECK(image_at(0).rect_size.x == 200.0f);
    for (const size_t index : {size_t{1}, size_t{2}})
    {
        CHECK(image_at(index).color.z == 1.0f);
        CHECK(image_at(index).color.w == doctest::Approx(0.752941f));
        CHECK(image_at(index).rect_size.x == 20.0f);
    }
    CHECK(image_at(4).rect_size.x == 2.0f);
    CHECK(image_at(5).color.x == 0.5f);
    // 選択、字、カーソルは、Text Component の四角で切り取る。px は Y が下向き。
    REQUIRE(ui.texts.size() == 1);
    for (const SDEngine::RenderPipeline::UiClip& clip :
         {image_at(1).clip, image_at(2).clip, ui.texts[0].clip, image_at(4).clip})
    {
        CheckFieldClip(clip, {100.0f, 940.0f}, {300.0f, 980.0f});
    }
    CHECK(!image_at(0).clip.enabled);
}

TEST_CASE("ui extract: input field caret is drawn without glyphs")
{
    for (const bool has_layout : {true, false})
    {
        CAPTURE(has_layout);
        UiExtractFixture fixture;
        const Entity canvas = fixture.MakeCanvas(0);
        Entity field = fixture.MakeText(canvas, {200.0f, 120.0f}, {200.0f, 40.0f}, "");
        field.Get<Text>().color = {0.25f, 0.5f, 0.75f, 1.0f};
        UiInputFieldDraw draw;
        if (has_layout)
        {
            draw.layout = MakeFieldLayout(fixture, "");
            REQUIRE(draw.layout->glyphs.empty());
        }
        draw.offset = {3.0f, 0.0f};
        draw.clip = UiRect{.min = {-100.0f, -20.0f}, .size = {200.0f, 40.0f}};
        draw.caret = UiRect{.min = {-100.0f, -10.0f}, .size = {2.0f, 20.0f}};
        field.Add(draw);
        fixture.Update();
        const auto& ui = SDEngine::GetRenderExtractContext().ui;

        // 字が無いと抜ける実装では、カーソルも出ない。
        REQUIRE(ui.order.size() == 1);
        REQUIRE(ui.images.size() == 1);
        CHECK(ui.texts.empty());
        // 四角は、ずらす量を足したあとの値で渡される。もう一度足す実装では、-97 になる。
        CheckFloat2(ui.images[0].rect_min, {-100.0f, -10.0f});
        CheckFloat2(ui.images[0].rect_size, {2.0f, 20.0f});
        CHECK(ui.images[0].color.x == 0.25f);
        CHECK(ui.images[0].color.y == 0.5f);
        CHECK(ui.images[0].color.z == 0.75f);
        CHECK(ui.images[0].color.w == 1.0f);

        // カーソルも選択も無ければ、何も入れない（カメラの無い画面で「UI がある」と判定されるため）。
        field.Get<UiInputFieldDraw>().caret.reset();
        fixture.Update();
        CHECK(ui.order.empty());
        CHECK(ui.images.empty());
    }
}

TEST_CASE("ui extract: input field clip meets the parent mask")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    // 枠は X 150〜250、Y 0〜300。Text Component は X 100〜300、Y 100〜140。
    Entity mask = fixture.Make(&canvas);
    mask.Add(RectTransform{.anchor_min = {0.0f, 0.0f},
                           .anchor_max = {0.0f, 0.0f},
                           .anchored_position = {200.0f, 150.0f},
                           .size_delta = {100.0f, 300.0f}});
    mask.Add(SDEngine::Scene::RectMask2D{});
    Entity field = fixture.MakeText(mask, {50.0f, 120.0f}, {200.0f, 40.0f}, "");
    field.Add(MakeFieldDraw(fixture));
    fixture.Update();
    const auto& ui = SDEngine::GetRenderExtractContext().ui;

    REQUIRE(ui.images.size() == 2);
    REQUIRE(ui.texts.size() == 1);
    // 親の枠を見ない実装では、X が 100〜300 になる。
    for (const SDEngine::RenderPipeline::UiClip& clip : {ui.images[0].clip, ui.images[1].clip, ui.texts[0].clip})
    {
        CheckFieldClip(clip, {150.0f, 940.0f}, {250.0f, 980.0f});
    }
}

TEST_CASE("ui extract: rotated input field clip uses two corners")
{
    {
        UiExtractFixture fixture;
        const Entity canvas = fixture.MakeCanvas(0);
        Entity field = fixture.MakeText(canvas, {200.0f, 120.0f}, {200.0f, 40.0f}, "");
        // Z に 30 度。
        field.Get<SDEngine::Scene::Transform>().local_rotation = {0.0f, 0.0f, 0.25881905f, 0.96592583f};
        field.Add(MakeFieldDraw(fixture));
        fixture.Update();
        const auto& ui = SDEngine::GetRenderExtractContext().ui;

        REQUIRE(ui.images.size() == 2);
        REQUIRE(ui.texts.size() == 1);
        // 四隅の最小と最大で作る実装では、X が 103.40〜296.60 になる。Canvas の Y は 52.68〜187.32。
        for (const SDEngine::RenderPipeline::UiClip& clip : {ui.images[0].clip, ui.images[1].clip, ui.texts[0].clip})
        {
            CheckFieldClip(clip, {123.40f, 892.68f}, {276.60f, 1027.32f});
        }
    }
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity field = fixture.MakeText(canvas, {200.0f, 120.0f}, {200.0f, 40.0f}, "");
    // Z に 90 度。2 つの角の左右が入れ替わるので、全部が切り取られる。
    field.Get<SDEngine::Scene::Transform>().local_rotation = {0.0f, 0.0f, 0.70710678f, 0.70710678f};
    field.Add(MakeFieldDraw(fixture));
    fixture.Update();
    CHECK(SDEngine::GetRenderExtractContext().ui.order.empty());
    CHECK(SDEngine::GetRenderExtractContext().ui.images.empty());
    CHECK(SDEngine::GetRenderExtractContext().ui.texts.empty());
}

TEST_CASE("ui extract: input field underlines are drawn between the text and the caret")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    // 枠は X 150〜250、Y 0〜300。Text Component は X 100〜300、Y 100〜140。
    Entity mask = fixture.Make(&canvas);
    mask.Add(RectTransform{.anchor_min = {0.0f, 0.0f},
                           .anchor_max = {0.0f, 0.0f},
                           .anchored_position = {200.0f, 150.0f},
                           .size_delta = {100.0f, 300.0f}});
    mask.Add(SDEngine::Scene::RectMask2D{});
    Entity field = fixture.MakeText(mask, {50.0f, 120.0f}, {200.0f, 40.0f}, "");
    field.Get<Text>().color = {0.2f, 0.4f, 0.6f, 1.0f};
    UiInputFieldDraw draw = MakeFieldDraw(fixture);
    draw.offset = {10.0f, 0.0f};
    // 2 本目は、親の枠の右の辺（局所座標の X 50）をまたぐ。
    draw.underlines = {UiRect{.min = {-10.0f, -12.0f}, .size = {20.0f, 1.0f}},
                       UiRect{.min = {40.0f, -12.0f}, .size = {30.0f, 2.0f}}};
    field.Add(draw);
    fixture.Update();
    const auto& ui = SDEngine::GetRenderExtractContext().ui;

    // 下線を字の奥か、カーソルの手前より後ろに描く実装では、順が変わる。
    constexpr UiDrawKind KINDS[] = {UiDrawKind::Image, UiDrawKind::Text, UiDrawKind::Image, UiDrawKind::Image,
                                    UiDrawKind::Image};
    REQUIRE(ui.order.size() == std::size(KINDS));
    for (size_t index = 0; index < std::size(KINDS); ++index)
    {
        CAPTURE(index);
        CHECK(ui.order[index].kind == KINDS[index]);
    }
    const auto image_at = [&ui](size_t index) -> const UiImageItem& { return ui.images[ui.order[index].index]; };
    // 四角は、ずらす量を足したあとの値で渡される。もう一度足さない。
    CheckFloat2(image_at(0).rect_min, {-20.0f, -10.0f});
    CheckFloat2(image_at(2).rect_min, {-10.0f, -12.0f});
    CheckFloat2(image_at(2).rect_size, {20.0f, 1.0f});
    CheckFloat2(image_at(3).rect_min, {40.0f, -12.0f});
    CheckFloat2(image_at(3).rect_size, {30.0f, 2.0f});
    CheckFloat2(image_at(4).rect_min, {0.0f, -10.0f});
    CheckFloat2(image_at(4).rect_size, {2.0f, 20.0f});
    for (const size_t index : {size_t{2}, size_t{3}})
    {
        CAPTURE(index);
        // 選択の色ではなく、字の色。
        CHECK(image_at(index).color.x == 0.2f);
        CHECK(image_at(index).color.y == 0.4f);
        CHECK(image_at(index).color.z == 0.6f);
        CHECK(image_at(index).color.w == 1.0f);
        CheckFieldClip(image_at(index).clip, {150.0f, 940.0f}, {250.0f, 980.0f});
    }
}

// World Space の Canvas の一覧。期待値は、Transform の式を手で計算した値。
namespace
{
    constexpr float WORLD_TOLERANCE = 0.001f;

    // 400 x 200、pivot は中央、位置 (1, 2, 5)、Y に 90 度、拡大 0.01。
    Entity MakeTurnedWorldCanvas(UiExtractFixture& fixture)
    {
        Entity canvas = fixture.Make();
        canvas.Get<SDEngine::Scene::Transform>() = {.local_position = {1.0f, 2.0f, 5.0f},
                                                    .local_rotation = {0.0f, 0.70710678f, 0.0f, 0.70710678f},
                                                    .local_scale = {0.01f, 0.01f, 0.01f}};
        canvas.Add(RectTransform{.size_delta = {400.0f, 200.0f}});
        canvas.Add(Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
        return canvas;
    }

    SDEngine::Float3 MovePixel(const SDEngine::Matrix4x4& matrix, float x, float y)
    {
        return {x * matrix.m[0][0] + y * matrix.m[1][0] + matrix.m[3][0],
                x * matrix.m[0][1] + y * matrix.m[1][1] + matrix.m[3][1],
                x * matrix.m[0][2] + y * matrix.m[1][2] + matrix.m[3][2]};
    }

    void CheckFloat3(const SDEngine::Float3& actual, const SDEngine::Float3& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= WORLD_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= WORLD_TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= WORLD_TOLERANCE);
    }
}

TEST_CASE("ui world extract: pixel to world")
{
    UiExtractFixture fixture;
    const Entity canvas = MakeTurnedWorldCanvas(fixture);
    fixture.MakeImage(canvas, {200.0f, 100.0f}, {400.0f, 200.0f}, 1.0f);
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(ui.world_canvases.size() == 1);
    const SDEngine::Matrix4x4& matrix = ui.world_canvases[0].pixel_to_world;
    // px は左上が原点。Canvas の左上と右下。
    CheckFloat3(MovePixel(matrix, 0.0f, 0.0f), {1.0f, 3.0f, 7.0f});
    CheckFloat3(MovePixel(matrix, 400.0f, 200.0f), {1.0f, 1.0f, 3.0f});
    CheckFloat3(ui.world_canvases[0].center, {1.0f, 2.0f, 5.0f});
}

TEST_CASE("ui world extract: tilted child has depth")
{
    UiExtractFixture fixture;
    const Entity canvas = MakeTurnedWorldCanvas(fixture);
    const Entity image = fixture.MakeImage(canvas, {200.0f, 100.0f}, {100.0f, 50.0f}, 1.0f);
    // X に 90 度。要素の上（+Y）が、Canvas の奥（+Z）を向く。
    image.Get<SDEngine::Scene::Transform>().local_rotation = {0.70710678f, 0.0f, 0.0f, 0.70710678f};
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(ui.world_images.size() == 1);
    std::vector<SDEngine::RenderPipeline::UiVertex> vertices;
    SDEngine::RenderPipeline::AppendUiImage(ui.world_images[0], {}, vertices);
    // 左下、左上、右上、左下、右上、右下の順。
    REQUIRE(vertices.size() == 6);
    const float expected[] = {-25.0f, 25.0f, 25.0f, -25.0f, 25.0f, -25.0f};
    for (size_t index = 0; index < vertices.size(); ++index)
    {
        CAPTURE(index);
        CHECK(std::abs(vertices[index].depth - expected[index]) <= WORLD_TOLERANCE);
    }
}

TEST_CASE("ui world extract: clipped vertices keep the depth")
{
    UiExtractFixture fixture;
    const Entity canvas = MakeTurnedWorldCanvas(fixture);
    const Entity mask = fixture.Make(&canvas);
    mask.Add(RectTransform{.size_delta = {100.0f, 12.5f}});
    mask.Add(SDEngine::Scene::RectMask2D{});
    const Entity image = fixture.Make(&mask);
    image.Add(RectTransform{.size_delta = {100.0f, 50.0f}});
    image.Add(Image{});
    // X に 60 度。Canvas の面では高さ 25 に見え、奥行きは上下の辺で ±21.65。
    image.Get<SDEngine::Scene::Transform>().local_rotation = {0.5f, 0.0f, 0.0f, 0.8660254f};
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(ui.world_images.size() == 1);
    REQUIRE(ui.world_images[0].clip.enabled);
    std::vector<SDEngine::RenderPipeline::UiVertex> vertices;
    SDEngine::RenderPipeline::AppendUiImage(ui.world_images[0], {}, vertices);
    REQUIRE(vertices.size() >= 6);
    // 枠は Canvas の px の y 93.75〜106.25。切った辺の奥行きは、6.25 / cos(60°) * sin(60°) = 10.825。
    for (const auto& vertex : vertices)
    {
        CAPTURE(vertex.position.y);
        const bool is_top = std::abs(vertex.position.y - 93.75f) <= PIXEL_TOLERANCE;
        const bool is_bottom = std::abs(vertex.position.y - 106.25f) <= PIXEL_TOLERANCE;
        REQUIRE((is_top || is_bottom));
        CHECK(std::abs(vertex.depth - (is_top ? 10.825f : -10.825f)) <= WORLD_TOLERANCE);
    }
}

TEST_CASE("ui world extract: lists are separate")
{
    UiExtractFixture fixture;
    const Entity overlay = fixture.MakeCanvas(0);
    fixture.MakeImage(overlay, {100.0f, 100.0f}, {50.0f, 50.0f}, 0.25f);
    const Entity world = MakeTurnedWorldCanvas(fixture);
    world.Get<Canvas>().sorting_order = 7;
    fixture.MakeImage(world, {200.0f, 100.0f}, {50.0f, 50.0f}, 0.75f);
    const auto& images = fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(images.size() == 1);
    CHECK(images[0].color.x == 0.25f);
    CHECK(ui.order.size() == 1);
    // 画面の UI は奥行きを持たない。
    CHECK(images[0].to_pixel.to_depth == SDEngine::Float3{});
    REQUIRE(ui.world_images.size() == 1);
    CHECK(ui.world_images[0].color.x == 0.75f);
    REQUIRE(ui.world_canvases.size() == 1);
    CHECK(ui.world_canvases[0].first == 0);
    CHECK(ui.world_canvases[0].count == 1);
    CHECK(ui.world_canvases[0].sorting_order == 7);
    REQUIRE(ui.world_order.size() == 1);
    CHECK(ui.world_order[0] == SDEngine::RenderPipeline::UiDrawItem{SDEngine::RenderPipeline::UiDrawKind::Image, 0});
    // Canvas の px。高さ 200 の Canvas の中央。
    CheckFloat2(ui.world_images[0].to_pixel.origin, {200.0f, 100.0f});
}

TEST_CASE("ui world extract: world only is not screen ui")
{
    UiExtractFixture fixture;
    const Entity world = MakeTurnedWorldCanvas(fixture);
    fixture.MakeImage(world, {200.0f, 100.0f}, {50.0f, 50.0f}, 1.0f);
    fixture.MakeText(world, {200.0f, 100.0f}, {200.0f, 50.0f}, "A");
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    CHECK(ui.world_canvases.size() == 1);
    CHECK(ui.world_canvases[0].count == 2);
    CHECK(ui.world_texts.size() == 1);
    // Main Camera の無い窓が、UI だけの画面に切り替わらない（App::HasUi は、この IsEmpty だけで決める）。
    CHECK(ui.IsEmpty());
}

TEST_CASE("ui world extract: canvas with a broken matrix is left out")
{
    UiExtractFixture fixture;
    const Entity world = MakeTurnedWorldCanvas(fixture);
    world.Get<SDEngine::Scene::Transform>().local_scale.x = std::numeric_limits<float>::infinity();
    fixture.MakeImage(world, {200.0f, 100.0f}, {50.0f, 50.0f}, 1.0f);
    const auto& images = fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    CHECK(images.empty());
    CHECK(ui.world_images.empty());
    CHECK(ui.world_canvases.empty());
}

namespace
{
    // 400 x 200、pivot は中央、回転なし、拡大 0.01。位置は (0, 0, z)。
    Entity MakeFacingWorldCanvas(UiExtractFixture& fixture, float z)
    {
        Entity canvas = fixture.Make();
        canvas.Get<SDEngine::Scene::Transform>().local_position = {0.0f, 0.0f, z};
        canvas.Get<SDEngine::Scene::Transform>().local_scale = {0.01f, 0.01f, 0.01f};
        canvas.Add(RectTransform{.size_delta = {400.0f, 200.0f}});
        canvas.Add(Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
        return canvas;
    }

    void CheckPicked(UiExtractFixture& fixture, const SDEngine::RenderPipeline::UiPickItem& item,
                     const Entity& expected)
    {
        const auto found = fixture.scene.FindEntityByPickId(item.entity_id);
        REQUIRE(found.has_value());
        CHECK(found->GetGuid() == expected.GetGuid());
    }
}

TEST_CASE("ui world extract: pick items carry the entity")
{
    UiExtractFixture fixture;
    const Entity canvas = MakeTurnedWorldCanvas(fixture);
    const Entity image = fixture.MakeImage(canvas, {100.0f, 150.0f}, {50.0f, 50.0f}, 1.0f);
    const Entity text = fixture.MakeText(canvas, {300.0f, 150.0f}, {100.0f, 50.0f}, "A");
    const Entity inactive = fixture.MakeImage(canvas, {100.0f, 50.0f}, {50.0f, 50.0f}, 1.0f);
    inactive.Get<EntityInfo>().is_active = false;
    const Entity hidden = fixture.MakeImage(canvas, {200.0f, 50.0f}, {50.0f, 50.0f}, 1.0f);
    SDEngine::Scene::UiGraphicTint tint;
    tint.is_hidden = true;
    hidden.Add(tint);
    Entity plain = fixture.Make(&canvas);
    plain.Add(RectTransform{.size_delta = {50.0f, 50.0f}});
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(ui.world_pick_items.size() == 2);
    CheckPicked(fixture, ui.world_pick_items[0], image);
    CheckPicked(fixture, ui.world_pick_items[1], text);
    REQUIRE(ui.world_pick_canvases.size() == 1);
    CHECK(ui.world_pick_canvases[0].first == 0);
    CHECK(ui.world_pick_canvases[0].count == 2);
}

TEST_CASE("ui world extract: empty text keeps its canvas")
{
    UiExtractFixture fixture;
    MakeFacingWorldCanvas(fixture, 1.0f);
    const Entity b = MakeFacingWorldCanvas(fixture, 2.0f);
    const Entity c = MakeFacingWorldCanvas(fixture, 3.0f);
    const Entity text = fixture.MakeText(b, {200.0f, 100.0f}, {100.0f, 50.0f}, "");
    const Entity image = fixture.MakeImage(c, {200.0f, 100.0f}, {100.0f, 50.0f}, 1.0f);
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(ui.world_canvases.size() == 1);
    CHECK(std::abs(ui.world_canvases[0].center.z - 3.0f) <= WORLD_TOLERANCE);
    REQUIRE(ui.world_pick_canvases.size() == 2);
    CHECK(std::abs(ui.world_pick_canvases[0].center.z - 2.0f) <= WORLD_TOLERANCE);
    CHECK(std::abs(ui.world_pick_canvases[1].center.z - 3.0f) <= WORLD_TOLERANCE);
    CHECK(ui.world_pick_canvases[0].first == 0);
    CHECK(ui.world_pick_canvases[0].count == 1);
    CHECK(ui.world_pick_canvases[1].first == 1);
    CHECK(ui.world_pick_canvases[1].count == 1);
    REQUIRE(ui.world_pick_items.size() == 2);
    CheckPicked(fixture, ui.world_pick_items[0], text);
    CheckPicked(fixture, ui.world_pick_items[1], image);
}

TEST_CASE("ui world extract: pick corners and clip")
{
    UiExtractFixture fixture;
    const Entity canvas = MakeTurnedWorldCanvas(fixture);
    fixture.MakeImage(canvas, {150.0f, 80.0f}, {100.0f, 50.0f}, 1.0f);
    const Entity tilted = fixture.MakeImage(canvas, {200.0f, 100.0f}, {100.0f, 50.0f}, 1.0f);
    // X に 90 度。要素の上（+Y）が、Canvas の奥（+Z）を向く。
    tilted.Get<SDEngine::Scene::Transform>().local_rotation = {0.70710678f, 0.0f, 0.0f, 0.70710678f};
    Entity mask = fixture.Make(&canvas);
    mask.Add(RectTransform{.anchor_min = {0.5f, 0.5f},
                           .anchor_max = {0.5f, 0.5f},
                           .anchored_position = {0.0f, 20.0f},
                           .size_delta = {100.0f, 60.0f}});
    mask.Add(SDEngine::Scene::RectMask2D{});
    Entity masked = fixture.Make(&mask);
    masked.Add(RectTransform{.anchor_min = {0.5f, 0.5f}, .anchor_max = {0.5f, 0.5f}, .size_delta = {100.0f, 100.0f}});
    masked.Add(Image{});
    fixture.Update();

    const auto& ui = SDEngine::GetRenderExtractContext().ui;
    REQUIRE(ui.world_pick_items.size() == 3);
    // 左下、左上、右上、右下の順。
    const SDEngine::Float3 expected[3][4] = {
        {{100.0f, 145.0f, 0.0f}, {100.0f, 95.0f, 0.0f}, {200.0f, 95.0f, 0.0f}, {200.0f, 145.0f, 0.0f}},
        {{150.0f, 100.0f, -25.0f}, {150.0f, 100.0f, 25.0f}, {250.0f, 100.0f, 25.0f}, {250.0f, 100.0f, -25.0f}},
        {{150.0f, 130.0f, 0.0f}, {150.0f, 30.0f, 0.0f}, {250.0f, 30.0f, 0.0f}, {250.0f, 130.0f, 0.0f}}};
    for (size_t item = 0; item < 3; ++item)
    {
        for (size_t corner = 0; corner < 4; ++corner)
        {
            CAPTURE(item);
            CAPTURE(corner);
            const SDEngine::Float3& actual = ui.world_pick_items[item].corners[corner];
            CHECK(std::abs(actual.x - expected[item][corner].x) <= PIXEL_TOLERANCE);
            CHECK(std::abs(actual.y - expected[item][corner].y) <= PIXEL_TOLERANCE);
            CHECK(std::abs(actual.z - expected[item][corner].z) <= PIXEL_TOLERANCE);
        }
    }
    CHECK_FALSE(ui.world_pick_items[0].clip.enabled);
    CHECK_FALSE(ui.world_pick_items[1].clip.enabled);
    REQUIRE(ui.world_pick_items[2].clip.enabled);
    CheckFloat2(ui.world_pick_items[2].clip.min, {150.0f, 50.0f});
    CheckFloat2(ui.world_pick_items[2].clip.max, {250.0f, 110.0f});
}
