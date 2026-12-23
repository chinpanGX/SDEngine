#include "Runtime/TestScenes/EcsScenes.h"

#include <string_view>

#include "Runtime/TestScenes/EcsSceneRun.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // ポストプロセスの画像テスト（
        // test_pp_<effect>）。全効果で同じ中身のシーン（既知の基底色の 床、箱、球と Directional Light）で、Default
        // Profile だけを替える。
        Result<TestSceneImage> RenderPostProcessScene(Rhi::Device& device, const TestSceneRequest& request,
                                                      std::string_view scene_file, std::string_view profile)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = profile});
        }

        // ポストプロセスの画像テストの共通のシーン（色の帯と明るさの段階の面、球、床、Directional
        // Light、固定露出）。効果の Profile は、シーンの Global Volume の m_Profile（volume_profile
        // と同じ文字列）から決まる。その下に、 ランタイムと同じ Default Profile（PBR Neutral と Physical Camera
        // 露出）を敷く。
        Result<TestSceneImage> RenderPostProcessChartScene(Rhi::Device& device, const TestSceneRequest& request,
                                                           std::string_view scene_file, std::string_view volume_profile)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = "Assets/Settings/DefaultVolumeProfile.volumeprofile",
                                   .default_volume_profile_from_repo = true,
                                   .volume_profile = volume_profile,
                                   .post_process_from_scene_volumes = true});
        }
    } // namespace

    Result<TestSceneImage> RenderTaa(Rhi::Device& device, const TestSceneRequest& request)
    {
        // TAA の画像テスト（test_taa）。細い棒と高いコントラストの縁を、カメラの
        // Anti-aliasing を TAA にして描く。露出は test_pp_tonemapping と同じ Default Profile で固定する。
        return RenderPostProcessScene(device, request, "test_taa.scene", "test_pp_tonemapping.volumeprofile");
    }

    Result<TestSceneImage> RenderPpTonemapping(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderPostProcessChartScene(device, request, "test_pp_tonemapping.scene",
                                           "Tests/Data/VolumeProfile/test_pp_tonemapping.volumeprofile");
    }

    Result<TestSceneImage> RenderPpColorAdjustments(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderPostProcessChartScene(device, request, "test_pp_color_adjustments.scene",
                                           "Tests/Data/VolumeProfile/test_pp_color_adjustments.volumeprofile");
    }

    Result<TestSceneImage> RenderPpWhiteBalance(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderPostProcessChartScene(device, request, "test_pp_white_balance.scene",
                                           "Tests/Data/VolumeProfile/test_pp_white_balance.volumeprofile");
    }
} // namespace SDEngine::TestScenes
