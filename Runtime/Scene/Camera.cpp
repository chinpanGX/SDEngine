#include "pch.h"
#include "Scene/Camera.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(CameraProjection, Perspective, Orthographic)

    SDENGINE_COMPONENT(Camera, "Rendering", ClassId::Camera, SDENGINE_FIELD(enabled), SDENGINE_FIELD(projection),
                       SDENGINE_FIELD(field_of_view, .range = FieldRange{1.0f, 179.0f}),
                       SDENGINE_FIELD(near_clip_plane, .header = "Clipping Planes"), SDENGINE_FIELD(far_clip_plane),
                       SDENGINE_FIELD(volume_mask))
}
