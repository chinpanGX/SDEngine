#pragma once

#include <cstdint>
#include <optional>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"
#include "Scene/UI/UiScreenSize.h"

// Scene View の UI の編集のテストが共有する準備。
// ビューは 800×800、縦の画角は 90 度、カメラは (400, 400, −400) から +Z を向く。
// このとき、ビューの px (x, y) は、板（z=0）の (x, 800 − y) に当たる。
namespace SDEngine::Tests
{
    inline constexpr uint32_t UI_VIEW_SIZE = 800;

    [[nodiscard]] inline RenderPipeline::Camera MakeUiBoardCamera()
    {
        RenderPipeline::Camera camera;
        camera.position = {400.0f, 400.0f, -400.0f};
        camera.fov_y = 1.57079633f;
        return camera;
    }

    // 画面の中央に出る 200×100 の要素（ビューの x 300〜500、y 350〜450）。
    [[nodiscard]] inline Scene::RectTransform MakeCenteredRect()
    {
        return Scene::RectTransform{.size_delta = {200.0f, 100.0f}};
    }

    struct UiSceneFixture
    {
        Scene::Scene scene;
        Scene::UiLayoutSystem system;
        uint32_t next_id = 1;

        UiSceneFixture()
        {
            this->scene.SetUiScreenSize(Scene::UiScreenSize{UI_VIEW_SIZE, UI_VIEW_SIZE});
        }

        // parent の最後の子として作る。
        Scene::Entity Make(std::optional<Scene::Entity> parent = std::nullopt, const Scene::Transform& transform = {})
        {
            Scene::Entity entity = *this->scene.CreateEntity(TestGuid(this->next_id++));
            entity.Add(Scene::EntityInfo{});
            entity.Add(transform);
            if (parent)
            {
                const uint32_t index = parent->Has<Scene::Children>()
                                           ? static_cast<uint32_t>(parent->Read<Scene::Children>().children.size())
                                           : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        Scene::Entity MakeCanvas(const Scene::Canvas& canvas = {})
        {
            Scene::Entity entity = this->Make();
            entity.Add(canvas);
            return entity;
        }

        // UI の 1 単位が 2 px になる Canvas。
        Scene::Entity MakeCanvasWithScaleTwo()
        {
            Scene::Entity entity = this->MakeCanvas();
            entity.Add(Scene::CanvasScaler{.ui_scale_mode = Scene::CanvasScaleMode::ScaleWithScreenSize,
                                           .reference_resolution = {400.0f, 400.0f}});
            return entity;
        }

        // Rect Transform だけを持つ要素（描くものが無い）。
        Scene::Entity MakeRect(Scene::Entity parent, const Scene::RectTransform& rect = MakeCenteredRect(),
                               const Scene::Transform& transform = {})
        {
            Scene::Entity entity = this->Make(parent, transform);
            entity.Add(rect);
            return entity;
        }

        // Image を持つ要素。
        Scene::Entity MakeImage(Scene::Entity parent, const Scene::RectTransform& rect = MakeCenteredRect(),
                                const Scene::Transform& transform = {})
        {
            Scene::Entity entity = this->MakeRect(parent, rect, transform);
            entity.Add(Scene::Image{});
            return entity;
        }

        void Update()
        {
            this->system.Update(this->scene);
        }
    };

    struct UiLayoutChild
    {
        Scene::Entity parent;
        Scene::Entity child;
    };

    // 縦の Layout Group の親（中央の 400×400。Control Child Size と Child Force Expand は幅だけ真）と、その子。
    // 子の保存した値は、位置 (7, 9)、大きさ 200×100。並べると 400×100 になり、ビューの x 200〜600、y 200〜300 に出る。
    // 部品が決めるのは、位置の X と Y、幅。
    [[nodiscard]] inline UiLayoutChild MakeUiLayoutChild(UiSceneFixture& fixture, Scene::Entity canvas)
    {
        Scene::Entity parent = fixture.MakeRect(canvas, Scene::RectTransform{.size_delta = {400.0f, 400.0f}});
        Scene::VerticalLayoutGroup group;
        group.child_alignment = Scene::LayoutChildAlignment::UpperLeft;
        group.child_control_width = true;
        group.child_control_height = false;
        group.child_force_expand_width = true;
        group.child_force_expand_height = false;
        parent.Add(group);
        return {parent, fixture.MakeRect(parent, Scene::RectTransform{.anchored_position = {7.0f, 9.0f},
                                                                      .size_delta = {200.0f, 100.0f}})};
    }
}
