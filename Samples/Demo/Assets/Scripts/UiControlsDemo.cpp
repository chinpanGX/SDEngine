#include "UiControlsDemo.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(UiControlsDemo, "UI", ClassId::Script, SDENGINE_FIELD(button, .required_components = {"Button"}),
                       SDENGINE_FIELD(toggle, .required_components = {"Toggle"}),
                       SDENGINE_FIELD(slider, .required_components = {"Slider"}),
                       SDENGINE_FIELD(button_text, .required_components = {"Text"}),
                       SDENGINE_FIELD(toggle_text, .required_components = {"Text"}),
                       SDENGINE_FIELD(slider_text, .required_components = {"Text"}))
}
