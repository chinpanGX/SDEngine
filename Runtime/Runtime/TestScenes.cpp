#include "Runtime/TestScenes.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string_view>
#include <utility>

#include "Runtime/TestScenes/BasicScenes.h"
#include "Runtime/TestScenes/EcsScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"
#include "Runtime/TestScenes/UiGlyphScene.h"
#include "Runtime/TestScenes/UiScenes.h"

// 名前と関数の表と、公開の関数。シーンの中身は Runtime/TestScenes/ にある。

namespace SDEngine::TestScenes
{
    namespace
    {
        struct TestScene
        {
            std::string_view name;
            RenderTestSceneFunction render = nullptr;
        };

        constexpr std::array<TestScene, 54> TEST_SCENES = {
            {{"test_triangle", &RenderTriangle},
             {"test_triangle_off", &RenderTriangleOff},
             {"test_triangle_adjust", &RenderTriangleAdjust},
             {"test_textured_quad", &RenderTexturedQuad},
             {"test_textured_quad_off", &RenderTexturedQuadOff},
             {"test_textured_quad_adjust", &RenderTexturedQuadAdjust},
             {"test_sponza", &RenderSponza},
             {"test_primitives", &RenderPrimitives},
             {"test_furnace", &RenderFurnace},
             {"test_cornell_box", &RenderCornellBox},
             {"test_cornell_box_gi", &RenderCornellBoxGi},
             {"test_overlay", &RenderOverlayScene},
             {"test_collider_gizmo", &RenderColliderGizmo},
             {"test_collider_gizmo_off", &RenderColliderGizmoOff},
             {"test_mesh_collider", &RenderMeshCollider},
             {"test_mesh_collider_off", &RenderMeshColliderOff},
             {"test_audio_range_gizmo", &RenderAudioRangeGizmo},
             {"test_audio_range_gizmo_off", &RenderAudioRangeGizmoOff},
             {"test_particle_shape_gizmo", &RenderParticleShapeGizmo},
             {"test_particle_shape_gizmo_off", &RenderParticleShapeGizmoOff},
             {"test_placement", &RenderPlacementScene},
             {"test_render_graph", &RenderRenderGraph},
             {"test_render_graph_off", &RenderRenderGraphOff},
             {"test_clustered_lights", &RenderClusteredLights},
             {"test_shadows", &RenderShadows},
             {"test_pcss", &RenderPcss},
             {"test_contact_shadows", &RenderContactShadows},
             {"test_pp_tonemapping", &RenderPpTonemapping},
             {"test_taa", &RenderTaa},
             {"test_pp_color_adjustments", &RenderPpColorAdjustments},
             {"test_pp_white_balance", &RenderPpWhiteBalance},
             {"test_toon_upper_body", &RenderToonUpperBody},
             {"test_toon_full_body", &RenderToonFullBody},
             {"test_gtao_ssr", &RenderGtaoSsr},
             {"test_skinning_pose", &RenderSkinningPose},
             {"test_animation_pose", &RenderAnimationPose},
             {"test_aerial_perspective", &RenderAerialPerspective},
             {"test_time_of_day_exposure_000", &RenderTimeOfDayExposure000},
             {"test_time_of_day_exposure_050", &RenderTimeOfDayExposure050},
             {"test_ui_glyphs", &RenderUiGlyphs},
             {"test_ui_scene_view", &RenderUiSceneView},
             {"test_ui_scene_view_off", &RenderUiSceneViewOff},
             {"test_ui_button_normal", &RenderUiButtonNormal},
             {"test_ui_button_highlighted", &RenderUiButtonHighlighted},
             {"test_ui_button_pressed", &RenderUiButtonPressed},
             {"test_ui_button_disabled", &RenderUiButtonDisabled},
             {"test_ui_input_field_empty", &RenderUiInputFieldEmpty},
             {"test_ui_input_field_text", &RenderUiInputFieldText},
             {"test_ui_input_field_selection", &RenderUiInputFieldSelection},
             {"test_ui_input_field_password", &RenderUiInputFieldPassword},
             {"test_ui_input_field_multi_line", &RenderUiInputFieldMultiLine},
             {"test_ui_input_field_ime_off", &RenderUiInputFieldImeOff},
             {"test_ui_input_field_ime_typing", &RenderUiInputFieldImeTyping},
             {"test_ui_input_field_ime_converting", &RenderUiInputFieldImeConverting}}};

        // 要素の数を多く書くと、名前が空で関数が無い要素が黙って残る。
        static_assert(std::ranges::none_of(TEST_SCENES, [](const TestScene& scene) { return scene.name.empty(); }));
    }
}

namespace SDEngine
{
    void SetTestDataDirectory(std::filesystem::path directory)
    {
        TestScenes::DataDirectoryOverride() = std::move(directory);
    }

    std::filesystem::path GetTestDataDirectory()
    {
        return TestScenes::FindTestDataDirectory();
    }

    std::optional<RenderTestSceneFunction> FindTestScene(std::string_view name)
    {
        if (name.ends_with(".scene"))
        {
            return &TestScenes::RenderSceneFile;
        }
        for (const auto& scene : TestScenes::TEST_SCENES)
        {
            if (scene.name == name)
            {
                return scene.render;
            }
        }
        return std::nullopt;
    }
}
