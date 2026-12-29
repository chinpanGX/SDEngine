#include "UiInputDemo.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(UiInputDemo, "UI", ClassId::Script,
                       SDENGINE_FIELD(input_field, .required_components = {"InputField"}),
                       SDENGINE_FIELD(greeting_text, .required_components = {"Text"}))
}
