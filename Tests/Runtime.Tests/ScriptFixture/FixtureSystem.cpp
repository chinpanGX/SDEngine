#include "Core/FrameTiming.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace ScriptFixture
{
    struct FixtureSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext&) override
        {
        }
    };

    // 前と後ろの両方を指定して、エンジンのシステムとテストの exe のシステムの間に入ることを確かめられるようにする。
    SDENGINE_SYSTEM(FixtureSystem, SDEngine::FrameTiming::Simulation, .before = {"TestDummySystem"},
                    .after = {"TransformSystem"})
}
