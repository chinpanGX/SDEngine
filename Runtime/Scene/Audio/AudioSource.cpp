#include "pch.h"
#include "Scene/Audio/AudioSource.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(AudioRolloffMode, Logarithmic, Linear, Custom)

    SDENGINE_COMPONENT(AudioSource, "Audio", ClassId::AudioSource, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(audio_clip, .asset_type = "AudioClip"),
                       SDENGINE_FIELD(output, .asset_type = "AudioMixerGroup", .omit_default = true),
                       SDENGINE_FIELD(mute), SDENGINE_FIELD(play_on_awake), SDENGINE_FIELD(loop),
                       SDENGINE_FIELD(priority, .range = FieldRange{0.0f, 256.0f}),
                       SDENGINE_FIELD(volume, .range = FieldRange{0.0f, 1.0f}),
                       SDENGINE_FIELD(pitch, .range = FieldRange{-3.0f, 3.0f}),
                       SDENGINE_FIELD(stereo_pan, .range = FieldRange{-1.0f, 1.0f}),
                       SDENGINE_FIELD(spatial_blend, .range = FieldRange{0.0f, 1.0f}, .omit_default = true),
                       SDENGINE_FIELD(doppler_level, .range = FieldRange{0.0f, 5.0f}, .omit_default = true),
                       SDENGINE_FIELD(spread, .range = FieldRange{0.0f, 360.0f}, .omit_default = true),
                       SDENGINE_FIELD(volume_rolloff, .omit_default = true),
                       SDENGINE_FIELD(min_distance, .min = 0.0f, .omit_default = true),
                       SDENGINE_FIELD(max_distance, .min = 0.0f, .omit_default = true),
                       SDENGINE_FIELD(volume_rolloff_curve,
                                      .visible_if = FieldCondition::Equals("volumeRolloff", "Custom"),
                                      .omit_default = true))
}
