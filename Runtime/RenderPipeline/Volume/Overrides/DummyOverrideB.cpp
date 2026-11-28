#include "pch.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideB.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    // Enum は、SDENGINE_VOLUME_COMPONENT より前に登録する（VolumeParameter.h）。
    SDENGINE_ENUM(DummyBlendMode, Add, Multiply, Screen)

    // DummyOverrideA と同じく、Add Override にだけ出す。カテゴリは D-PH-15（既存の Post-processing）。
    SDENGINE_VOLUME_COMPONENT(DummyOverrideB, "Post-processing", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(mask), SDENGINE_VOLUME_FIELD(response),
                              SDENGINE_VOLUME_FIELD(center), SDENGINE_VOLUME_FIELD(tint))
}
