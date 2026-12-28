#include "Runtime/TestScenes/EcsScenes.h"

#include <array>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <system_error>

#include "Core/Log.h"
#include "Core/Math.h"
#include "Core/StringConversion.h"
#include "Runtime/TestScenes/EcsSceneRun.h"

namespace SDEngine::TestScenes
{
    // Sponza（Tools/GetSponza.ps1 が取得する。Git に入れない）を、簡易ライティングで描く。
    // シーンは Tests/Scenes/test_sponza.scene（YAML）を読んで ECS に作り、システムの実行（Transform、描画データの
    // 取り出し）で RenderScene にして、EditorMeshRenderer に渡す。メッシュとマテリアルは、シーンの
    // GUID と fileID を GUID の表（Tests/Data/Sponza の .meta）で引く。
    // 光は Directional 1 灯の Lambert + 定数の環境光（Deferred 描画の骨格ができるまでの仮のもの）。
    // 線形の値を、そのまま R8G8B8A8_UNORM に書く（sRGB への変換はポストプロセスで作る）ので、画は暗めに出る。
    Result<TestSceneImage> RenderSponza(Rhi::Device& device, const TestSceneRequest& request)
    {
        const std::filesystem::path gltf_path = FindTestDataDirectory() / "Sponza" / "glTF" / "Sponza.gltf";
        std::error_code error;
        if (!std::filesystem::exists(gltf_path, error))
        {
            LogError(std::format("Sponza が無い: {}（Tools\\GetSponza.ps1 で取得する）", ToUtf8(gltf_path.wstring())));
            return std::unexpected(TEST_SCENE_DATA_MISSING);
        }
        return RenderEcsScene(device, request,
                              {.scene_file = "test_sponza.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .asset_folder = "Sponza",
                               // 性能の設定が Volume で足す、Bloom の汚れと Color Lookup のテクスチャを引くため。
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material",
                               .extra_repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/PostProcess"});
    }

    // 内蔵のプリミティブ（Cube、Sphere、Plane）を並べたシーン。固定の GUID を BuiltinAssets
    // の表で解決して描く ので、データのフォルダは要らない。既定のマテリアルは白の基底色（Lit の既定のマテリアルへは
    // Deferred 描画で替える）。
    // エディタ用の表示の画像テスト。ライト、カメラ、Volume、選んだ物（Cube）を 1
    // つずつ置き、カメラは固定。 Editor Overlay（グリッド、選択アウトライン）と ImGui（アイコン）を常に描く。
    Result<TestSceneImage> RenderOverlayScene(Rhi::Device& device, const TestSceneRequest& request)
    {
        static constexpr std::array<std::string_view, 1> SELECTIONS = {"a7000000000000000000000000000006"};
        return RenderEcsScene(device, request,
                              {.scene_file = "test_overlay.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .always_editor_overlay = true,
                               .default_selections = SELECTIONS,
                               .draw_volume_gizmos = false});
    }

    namespace
    {
        // Collider の線の画像テスト。箱、球、カプセルの 3 つの向き、軸ごとに違う拡大、回転を並べる。
        // 橙色の選択アウトラインが線の色の比べに入らないように、選択アウトラインと Volume のギズモは描かない。
        Result<TestSceneImage> RenderColliderGizmoScene(Rhi::Device& device, const TestSceneRequest& request,
                                                        std::span<const std::string_view> selections)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_collider_gizmo.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .always_editor_overlay = true,
                                   .default_selections = selections,
                                   .draw_selection_outline = false,
                                   .draw_volume_gizmos = false});
        }
    }

    // Collider を持つ 8 つの物を、全部選ぶ。
    Result<TestSceneImage> RenderColliderGizmo(Rhi::Device& device, const TestSceneRequest& request)
    {
        static constexpr std::array<std::string_view, 8> SELECTIONS = {
            "c6080000000000000000000000000001", "c6080000000000000000000000000002", "c6080000000000000000000000000003",
            "c6080000000000000000000000000004", "c6080000000000000000000000000005", "c6080000000000000000000000000006",
            "c6080000000000000000000000000007", "c6080000000000000000000000000008"};
        return RenderColliderGizmoScene(device, request, SELECTIONS);
    }

    // 同じシーンを、何も選ばずに描く（線の無い絵）。
    Result<TestSceneImage> RenderColliderGizmoOff(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderColliderGizmoScene(device, request, {});
    }

    // Scene View の UI の画像テスト。UI を板として出す。選択は無く、枠とつまみも描かない。
    Result<TestSceneImage> RenderUiSceneViewOff(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_ui_scene_view.scene",
                               .width = 640,
                               .height = 360,
                               .always_editor_overlay = true,
                               .ui_as_board = true});
    }

    // 上と同じ絵に、板の枠、選んだ UI（Front）の枠、つまみ、アンカーの印を足す。
    Result<TestSceneImage> RenderUiSceneView(Rhi::Device& device, const TestSceneRequest& request)
    {
        static constexpr std::array<std::string_view, 1> SELECTIONS = {"35900000000000000000000000000004"};
        return RenderEcsScene(device, request,
                              {.scene_file = "test_ui_scene_view.scene",
                               .width = 640,
                               .height = 360,
                               .always_editor_overlay = true,
                               .ui_as_board = true,
                               .ui_handles = true,
                               .default_selections = SELECTIONS});
    }

    // 配置の統合テスト用シーン。床（Plane）と箱（Cube）、固定のカメラ。
    Result<TestSceneImage> RenderPlacementScene(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(
            device, request,
            {.scene_file = "test_placement.scene", .width = 640, .height = 360, .ambient = {0.25f, 0.27f, 0.32f}});
    }

    Result<TestSceneImage> RenderPrimitives(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(
            device, request,
            {.scene_file = "test_primitives.scene", .width = 640, .height = 360, .ambient = {0.25f, 0.27f, 0.32f}});
    }

    // ホワイトファーネステスト。Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1
    // の 6 つの球（Samples/Demo/Assets/VisualTests/Data/Material/Furnace/ の
    // .mat）。ライトは置かない（環境は一様な白、L = 1）。
    Result<TestSceneImage> RenderFurnace(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_furnace.scene",
                               .width = 512,
                               .height = 256,
                               .ambient = {1.0f, 1.0f, 1.0f},
                               .uniform_environment = Float3{1.0f, 1.0f, 1.0f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material"});
    }

    // Cornell Box。内寸 5.5 m の箱、左の壁が赤、右の壁が緑、白い箱が 2 つ、
    // 天井の下に真下を向いた Spot が 1 つ（Samples/Demo/Assets/VisualTests/Data/Material/CornellBox/ の
    // .mat）。パストレーサの正解 （--path-tracer）と、SCGI の比較が使う。
    Result<TestSceneImage> RenderCornellBox(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_cornell_box.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.0f, 0.0f, 0.0f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material"});
    }

    // Cornell Box を SCGI 入で描く（GI パネルの画像）。test_cornell_box の画を変えないため、SCGI は
    // 別の名前のシーンで、Default Profile（test_cornell_box_gi.volumeprofile）から入にする。
    Result<TestSceneImage> RenderCornellBoxGi(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_cornell_box.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.0f, 0.0f, 0.0f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material",
                               .default_volume_profile = "test_cornell_box_gi.volumeprofile"});
    }

    // 1024 灯のクラスタードライトと透明物。Point と Spot を合わせて 1024 灯と、
    // Premultiplied Alpha の透明の板 4 枚（Samples/Demo/Assets/VisualTests/Data/Material/ClusteredLights の
    // .mat）。シーンは Tools/MakeClusteredLightsScene.ps1 が作る。Directional は置かない。
    Result<TestSceneImage> RenderClusteredLights(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_clustered_lights.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material"});
    }

    // 影。Directional のカスケードの影と、Spot と Point のアトラスの影。シーンは
    // Tests/Scenes/test_shadows.scene（マテリアルは Samples/Demo/Assets/VisualTests/Data/Material/Furnace
    // の白、Metallic 0）。
    Result<TestSceneImage> RenderShadows(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_shadows.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material"});
    }

    // PCSS。平面に高さ 5 m の柱を立て、Directional を斜め 45° から当て、真上から影を描く。
    // PCSS は --render-pipeline-asset の Asset で選ぶ（既定は PCF 5×5）。
    Result<TestSceneImage> RenderPcss(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_pcss.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material"});
    }

    // Contact Shadows。平面に箱を 3 つ置き、低く斜めのカメラで接地部を描く。Contact Shadows は
    // シーンの Global Volume（test_contact_shadows.volumeprofile）で入にする。Profile は Contact Shadows
    // だけを持つので、Profile を外すと、ほかを変えずに切の画が描ける（ContactShadowsMaskTests）。
    Result<TestSceneImage> RenderContactShadows(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_contact_shadows.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material",
                               .volume_profile = "Tests/Scenes/test_contact_shadows.volumeprofile",
                               .post_process_from_scene_volumes = true});
    }

    namespace
    {
        // 昼夜の明るさへの自動露出の追従。真夜中と正午の空のシーンに、Automatic の Exposure を
        // Default Profile で入れる。Stopped で回して、時刻を進めない。
        Result<TestSceneImage> RenderTimeOfDayExposure(Rhi::Device& device, const TestSceneRequest& request,
                                                       std::string_view file)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.0f, 0.0f, 0.0f},
                                   .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material",
                                   .default_volume_profile = "test_time_of_day_exposure.volumeprofile",
                                   .is_stopped = true});
        }
    }

    Result<TestSceneImage> RenderTimeOfDayExposure000(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderTimeOfDayExposure(device, request, "test_time_of_day_exposure_000.scene");
    }

    Result<TestSceneImage> RenderTimeOfDayExposure050(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderTimeOfDayExposure(device, request, "test_time_of_day_exposure_050.scene");
    }

    // 空気遠近。同じ見かけの大きさの箱を 10 m、100 m、1 km、5 km、10 km に置く。
    // Global Volume の Profile が Aerial Perspective を有効にする。空は既定値、露出はカメラの値。
    Result<TestSceneImage> RenderAerialPerspective(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_aerial_perspective.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.0f, 0.0f, 0.0f},
                               .repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material",
                               .volume_profile = "Tests/Scenes/test_aerial_perspective.volumeprofile"});
    }

    namespace
    {
        // MToon。同梱の VRM（Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample）を、リポジトリ直下からの
        // 走査先で引く（Tests/Data に VRM を二重に持たない）。
        Result<TestSceneImage> RenderToon(Rhi::Device& device, const TestSceneRequest& request,
                                          std::string_view scene_file)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample"});
        }
    }

    Result<TestSceneImage> RenderToonUpperBody(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderToon(device, request, "test_toon_upper_body.scene");
    }

    Result<TestSceneImage> RenderToonFullBody(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderToon(device, request, "test_toon_full_body.scene");
    }

    // GTAO と SSR。滑らかな床（smoothness 0.9）に映るトゥーンのキャラクターと、壁と箱の物陰を描く。
    // SSAO、SSR、固定の露出は場面の Global Volume（test_gtao_ssr.volumeprofile）から読む。
    Result<TestSceneImage> RenderGtaoSsr(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(
            device, request,
            {.scene_file = "test_gtao_ssr.scene",
             .width = 640,
             .height = 360,
             .ambient = {0.25f, 0.27f, 0.32f},
             .repo_asset_folder = "Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample",
             .extra_repo_asset_folder = "Samples/Demo/Assets/VisualTests/Data/Material",
             .default_volume_profile = "Samples/Demo/Assets/Settings/DefaultVolumeProfile.volumeprofile",
             .default_volume_profile_from_repo = true,
             .volume_profile = "Tests/Scenes/test_gtao_ssr.volumeprofile",
             .post_process_from_scene_volumes = true});
    }

    // スキニング。ポーズを付けた同梱 VRM。
    Result<TestSceneImage> RenderSkinningPose(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderToon(device, request, "test_skinning_pose.scene");
    }

    // アニメーション。同梱の VRM に、同梱の歩きの .vrma を --animation-time の秒で当てる。
    Result<TestSceneImage> RenderAnimationPose(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderEcsScene(device, request,
                              {.scene_file = "test_animation_pose.scene",
                               .width = 640,
                               .height = 360,
                               .ambient = {0.25f, 0.27f, 0.32f},
                               .repo_asset_folder = "Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample",
                               .extra_repo_asset_folder = "Samples/Demo/Assets/Motions/Walk"});
    }

    // --scene に .scene のパスを渡したときに開く、テストシーンでないシーン（デモ。例:
    // Assets/Scenes/demo_outdoor.scene）。相対パスは --project-dir、無ければデモのプロジェクト（Samples/Demo）から
    // 引き、資材はその Assets/ の下を全部走査する。
    // Volume Profile は、シーンと同じ名前の .volumeprofile（あれば）だけを読み、m_Profile のパスか GUID がそれと
    // 合うときに使う。シーンが別の Profile を指すようになったら、m_Profile から資材の表で引いて読む。
    Result<TestSceneImage> RenderSceneFile(Rhi::Device& device, const TestSceneRequest& request)
    {
        if (!request.scene_file)
        {
            LogError("シーンのファイルが渡されていない");
            return std::unexpected(E_INVALIDARG);
        }
        // --project-dir があれば、リポジトリの代わりにそのフォルダを根にする。
        const std::filesystem::path repo_root =
            request.project_dir ? *request.project_dir : FindTestDataDirectory().parent_path().parent_path();
        // --project-dir が無いとき、相対のパスはデモのプロジェクトの根から引く。file_request.project_dir には
        // 入れない。入れると、Render Pipeline Asset が自動で選ばれて、絵が変わる。
        const std::string project_prefix = request.project_dir ? "" : "Samples/Demo/";
        const std::filesystem::path relative = request.scene_file->is_absolute()
                                                   ? request.scene_file->lexically_relative(repo_root)
                                                   : project_prefix / *request.scene_file;
        // 別のドライブなら lexically_relative は空を返す。リポジトリの外のシーンは、資材の GUID の表を引けない。
        if (relative.empty() || *relative.begin() == "..")
        {
            LogError(std::format("シーンのファイルがリポジトリの外: {}", request.scene_file->generic_string()));
            return std::unexpected(E_INVALIDARG);
        }
        TestSceneRequest file_request = request;
        file_request.scene_file = repo_root / relative;
        // EcsSceneOptions の欄は string_view なので、文字列は RenderEcsScene が返るまで残す。
        const std::string asset_folder = project_prefix + "Assets";
        const std::string default_volume_profile = asset_folder + "/Settings/DefaultVolumeProfile.volumeprofile";
        std::filesystem::path profile = relative;
        profile.replace_extension(".volumeprofile");
        const std::string profile_reference =
            std::filesystem::exists(repo_root / profile) ? profile.generic_string() : std::string();
        return RenderEcsScene(
            device, file_request,
            {.width = 640,
             .height = 360,
             .ambient = {0.0f, 0.0f, 0.0f},
             .repo_asset_folder = asset_folder,
             // 窓の Runtime と同じく、DefaultPipeline の Default Profile をシーンの Volume の下に敷く。
             // 利用者のプロジェクト（--project-dir）には無いことがある。無ければ敷かない。
             .default_volume_profile = std::filesystem::exists(repo_root / default_volume_profile)
                                           ? std::string_view(default_volume_profile)
                                           : std::string_view(),
             .default_volume_profile_from_repo = true,
             .volume_profile = profile_reference,
             .post_process_from_scene_volumes = true});
    }
}
