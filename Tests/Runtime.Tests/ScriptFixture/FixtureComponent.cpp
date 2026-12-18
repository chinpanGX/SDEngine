#include <cstdint>
#include <string>

#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace ScriptFixture
{
    // スクリプトの DLL の中だけにある型。テストの exe は、この型を名前でだけ扱う。
    struct FixtureComponent
    {
        float speed = 1.5f;
        int32_t count = 3;
        std::string label = "fixture";
    };

    SDENGINE_COMPONENT(FixtureComponent, "Script", SDEngine::ClassId::Script, SDENGINE_FIELD(speed),
                       SDENGINE_FIELD(count), SDENGINE_FIELD(label))
}
