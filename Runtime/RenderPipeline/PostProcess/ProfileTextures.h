#pragma once

#include <filesystem>
#include <vector>

#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"

namespace SDEngine::RenderPipeline
{
    class VolumeProfile;

    // Volume Profile が使う画像の一覧（Color Lookup、Bloom の Dirt、Film Grain の Custom）。無参照は入れない。
    // 読み方（sRGB か線形か）は、ポストプロセスが引くときと同じ。どのスレッドからも呼べる。
    [[nodiscard]] std::vector<MaterialTextureUse> ListTextures(const VolumeProfile& profile);

    // 同梱の Film Grain のノイズのパス。Custom と、同梱のフォルダが無いときは空のパス。
    [[nodiscard]] std::filesystem::path GetFilmGrainTexturePath(FilmGrainLookup type);
    // profile の Film Grain が使う、同梱のノイズのパス。Film Grain が無いときと Custom のときは空のパス。
    [[nodiscard]] std::filesystem::path GetFilmGrainTexturePath(const VolumeProfile& profile);
}
