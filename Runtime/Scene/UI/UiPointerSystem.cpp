#include "pch.h"
#include "Scene/UI/UiPointerSystem.h"

#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(UiPointerSystem, FrameTiming::Initialization, .after = {"PlayInputSystem"},
                    .run_mode = SystemRunMode::Always)

    void UiPointerSystem::Update(SystemContext&) {}
}
