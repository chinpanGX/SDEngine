#include "Runtime/TestScenes/EcsScenes.h"

#include <array>
#include <span>
#include <string_view>

#include "Runtime/TestScenes/EcsSceneRun.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // 粒の出る形の線の画像テスト。6 つの形を 1 つずつ並べる。
        // 橙色の選択アウトラインが線の色の比べに入らないように、選択アウトラインと Volume のギズモは描かない。
        Result<TestSceneImage> RenderParticleShapeGizmoScene(Rhi::Device& device, const TestSceneRequest& request,
                                                             std::span<const std::string_view> selections)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_particle_shape_gizmo.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .always_editor_overlay = true,
                                   .default_selections = selections,
                                   .draw_selection_outline = false,
                                   .draw_volume_gizmos = false});
        }
    }

    // Particle System を 6 つとも選ぶ。
    Result<TestSceneImage> RenderParticleShapeGizmo(Rhi::Device& device, const TestSceneRequest& request)
    {
        static constexpr std::array<std::string_view, 6> SELECTIONS = {
            "c7080000000000000000000000000001", "c7080000000000000000000000000002", "c7080000000000000000000000000003",
            "c7080000000000000000000000000004", "c7080000000000000000000000000005", "c7080000000000000000000000000006"};
        return RenderParticleShapeGizmoScene(device, request, SELECTIONS);
    }

    // 同じシーンを、何も選ばずに描く（線の無い絵）。
    Result<TestSceneImage> RenderParticleShapeGizmoOff(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderParticleShapeGizmoScene(device, request, {});
    }
}
