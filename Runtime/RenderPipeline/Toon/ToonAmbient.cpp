#include "pch.h"

#include "RenderPipeline/Toon/ToonAmbient.h"

#include <numbers>

namespace SDEngine::RenderPipeline::ToonAmbient
{
    MToonSh9 Constant() noexcept
    {
        MToonSh9 sh9{};
        const float c0 = 2.0f * std::sqrt(std::numbers::pi_v<float>);
        sh9.c[0] = {c0, c0, c0};
        return sh9;
    }
}
