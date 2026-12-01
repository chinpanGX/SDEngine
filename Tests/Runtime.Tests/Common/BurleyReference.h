#pragma once

namespace SDEngine::Tests
{
    // Burley 2012（"Physically-Based Shading at Disney"）の拡散項の CPU
    // 参照。テストの期待値で、ランタイムには入れない。 fd90 = 0.5 + 2 * LdotH^2 * perceptualRoughness、 f = (1 + (fd90
    // - 1)(1 - NdotL)^5)(1 + (fd90 - 1)(1 - NdotV)^5) / π。拡散色を掛ける前の値。
    [[nodiscard]] double BurleyDiffuseReference(double n_dot_v, double n_dot_l, double l_dot_h,
                                                double perceptual_roughness);
}
