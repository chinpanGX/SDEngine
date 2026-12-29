#include "pch.h"
#include "Scene/UI/InputField.h"

#include "Asset/Font/TextLayout.h"
#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/UiInputFieldDraw.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(InputContentType, Standard, Integer, Decimal, Password)
    SDENGINE_ENUM(InputLineType, SingleLine, MultiLine)

    // Unity の Input Field はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(InputField, "UI", ClassId::Script, SDENGINE_SELECTABLE_FIELDS,
                       SDENGINE_FIELD(text_component, .required_components = {"Text"}), SDENGINE_FIELD(placeholder),
                       SDENGINE_FIELD(text), SDENGINE_FIELD(character_limit, .min = 0.0f), SDENGINE_FIELD(content_type),
                       SDENGINE_FIELD(line_type), SDENGINE_FIELD(read_only))

    SDENGINE_RUNTIME_ONLY_COMPONENT(InputFieldState, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiInputFieldDraw, ClassId::Script)
}
