#include "pch.h"
#include "Scene/UI/UiToggleVisualSystem.h"

#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/ToggleGroup.h"
#include "Scene/UI/ToggleState.h"
#include "Scene/UI/UiGraphicTint.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] bool WasOn(Entity toggle)
        {
            return toggle.Has<ToggleState>() ? toggle.Read<ToggleState>().was_on : toggle.Read<Toggle>().is_on;
        }

        // 根の順、子の順に深さ優先でたどり、is_match が真になる最初のエンティティを返す。
        template <typename Match>
        [[nodiscard]] std::optional<Entity> FindFirstInHierarchy(Scene& scene, std::vector<Guid>& stack,
                                                                 const Match& is_match)
        {
            const std::span<const Guid> roots = scene.GetRootGuids();
            // 前のものから取り出すために、後ろから積む。
            stack.assign(roots.rbegin(), roots.rend());
            while (!stack.empty())
            {
                const std::optional<Entity> entity = scene.FindEntity(stack.back());
                stack.pop_back();
                if (!entity)
                {
                    continue;
                }
                if (is_match(*entity))
                {
                    return entity;
                }
                if (entity->Has<Children>())
                {
                    const std::vector<Guid>& children = entity->Read<Children>().children;
                    stack.insert(stack.end(), children.rbegin(), children.rend());
                }
            }
            return std::nullopt;
        }

        // グループの中のオンを 1 つに整える。操作ではないので、is_changed_by_user は変えない。
        void SettleGroup(Scene& scene, Entity group, std::vector<Guid>& stack)
        {
            const auto is_member = [&](Entity entity) {
                if (!entity.Has<Toggle>())
                {
                    return false;
                }
                const std::optional<Entity> found = FindToggleGroup(scene, entity);
                return found && found->GetGuid() == group.GetGuid();
            };
            uint32_t member_count = 0;
            uint32_t on_count = 0;
            uint32_t was_on_count = 0;
            uint32_t newly_on_count = 0;
            scene.ForEach<Toggle>([&](Entity entity) {
                if (!is_member(entity))
                {
                    return;
                }
                const bool is_on = entity.Read<Toggle>().is_on;
                const bool was_on = WasOn(entity);
                ++member_count;
                on_count += is_on ? 1u : 0u;
                was_on_count += was_on ? 1u : 0u;
                newly_on_count += is_on && !was_on ? 1u : 0u;
            });

            if (on_count >= 2)
            {
                const std::optional<Entity> keep = FindFirstInHierarchy(scene, stack, [&](Entity entity) {
                    return is_member(entity) && entity.Read<Toggle>().is_on && (newly_on_count == 0 || !WasOn(entity));
                });
                scene.ForEach<Toggle>([&](Entity entity) {
                    if (keep && entity.GetGuid() != keep->GetGuid() && entity.Read<Toggle>().is_on && is_member(entity))
                    {
                        entity.Get<Toggle>().is_on = false;
                    }
                });
            }
            else if (on_count == 0 && member_count > 0 && !group.Read<ToggleGroup>().allow_switch_off)
            {
                const std::optional<Entity> restored = FindFirstInHierarchy(scene, stack, [&](Entity entity) {
                    return is_member(entity) && (was_on_count == 0 || WasOn(entity));
                });
                if (restored)
                {
                    restored->Get<Toggle>().is_on = true;
                }
            }
        }

        void UpdateMark(Scene& scene, const Toggle& toggle)
        {
            const std::optional<Entity> graphic = scene.FindEntity(toggle.graphic.guid);
            if (!graphic)
            {
                return;
            }
            if (!graphic->Has<UiGraphicTint>())
            {
                graphic->Add(UiGraphicTint{});
            }
            // 書かないフレームは UiSelectableColorSystem が見える形に戻すので、値が同じでも毎フレーム書く。
            UiGraphicTint& tint = graphic->Get<UiGraphicTint>();
            tint.is_hidden = !toggle.is_on;
            tint.has_hidden = true;
        }
    }

    SDENGINE_SYSTEM(UiToggleVisualSystem, FrameTiming::Presentation, .before = {"UiSelectableColorSystem"},
                    .run_mode = SystemRunMode::Always)

    void UiToggleVisualSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        const UiPlayMode mode = GetUiPlayMode(context);
        if (mode == UiPlayMode::Playing)
        {
            scene.ForEach<ToggleGroup>([&](Entity group) { SettleGroup(scene, group, this->walk_stack); });
        }
        scene.ForEach<Toggle>([&](Entity entity) {
            const Toggle& toggle = entity.Read<Toggle>();
            // 一時停止中は写さない。止めているあいだに変えた値を、次に進めたフレームで見分けるため。
            if (mode != UiPlayMode::Paused && entity.Has<ToggleState>() &&
                entity.Read<ToggleState>().was_on != toggle.is_on)
            {
                entity.Get<ToggleState>().was_on = toggle.is_on;
            }
            UpdateMark(scene, toggle);
        });
    }
}
