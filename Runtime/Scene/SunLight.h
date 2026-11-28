#pragma once

#include <optional>
#include <vector>

#include "Core/Guid.h"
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

    // CheckSunSourceMismatch
    // の状態。警告を出したか（同じ状態が続くあいだ繰り返さない）と、走査用のスタック（使い回す）。
    struct SunSourceMismatchState
    {
        bool warned = false;
        std::vector<Guid> stack;
    };

    // Lighting の Sun Source（ResolveSunLight の結果）と、Hierarchy の順で最初の Time Of Day の Sun Source が別の
    // ライトを指すとき、Console に警告を 1 回出す。直るまで繰り返さない。定常状態ではヒープを確保しない。
    void CheckSunSourceMismatch(Scene& scene, SunSourceMismatchState& state);
}
