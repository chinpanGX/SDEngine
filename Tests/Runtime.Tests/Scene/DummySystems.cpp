#include <concepts>
#include <functional>
#include <memory>

#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace
{
    // テストの exe の中だけに置く。既存のファイルを変えずに、自己登録で見つかることを確かめる（FR-ECS-03 の受け入れ条件
    // 2）。
    struct TestDummySystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext&) override
        {
        }
    };
}

SDENGINE_SYSTEM(TestDummySystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
