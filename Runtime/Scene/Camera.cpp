#include "pch.h"
#include "Scene/Camera.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(CameraProjection, Perspective, Orthographic)
    SDENGINE_ENUM(CameraBackgroundType, Skybox, SolidColor)
    // 並びが Inspector の選択肢の順（None、FXAA、TAA）になる。保存の値は enum の明示の値（0、2、1）。
    // 表示名は、下の antialiasing の enum_labels で URP の Camera の項目名に合わせる。
    SDENGINE_ENUM(CameraAntialiasing, None, FastApproximateAntiAliasing, TemporalAntiAliasing)

    // aperture、shutter_speed、iso
    // のファイル上の名前（m_Aperture、m_ShutterSpeed、m_Iso）と既定値（16、0.005、200）は、 Unity 6000.6.10f1 の URP
    // の空のテンプレート（com.unity.template.urp-blank-17.2.6）の SampleScene.unity の Camera で確かめた。
    // antialiasing のファイル上の名前（m_Antialiasing）は、URP の UniversalAdditionalCameraData の欄の名前に
    // 合わせた。
    SDENGINE_COMPONENT(Camera, "Rendering", ClassId::Camera, SDENGINE_FIELD(enabled), SDENGINE_FIELD(background_type),
                       SDENGINE_FIELD(background_color), SDENGINE_FIELD(projection),
                       SDENGINE_FIELD(field_of_view, .range = FieldRange{1.0f, 179.0f}),
                       SDENGINE_FIELD(near_clip_plane, .header = "Clipping Planes"), SDENGINE_FIELD(far_clip_plane),
                       SDENGINE_FIELD(volume_mask), SDENGINE_FIELD(aperture), SDENGINE_FIELD(shutter_speed),
                       SDENGINE_FIELD(iso), SDENGINE_FIELD(dithering),
                       SDENGINE_FIELD(antialiasing, .enum_labels = {"None", "Fast Approximate Anti-aliasing (FXAA)",
                                                                    "Temporal Anti-aliasing (TAA)"}))
}
