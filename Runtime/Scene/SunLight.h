#pragma once

#include <optional>

#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // 太陽にするライトを決める比べ方の実体（1 か所）。
    // 有効でアクティブな Directional Light のうち、Intensity（lux）× Color の輝度（Rec.709）が最大のもの。
    // 同じ値なら ForEach の順（追加順）で先のもの。無ければ空。
    // Lightingと Time Of Dayの両方がこれを呼ぶ。
    [[nodiscard]] std::optional<Entity> FindBrightestDirectionalLight(Scene& scene);

    // 太陽にするライトのエンティティ。RenderSettings の Sun Sourceが有効な Directional Light
    // を指すならそれ。 空、参照先が無い、Directional でない、無効なら、最も明るい Directional Light。
    [[nodiscard]] std::optional<Entity> ResolveSunLight(Scene& scene);
}
