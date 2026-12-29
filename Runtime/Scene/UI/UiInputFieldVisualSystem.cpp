#include "pch.h"
#include "Scene/UI/UiInputFieldVisualSystem.h"

#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/UiGraphicTint.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(UiInputFieldVisualSystem, FrameTiming::Presentation, .before = {"UiSelectableColorSystem"},
                    .run_mode = SystemRunMode::Always)

    void UiInputFieldVisualSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        scene.ForEach<InputField>([&scene](Entity entity) {
            const InputField& field = entity.Read<InputField>();
            if (!field.enabled)
            {
                return;
            }
            const std::optional<Entity> placeholder = scene.FindEntity(field.placeholder.guid);
            if (!placeholder)
            {
                return;
            }
            const bool is_hidden = !field.text.empty() || IsEditing(entity);
            if (!placeholder->Has<UiGraphicTint>())
            {
                placeholder->Add(UiGraphicTint{});
            }
            // 書かないフレームは UiSelectableColorSystem が見える形に戻すので、値が同じでも毎フレーム書く。
            UiGraphicTint& tint = placeholder->Get<UiGraphicTint>();
            tint.is_hidden = is_hidden;
            tint.has_hidden = true;
        });
    }
}
