#include "pch.h"
#include "Scene/UI/UiSliderVisualSystem.h"

#include <cmath>

#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/SliderMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 軸の low〜high を占めるアンカー。もう一方の軸は、親の全部。
        [[nodiscard]] UiDrivenAnchors MakeAnchors(SliderDirection direction, float low, float high)
        {
            if (IsReversed(direction))
            {
                const float reversed_low = 1.0f - high;
                high = 1.0f - low;
                low = reversed_low;
            }
            if (IsVertical(direction))
            {
                return {.anchor_min = {0.0f, low}, .anchor_max = {1.0f, high}, .visited = true};
            }
            return {.anchor_min = {low, 0.0f}, .anchor_max = {high, 1.0f}, .visited = true};
        }
    }

    SDENGINE_SYSTEM(UiSliderVisualSystem, FrameTiming::Presentation, .before = {"UiLayoutSystem"},
                    .run_mode = SystemRunMode::Always)

    void UiSliderVisualSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        const bool is_playing = GetUiPlayMode(context) == UiPlayMode::Playing;
        this->missing.clear();
        this->stale.clear();
        scene.ForEach<Slider>([&](Entity entity) {
            const Slider& slider = entity.Read<Slider>();
            if (is_playing)
            {
                const float value = SanitizeSliderValue(slider, slider.value);
                // NaN は自分とも等しくないので、書くと毎フレーム変わったことになる。
                if (value != slider.value && !std::isnan(value))
                {
                    entity.Get<Slider>().value = value;
                }
            }
            const float ratio = GetSliderRatio(slider);
            // 塗りとつまみが同じエンティティなら、あとに書くつまみの値が残る。
            this->WriteAnchors(scene, slider.fill_rect.guid, MakeAnchors(slider.direction, 0.0f, ratio));
            this->WriteAnchors(scene, slider.handle_rect.guid, MakeAnchors(slider.direction, ratio, ratio));
        });
        // 回している途中で付け外しすると並びが変わるので、あとで変える。
        for (const MissingAnchors& added : this->missing)
        {
            const Entity part = *scene.FindEntity(added.part);
            // 同じ参照先が 2 回入っていることがある。
            if (part.Has<UiDrivenAnchors>())
            {
                part.Get<UiDrivenAnchors>() = added.anchors;
            }
            else
            {
                part.Add(added.anchors);
            }
        }

        scene.ForEach<UiDrivenAnchors>([this](Entity entity) {
            UiDrivenAnchors& anchors = entity.Get<UiDrivenAnchors>();
            if (!anchors.visited)
            {
                this->stale.push_back(entity.GetGuid());
            }
            anchors.visited = false;
        });
        for (const Guid& guid : this->stale)
        {
            scene.FindEntity(guid)->Remove<UiDrivenAnchors>();
        }
    }

    void UiSliderVisualSystem::WriteAnchors(Scene& scene, const Guid& part, const UiDrivenAnchors& anchors)
    {
        const std::optional<Entity> entity = scene.FindEntity(part);
        if (!entity || !entity->Has<RectTransform>())
        {
            return;
        }
        if (entity->Has<UiDrivenAnchors>())
        {
            entity->Get<UiDrivenAnchors>() = anchors;
        }
        else
        {
            this->missing.push_back({part, anchors});
        }
    }
}
