#include "pch.h"
#include "Scene/UI/UiHitTest.h"

namespace SDEngine::Scene
{
    Vector2 InputToScreen(Float2, const UiInputRect&, UiScreenSize) noexcept { return {}; }
    Vector2 ScreenToCanvas(Vector2, UiScreenSize, float) noexcept { return {}; }
    std::optional<Vector2> CanvasToLocal(const UiLayoutResult&, Vector2) noexcept { return std::nullopt; }
    Guid FindTopRaycastTarget(Scene&, Vector2) { return {}; }
}
