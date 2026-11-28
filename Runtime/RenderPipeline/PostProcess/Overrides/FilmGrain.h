#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Film Grain の種類（URP の FilmGrainLookup）。値は宣言の順に 0 から明示する（D-ENG-62）。
    // Custom 以外は、同梱したノイズテクスチャ（Runtime/Resources/PostProcess/FilmGrain/）に 1 対 1 で対応する。
    enum class FilmGrainLookup : int32_t
    {
        Thin1 = 0,
        Thin2 = 1,
        Medium1 = 2,
        Medium2 = 3,
        Medium3 = 4,
        Medium4 = 5,
        Medium5 = 6,
        Medium6 = 7,
        Large01 = 8,
        Large02 = 9,
        Custom = 10,
    };

    // URP の Film Grain。出典（Unity 6.7 の URP のドキュメント）:
    // https://docs.unity3d.com/6000.7/Documentation/Manual/urp/post-processing-film-grain.html
    struct FilmGrain : VolumeComponent
    {
        EnumParameter<FilmGrainLookup> type{FilmGrainLookup::Thin1};
        ClampedFloatParameter intensity{0.0f, 0.0f, 1.0f};
        ClampedFloatParameter response{0.8f, 0.0f, 1.0f};
        TextureParameter texture{}; // Type が Custom のとき

        // URP と同じ: Intensity が 0 より大きく、Custom のときはテクスチャがあるとき。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f &&
                   (this->type.value != FilmGrainLookup::Custom || !(this->texture.value == AssetRef{}));
        }
    };
}
