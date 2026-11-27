#include "pch.h"
#include "RenderPipeline/Volume/Overrides/AerialPerspective.h"

#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(AerialPerspective, "Sky", SDENGINE_VOLUME_FIELD(enabled))

    bool ShouldAddAerialPerspectivePasses(const VolumeStack& stack)
    {
        // スタックの override_state は、どれかの Profile がこのパラメータを上書きしたときだけ true（VolumeManager）。
        const BoolParameter& enabled = stack.Get<AerialPerspective>().enabled;
        return enabled.override_state && enabled.value;
    }
}
