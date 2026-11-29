#include "pch.h"

#include "RenderPipeline/PostProcess/Overrides/MotionBlur.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(MotionBlurMode, CameraOnly, CameraAndObjects)
    SDENGINE_ENUM(MotionBlurQuality, Low, Medium, High)

    SDENGINE_VOLUME_COMPONENT(MotionBlur, "Post-processing", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(quality), SDENGINE_VOLUME_FIELD(intensity),
                              SDENGINE_VOLUME_FIELD(clamp))
}
