#include "Runtime/TestScenes/EcsScenes.h"

#include <array>
#include <span>
#include <string_view>

#include "Runtime/TestScenes/EcsSceneRun.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // 音の範囲の線の画像テスト。位置を見る Audio Source、位置を見ない Audio Source、Audio Listener を並べる。
        // 橙色の選択アウトラインが線の比べに入らないように、選択アウトラインと Volume のギズモは描かない。
        Result<TestSceneImage> RenderAudioRangeGizmoScene(Rhi::Device& device, const TestSceneRequest& request,
                                                          std::span<const std::string_view> selections)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_audio_range_gizmo.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .always_editor_overlay = true,
                                   .default_selections = selections,
                                   .draw_selection_outline = false,
                                   .draw_volume_gizmos = false});
        }
    }

    // Audio Source を 2 つとも選ぶ。位置を見ないほうには、線が出ない。
    Result<TestSceneImage> RenderAudioRangeGizmo(Rhi::Device& device, const TestSceneRequest& request)
    {
        static constexpr std::array<std::string_view, 2> SELECTIONS = {"a0080000000000000000000000000001",
                                                                       "a0080000000000000000000000000002"};
        return RenderAudioRangeGizmoScene(device, request, SELECTIONS);
    }

    // 同じシーンを、何も選ばずに描く（線の無い絵）。
    Result<TestSceneImage> RenderAudioRangeGizmoOff(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderAudioRangeGizmoScene(device, request, {});
    }
}
