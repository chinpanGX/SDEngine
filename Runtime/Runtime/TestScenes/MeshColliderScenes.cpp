#include "Runtime/TestScenes/EcsScenes.h"

#include <array>
#include <span>
#include <string_view>

#include "Runtime/TestScenes/EcsSceneRun.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // Mesh Collider の線の画像テスト。三角形の形、凸の形、平らな形、鏡写しの形と、線の出ない組を並べる。
        // 橙色の選択アウトラインが線の色の比べに入らないように、選択アウトラインと Volume のギズモは描かない。
        Result<TestSceneImage> RenderMeshColliderScene(Rhi::Device& device, const TestSceneRequest& request,
                                                       std::span<const std::string_view> selections)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_mesh_collider.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .always_editor_overlay = true,
                                   .default_selections = selections,
                                   .draw_selection_outline = false,
                                   .draw_volume_gizmos = false});
        }
    }

    // Mesh Collider を持つ 5 つの物を、全部選ぶ。最後の 1 つは使えない組なので、線が出ない。
    Result<TestSceneImage> RenderMeshCollider(Rhi::Device& device, const TestSceneRequest& request)
    {
        static constexpr std::array<std::string_view, 5> SELECTIONS = {
            "c6130000000000000000000000000001", "c6130000000000000000000000000002", "c6130000000000000000000000000003",
            "c6130000000000000000000000000004", "c6130000000000000000000000000005"};
        return RenderMeshColliderScene(device, request, SELECTIONS);
    }

    // 同じシーンを、何も選ばずに描く（線の無い絵）。
    Result<TestSceneImage> RenderMeshColliderOff(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderMeshColliderScene(device, request, {});
    }
}
