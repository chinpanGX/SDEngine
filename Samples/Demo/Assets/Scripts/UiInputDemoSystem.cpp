#include "UiInputDemoSystem.h"

#include <optional>
#include <string>

#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/Text.h"
#include "UiInputDemo.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(UiInputDemoSystem, FrameTiming::Simulation)

    namespace
    {
        // 参照の指す先。空の参照、無いエンティティ、T を持たないエンティティは空。
        template <typename T> std::optional<Entity> FindWith(Scene& scene, const EntityRef& reference)
        {
            if (reference.guid == Guid{})
            {
                return std::nullopt;
            }
            const std::optional<Entity> found = scene.FindEntity(reference.guid);
            return found.has_value() && found->Has<T>() ? found : std::nullopt;
        }
    }

    void UiInputDemoSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        scene.ForEach<UiInputDemo>([&scene](Entity entity) {
            const UiInputDemo& demo = entity.Read<UiInputDemo>();
            const std::optional<Entity> input_field = FindWith<InputField>(scene, demo.input_field);
            if (!input_field.has_value() || !WasSubmitted(*input_field))
            {
                return;
            }
            const std::string& name = input_field->Read<InputField>().text;
            std::optional<Entity> greeting = FindWith<Text>(scene, demo.greeting_text);
            if (!name.empty() && greeting.has_value())
            {
                greeting->Get<Text>().text = "こんにちは、" + name + "さん";
            }
        });
    }
}
