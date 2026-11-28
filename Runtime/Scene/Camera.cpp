#include "pch.h"
#include "Scene/Camera.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(CameraProjection, Perspective, Orthographic)
    SDENGINE_ENUM(CameraBackgroundType, Skybox, SolidColor)

    // aperture、shutter_speed、iso
    // のファイル上の名前（m_Aperture、m_ShutterSpeed、m_Iso）と既定値（16、0.005、200）は、 Unity 6000.6.10f1 の URP
    // の空のテンプレート（com.unity.template.urp-blank-17.2.6）の SampleScene.unity の Camera で確かめた（D-ENG-61
    // (7)、FR-RND-02 の決めたこと 5）。
    SDENGINE_COMPONENT(Camera, "Rendering", ClassId::Camera, SDENGINE_FIELD(enabled), SDENGINE_FIELD(background_type),
                       SDENGINE_FIELD(background_color), SDENGINE_FIELD(projection),
                       SDENGINE_FIELD(field_of_view, .range = FieldRange{1.0f, 179.0f}),
                       SDENGINE_FIELD(near_clip_plane, .header = "Clipping Planes"), SDENGINE_FIELD(far_clip_plane),
                       SDENGINE_FIELD(volume_mask), SDENGINE_FIELD(aperture), SDENGINE_FIELD(shutter_speed),
                       SDENGINE_FIELD(iso), SDENGINE_FIELD(dithering))
}
