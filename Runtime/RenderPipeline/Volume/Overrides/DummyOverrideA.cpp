#include "pch.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"

#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    // Add Component には出さず、Add Override にだけ出す（SDENGINE_VOLUME_COMPONENT。D-VOL-14）。カテゴリは D-PH-15。
    SDENGINE_VOLUME_COMPONENT(DummyOverrideA, "Post-processing", SDENGINE_VOLUME_FIELD(strength),
                              SDENGINE_VOLUME_FIELD(flag), SDENGINE_VOLUME_FIELD(amount),
                              SDENGINE_VOLUME_FIELD(floor_value), SDENGINE_VOLUME_FIELD(tint))
}
