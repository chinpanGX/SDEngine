#include "Common/BurleyReference.h"

#include <cmath>
#include <numbers>

namespace SDEngine::Tests
{
    double BurleyDiffuseReference(double n_dot_v, double n_dot_l, double l_dot_h, double perceptual_roughness)
    {
        const double fd90 = 0.5 + 2.0 * l_dot_h * l_dot_h * perceptual_roughness;
        const double light_scatter = 1.0 + (fd90 - 1.0) * std::pow(1.0 - n_dot_l, 5.0);
        const double view_scatter = 1.0 + (fd90 - 1.0) * std::pow(1.0 - n_dot_v, 5.0);
        return light_scatter * view_scatter / std::numbers::pi;
    }
}
