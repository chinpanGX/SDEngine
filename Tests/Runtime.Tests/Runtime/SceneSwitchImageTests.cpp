#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/ModelData.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/SceneAssetLoader.h"
#include "Scene/Camera.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/ReflectionProbe.h"
#include "Scene/SceneManagerTestScene.h"

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::FloatImage;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::TestGuid;

    constexpr uint32_t IMAGE_SIZE = 128;
    // 切り替える前に A を描くフレームの数。
    constexpr uint32_t FRAMES_BEFORE_SWITCH = 30;
    constexpr float DEGREES_TO_RADIANS = 3.14159265f / 180.0f;
    constexpr uint32_t CAMERA_ID = 601;
    constexpr uint32_t SUN_ID = 607;

    enum class ExposureKind
    {
        // Exposure の Volume を置かない（Physical Camera の値で決まる）。
        None,
        Fixed,
        Automatic,
    };

    // A と B で同じにする値。
    struct SharedSetup
    {
        bool uses_taa = false;
        ExposureKind exposure = ExposureKind::Fixed;
        float fixed_ev = 3.0f;
        bool uses_surface_cache = false;
        bool is_indirect_only = false;
        bool has_probe = false;
        bool has_metal_sphere = false;
        // 真なら、空を描く（uniform_environment を置かない）。Directional Light も足す。
        bool has_sky = false;
        // 真なら、追加のビュー（Game View に当たる）として描く。
        bool uses_extra_view = false;
    };

    // A と B で変える値。
    struct SceneValues
    {
        float lumens = 1000.0f;
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        float sun_degrees = 10.0f;
        // 1 フレームごとに太陽を下げる角度（度）。
        float sun_degrees_per_frame = 0.0f;
        // 球の材質の GUID。空なら、SharedSetup で決まる材質。
        std::string_view sphere_material;
        // 球の代わりに置くモデルの GUID。空なら、内蔵の球。モデルは、自分の材質で描く。
        std::string_view sphere_model;
        // 真なら、球もモデルも置かない（モデルが絵に出ていることを、比べて確かめるため）。
        bool hides_sphere = false;
    };

    struct Case
    {
        SharedSetup shared;
        SceneValues a;
        SceneValues b;
    };

    // X 軸まわりに degrees だけ下を向く回転。
    Quaternion PitchDown(float degrees)
    {
        const float half = degrees * DEGREES_TO_RADIANS * 0.5f;
        return {std::sin(half), 0.0f, 0.0f, std::cos(half)};
    }

    AssetRef FindBuiltinMesh(std::string_view name)
    {
        AssetRef reference{.guid = Asset::BuiltinAssets::GetGuid().GetGuid()};
        for (const auto& asset : Asset::BuiltinAssets::GetAssets())
        {
            if (asset.kind == Asset::BuiltinAssetKind::Mesh && asset.name == name)
            {
                reference.file_id = asset.file_id;
            }
        }
        return reference;
    }

    AssetRef MaterialOf(std::string_view guid_text)
    {
        constexpr int64_t MATERIAL_FILE_ID = 2100000;
        return {.guid = *Guid::Parse(guid_text), .file_id = MATERIAL_FILE_ID};
    }

    std::string MakeYaml(const SharedSetup& shared, const SceneValues& values)
    {
        // cornell_white.mat と furnace_m1_s1.mat（金属、滑らか）。
        const AssetRef white = MaterialOf("6a00000000000000000000000000c0b1");
        const AssetRef metal = MaterialOf("6a0000000000000000000000000000e6");
        Scene::Scene scene;
        uint32_t next_id = 602;
        const auto add_mesh = [&scene, &next_id](std::string_view mesh, Vector3 position, Vector3 scale,
                                                 const AssetRef& material) {
            Scene::Entity entity = *scene.CreateEntity(TestGuid(next_id++));
            entity.Add(Scene::Transform{.local_position = position, .local_scale = scale});
            entity.Add(Scene::MeshFilter{.mesh = FindBuiltinMesh(mesh)});
            Scene::MeshRenderer renderer;
            renderer.materials.push_back(material);
            entity.Add(renderer);
        };

        Scene::Entity camera = *scene.CreateEntity(TestGuid(CAMERA_ID));
        // (0, 1.5, -4) から (0, 0.5, 0) を見る。
        const float pitch = std::atan2(1.0f, 4.0f) / DEGREES_TO_RADIANS;
        camera.Add(Scene::Transform{.local_position = {0.0f, 1.5f, -4.0f}, .local_rotation = PitchDown(pitch)});
        Scene::Camera camera_data;
        camera_data.antialiasing =
            shared.uses_taa ? Scene::CameraAntialiasing::TemporalAntiAliasing : Scene::CameraAntialiasing::None;
        camera.Add(camera_data);

        add_mesh("Cube", {0.0f, -0.1f, 0.0f}, {6.0f, 0.2f, 6.0f}, white);
        add_mesh("Cube", {0.0f, 1.5f, 2.0f}, {6.0f, 3.0f, 0.2f}, white);
        if (values.hides_sphere)
        {
        }
        else if (values.sphere_model.empty())
        {
            add_mesh("Sphere", {0.0f, 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f},
                     !values.sphere_material.empty() ? MaterialOf(values.sphere_material)
                     : shared.has_metal_sphere       ? metal
                                                     : white);
        }
        else
        {
            constexpr int64_t MESH_FILE_ID = 4300000;
            Scene::Entity model = *scene.CreateEntity(TestGuid(next_id++));
            model.Add(Scene::Transform{.local_position = {0.0f, 0.5f, 0.0f}});
            model.Add(Scene::MeshFilter{.mesh = {.guid = *Guid::Parse(values.sphere_model), .file_id = MESH_FILE_ID}});
            model.Add(Scene::MeshRenderer{});
        }

        Scene::Entity lamp = *scene.CreateEntity(TestGuid(605));
        lamp.Add(Scene::Transform{.local_position = {-1.5f, 2.0f, -1.0f}});
        Scene::Light lamp_data;
        lamp_data.type = Scene::LightType::Point;
        lamp_data.range = 10.0f;
        lamp_data.color = values.color;
        lamp_data.intensity = values.lumens;
        lamp.Add(lamp_data);

        if (shared.has_probe)
        {
            Scene::Entity probe = *scene.CreateEntity(TestGuid(606));
            probe.Add(Scene::Transform{.local_position = {0.0f, 2.0f, 0.0f}});
            probe.Add(Scene::ReflectionProbe{.box_size = {6.0f, 6.0f, 6.0f}});
        }
        if (shared.has_sky)
        {
            Scene::Entity sun = *scene.CreateEntity(TestGuid(SUN_ID));
            sun.Add(Scene::Transform{.local_rotation = PitchDown(values.sun_degrees)});
            Scene::Light sun_data;
            sun_data.type = Scene::LightType::Directional;
            sun_data.intensity = 100000.0f;
            sun.Add(sun_data);
        }
        const auto text = Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }

    // DeferredFixture::volume_stack に渡す Volume。
    struct CaseVolume
    {
        RenderPipeline::VolumeProfile profile;
        RenderPipeline::VolumeStack stack;

        explicit CaseVolume(const SharedSetup& shared)
        {
            using namespace RenderPipeline;
            if (shared.exposure != ExposureKind::None)
            {
                auto& exposure = this->profile.Add<Exposure>();
                exposure.mode.override_state = true;
                if (shared.exposure == ExposureKind::Automatic)
                {
                    exposure.mode.value = ExposureMode::Automatic;
                }
                else
                {
                    exposure.mode.value = ExposureMode::Fixed;
                    exposure.fixed_exposure.value = shared.fixed_ev;
                    exposure.fixed_exposure.override_state = true;
                }
            }
            auto& gi = this->profile.Add<SurfaceCacheGlobalIllumination>();
            gi.state.value = shared.uses_surface_cache ? SurfaceCacheState::Enabled : SurfaceCacheState::Disabled;
            gi.state.override_state = true;
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            VolumeManager manager;
            manager.Update(this->stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f},
                           LayerMask{});
        }
    };

    enum class RunKind
    {
        // B から始めた 1 フレーム目。
        Fresh,
        // A を描き、履歴を捨て、B の 1 フレーム目。
        Switched,
        // A を描き、履歴を捨てずに、B の 1 フレーム目（対照）。
        Control,
        // A を描き、B を裏で読み、履歴を捨て、B の 1 フレーム目。
        Async,
    };

    struct RunResult
    {
        DeferredFrame frame;
        uint64_t debug_messages = 0;
        // 描画の材質の表が、メインスレッドでファイルを読んだ回数。
        uint32_t material_reads = 0;
        // モデルの表が、メインスレッドでファイルを読んだ回数。
        uint32_t model_reads = 0;
    };

    // DXR 1.1 が要るのに無いときは、nullopt を返す。
    std::optional<RunResult> RunCase(const Case& test_case, RunKind kind)
    {
        const SharedSetup& shared = test_case.shared;
        const std::filesystem::path root = Tests::FindRepositoryRoot();
        Asset::AssetRegistry registry;
        // モデルを置く回は、内蔵のモデルも ModelLibrary から描く。
        const bool uses_model =
            !test_case.a.sphere_model.empty() || !test_case.b.sphere_model.empty() || test_case.b.hides_sphere;
        const std::array<std::string, 2> folders{"Samples/Demo/Assets/VisualTests/Data/Material", "Tests/Data/Toon"};
        registry.Scan(root, std::span<const std::string>(folders).first(uses_model ? 2 : 1));
        ModelLibrary models(registry, root);
        RenderExtractContext& extract = GetRenderExtractContext();
        extract.models = &models;
        std::optional<RunResult> result;
        {
            DeferredFixture gpu(IMAGE_SIZE, IMAGE_SIZE);
            if (shared.uses_surface_cache && gpu.SkipWithoutRaytracing())
            {
                extract.models = nullptr;
                extract.scene = {};
                return std::nullopt;
            }
            const CaseVolume volume(shared);
            gpu.volume_stack = &volume.stack;
            if (shared.is_indirect_only)
            {
                gpu.SetLightingMode(RenderPipeline::DeferredLightingMode::IndirectDiffuseOnly);
            }
            std::unique_ptr<RenderPipeline::ViewRenderState> extra_view;
            if (shared.uses_extra_view)
            {
                extra_view = gpu.CreateViewRenderState();
                gpu.view_state = extra_view.get();
            }
            const auto render = [&gpu, &extract, &shared, uses_model]() {
                // 抽出の結果は、次のフレームの抽出が使い回す。写しに、テスト用の環境だけを足す。
                RenderPipeline::RenderScene scene = extract.scene;
                REQUIRE(scene.camera.has_value());
                REQUIRE((uses_model || scene.meshes.size() == 3));
                if (!shared.has_sky)
                {
                    scene.uniform_environment = Float3{0.0f, 0.0f, 0.0f};
                }
                return gpu.Render(scene);
            };

            // 裏で読む入口は、描画の表に渡す。転送は、描画と同じフレームに入れる。
            SceneAssetLoader loader(registry, root, models, gpu.GetTextureUploader(), gpu.GetModelUploader());
            loader.SetMaterials(&gpu.GetMaterialCache(), gpu.particle_materials.get());
            gpu.on_frame_begin = [&loader, &models, &gpu, uses_model]() {
                (void)loader.Update();
                if (uses_model)
                {
                    REQUIRE(models.UploadPending(gpu.GetModelUploader()).has_value());
                }
            };
            if (uses_model)
            {
                gpu.model_source = [&models]() { return models.GetGpuModels(); };
            }
            SceneSwitchFixture fixture(true);
            if (kind == RunKind::Async)
            {
                fixture.manager.SetAssetPreloader(&loader);
            }
            fixture.AddScene("A", MakeYaml(shared, test_case.a));
            fixture.AddScene("B", MakeYaml(shared, test_case.b));
            if (kind == RunKind::Fresh)
            {
                fixture.Start("B");
            }
            else
            {
                fixture.Start("A");
                uint32_t frame = 0;
                constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
                fixture.on_stage[SIMULATION] = [&frame, &test_case, kind](Scene::SystemContext& context) {
                    if (frame >= FRAMES_BEFORE_SWITCH)
                    {
                        return;
                    }
                    if (const auto sun = context.scene.FindEntity(TestGuid(SUN_ID)))
                    {
                        sun->Get<Scene::Transform>().local_rotation = PitchDown(
                            test_case.a.sun_degrees - test_case.a.sun_degrees_per_frame * static_cast<float>(frame));
                    }
                    if (++frame == FRAMES_BEFORE_SWITCH)
                    {
                        if (kind == RunKind::Async)
                        {
                            (void)context.scene_manager->LoadSceneAsync("B");
                        }
                        else
                        {
                            context.scene_manager->LoadScene("B");
                        }
                    }
                };
                for (uint32_t index = 0; index < FRAMES_BEFORE_SWITCH; ++index)
                {
                    fixture.RunFrame();
                    (void)render();
                }
                if (kind == RunKind::Async)
                {
                    // 読み終わるまで A を描き続ける。固定の時間は待たない。
                    constexpr uint32_t FRAME_LIMIT = 200000;
                    for (uint32_t index = 0; index < FRAME_LIMIT; ++index)
                    {
                        fixture.RunFrame();
                        if (fixture.manager.GetActiveScene().name == "B")
                        {
                            break;
                        }
                        (void)render();
                        std::this_thread::yield();
                    }
                }
                if (kind != RunKind::Control)
                {
                    gpu.DiscardHistory();
                }
            }
            if (kind != RunKind::Async)
            {
                fixture.RunFrame();
            }
            REQUIRE(fixture.manager.GetActiveScene().name == "B");
            result.emplace();
            result->frame = render();
            result->debug_messages = gpu.GetDebugMessageCount();
            result->material_reads = gpu.GetMaterialCache().GetFileReadCount();
            result->model_reads = models.GetFileReadCount();
            gpu.view_state = nullptr;
            gpu.on_frame_begin = {};
            gpu.model_source = {};
            if (uses_model)
            {
                models.ReleaseAll(gpu.GetModelUploader());
            }
            fixture.manager.SetAssetPreloader(nullptr);
        }
        extract.models = nullptr;
        extract.scene = {};
        return result;
    }

    struct ImageDifference
    {
        // どちらも 1/255 の単位。
        double mean = 0.0;
        double max = 0.0;
        // 差が最大の値の番号（画素 × チャンネル）。
        size_t worst_index = 0;
    };

    ImageDifference Compare(const FloatImage& left, const FloatImage& right)
    {
        REQUIRE(left.values.size() == right.values.size());
        REQUIRE_FALSE(left.values.empty());
        ImageDifference difference;
        for (size_t index = 0; index < left.values.size(); ++index)
        {
            const double error = std::abs(static_cast<double>(left.values[index]) - right.values[index]) * 255.0;
            difference.mean += error;
            if (error > difference.max)
            {
                difference.max = error;
                difference.worst_index = index;
            }
        }
        difference.mean /= static_cast<double>(left.values.size());
        return difference;
    }

    double MeanOf(const FloatImage& image)
    {
        double sum = 0.0;
        for (const float value : image.values)
        {
            sum += value;
        }
        return image.values.empty() ? 0.0 : sum / static_cast<double>(image.values.size());
    }

    // 履歴を捨てた B の 1 フレーム目が、B から始めた 1 フレーム目と合うこと。has_control が真なら、捨てない回は
    // 合わないこと（このテストが、残った履歴を見分けられること）も確かめる。
    void CheckCase(const Case& test_case, bool has_control)
    {
        const double mean_tolerance = Tests::GetTolerance("image_test.mean_absolute_error");
        const double max_tolerance = Tests::GetTolerance("image_test.max_error");
        const auto fresh = RunCase(test_case, RunKind::Fresh);
        if (!fresh.has_value())
        {
            return;
        }
        const auto switched = RunCase(test_case, RunKind::Switched);
        REQUIRE(switched.has_value());
        const ImageDifference difference = Compare(switched->frame.output, fresh->frame.output);
        const size_t worst_pixel = difference.worst_index / fresh->frame.output.channels;
        LogInfo(std::format("scene switch image: mean {:.3f}, max {:.3f} at ({}, {}) channel {}", difference.mean,
                            difference.max, worst_pixel % IMAGE_SIZE, worst_pixel / IMAGE_SIZE,
                            difference.worst_index % fresh->frame.output.channels));
        CHECK(MeanOf(fresh->frame.scene_color) > 0.0);
        CHECK(difference.mean <= mean_tolerance);
        CHECK(difference.max <= max_tolerance);
        CHECK(fresh->debug_messages == 0);
        CHECK(switched->debug_messages == 0);
        if (has_control)
        {
            const auto control = RunCase(test_case, RunKind::Control);
            REQUIRE(control.has_value());
            const ImageDifference kept = Compare(control->frame.output, fresh->frame.output);
            LogInfo(std::format("scene switch image (control): mean {:.3f}, max {:.3f}", kept.mean, kept.max));
            CHECK(kept.max > max_tolerance);
            CHECK(control->debug_messages == 0);
        }
    }

    constexpr float BRIGHT_LUMENS = 100000.0f;

    // 骨の重みのあるメッシュ。1 本の骨に 100% の重みを乗せた、固定のシードの三角形。
    constexpr uint32_t BONE_COUNT = 3;

    float NextRandom(uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    }

    Asset::MeshPrimitive MakeSkinnedPrimitive()
    {
        constexpr uint32_t VERTEX_COUNT = 300;
        Asset::MeshPrimitive primitive;
        uint32_t state = 20261228;
        for (uint32_t index = 0; index < VERTEX_COUNT; ++index)
        {
            Asset::Vertex vertex;
            vertex.position = {NextRandom(state) * 2.0f - 1.0f, NextRandom(state) * 2.0f, NextRandom(state) - 0.5f};
            vertex.normal = {0.0f, 0.0f, -1.0f};
            vertex.uv = {NextRandom(state), NextRandom(state)};
            primitive.vertices.push_back(vertex);
            Asset::SkinVertex skin;
            skin.joints[0] = static_cast<uint16_t>((index / 3) % BONE_COUNT);
            skin.weights[0] = 1.0f;
            primitive.skin_vertices.push_back(skin);
        }
        for (uint32_t index = 0; index + 2 < VERTEX_COUNT; index += 3)
        {
            primitive.indices.insert(primitive.indices.end(), {index, index + 1, index + 2});
        }
        return primitive;
    }

    std::vector<Matrix4x4> MakeBones(float angle)
    {
        std::vector<Matrix4x4> bones;
        for (uint32_t bone = 0; bone < BONE_COUNT; ++bone)
        {
            const float theta = angle + 0.4f * static_cast<float>(bone);
            const Float4 rotation = {0.0f, std::sin(theta * 0.5f), 0.0f, std::cos(theta * 0.5f)};
            bones.push_back(Multiply(MakeRotation(rotation), MakeTranslation({0.3f * bone, 0.0f, 0.1f})));
        }
        return bones;
    }

    // 骨の角度だけが違う A（2 フレーム）と B（1 フレーム）を描き、B のフレームを返す。
    RunResult RunSkinned(RunKind kind)
    {
        constexpr float ANGLE_A = 0.3f;
        constexpr float ANGLE_B = 0.9f;
        DeferredFixture gpu(IMAGE_SIZE, IMAGE_SIZE);
        gpu.extra_meshes.push_back(MakeSkinnedPrimitive());
        // 前のフレームの変形後の頂点を Motion Vectors に使うのは、MToon の描画。
        const uint32_t toon = gpu.AddToonMaterial(RenderPipeline::MToonMaterialGpu{});
        RenderPipeline::RenderScene scene;
        scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon, .mtoon = true});
        scene.uniform_environment = Float3{0.5f, 0.5f, 0.5f};
        scene.camera = RenderPipeline::RenderCamera{
            .camera = RenderPipeline::Camera::LookAt({0.0f, 1.0f, -4.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f})};
        RenderPipeline::RenderMeshItem item;
        item.world = MakeTranslation({0.0f, 0.0f, 0.0f});
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = static_cast<uint32_t>(Asset::BuiltinAssets::CreateModelData().meshes.size());
        item.material_first = 0;
        item.material_count = 1;
        item.bone_first = 0;
        item.bone_count = BONE_COUNT;
        scene.meshes.push_back(item);
        if (kind != RunKind::Fresh)
        {
            scene.bone_matrices = MakeBones(ANGLE_A);
            (void)gpu.Render(scene);
            (void)gpu.Render(scene);
            if (kind == RunKind::Switched)
            {
                gpu.DiscardHistory();
            }
        }
        scene.bone_matrices = MakeBones(ANGLE_B);
        RunResult result;
        result.frame = gpu.Render(scene);
        result.debug_messages = gpu.GetDebugMessageCount();
        return result;
    }

    // Motion Vectors の差の最大（UV の単位）。
    double MaxMotionDifference(const FloatImage& left, const FloatImage& right)
    {
        REQUIRE(left.values.size() == right.values.size());
        REQUIRE_FALSE(left.values.empty());
        double worst = 0.0;
        for (size_t index = 0; index < left.values.size(); ++index)
        {
            worst = std::max(worst, std::abs(static_cast<double>(left.values[index]) - right.values[index]));
        }
        return worst;
    }
}

TEST_CASE("scene switch: the first image matches a fresh start")
{
    SUBCASE("TAA jitter")
    {
        Case test_case;
        test_case.shared.uses_taa = true;
        CheckCase(test_case, true);
    }
    SUBCASE("exposure")
    {
        Case test_case;
        test_case.shared.exposure = ExposureKind::Automatic;
        test_case.a.lumens = BRIGHT_LUMENS;
        CheckCase(test_case, true);
    }
    SUBCASE("surface cache")
    {
        Case test_case;
        test_case.shared.uses_surface_cache = true;
        test_case.shared.is_indirect_only = true;
        test_case.shared.fixed_ev = 1.0f;
        test_case.a.lumens = BRIGHT_LUMENS;
        CheckCase(test_case, true);
    }
    SUBCASE("reflection probe")
    {
        Case test_case;
        test_case.shared.has_probe = true;
        test_case.shared.has_metal_sphere = true;
        test_case.a.color = {1.0f, 0.05f, 0.05f, 1.0f};
        test_case.b.color = {0.05f, 0.05f, 1.0f, 1.0f};
        CheckCase(test_case, true);
    }
    SUBCASE("environment cube")
    {
        Case test_case;
        test_case.shared.has_sky = true;
        test_case.shared.fixed_ev = 12.0f;
        // 止まった太陽が急に動くと、環境キューブは自分で全面を作り直す。動かし続けて、古い面を残す。
        test_case.a.sun_degrees = 60.0f;
        test_case.a.sun_degrees_per_frame = 1.0f;
        CheckCase(test_case, true);
    }
    SUBCASE("everything")
    {
        Case test_case;
        test_case.shared.uses_taa = true;
        test_case.shared.exposure = ExposureKind::Automatic;
        test_case.shared.has_probe = true;
        test_case.shared.has_metal_sphere = true;
        test_case.shared.has_sky = true;
        {
            const DeferredFixture probe(IMAGE_SIZE, IMAGE_SIZE);
            test_case.shared.uses_surface_cache = !probe.SkipWithoutRaytracing();
        }
        test_case.a.lumens = BRIGHT_LUMENS;
        test_case.a.sun_degrees = 60.0f;
        test_case.a.sun_degrees_per_frame = 1.0f;
        CheckCase(test_case, true);
    }
}

TEST_CASE("scene asset loader: the image matches a plain LoadScene")
{
    // TAA なし、固定の露出。B だけが、画像を持つ材質か、MToon のモデルを使う。
    Case test_case;
    SUBCASE("a material with an image")
    {
        test_case.b.sphere_material = "7b02000000000000000000000000000e";
    }
    SUBCASE("a VRM model")
    {
        test_case.b.sphere_model = "5a1e7c0d3b6f4e2a8c9d1f0b2a3c4d5e";
    }
    const auto plain = RunCase(test_case, RunKind::Switched);
    const auto loaded = RunCase(test_case, RunKind::Async);
    REQUIRE(plain.has_value());
    REQUIRE(loaded.has_value());
    CHECK(MeanOf(plain->frame.scene_color) > 0.0);
    const ImageDifference difference = Compare(loaded->frame.output, plain->frame.output);
    CHECK(difference.max == 0.0);
    // 裏で読んだ回は、B の材質と画像、モデルを、メインスレッドで読まない。
    if (test_case.b.sphere_model.empty())
    {
        CHECK(loaded->material_reads < plain->material_reads);
    }
    else
    {
        CHECK(loaded->model_reads < plain->model_reads);
        // モデルが絵に出ていること。
        Case hidden_case;
        hidden_case.b.hides_sphere = true;
        const auto hidden = RunCase(hidden_case, RunKind::Switched);
        REQUIRE(hidden.has_value());
        CHECK(Compare(plain->frame.output, hidden->frame.output).max > 0.0);
    }
    CHECK(plain->debug_messages == 0);
    CHECK(loaded->debug_messages == 0);
}

TEST_CASE("scene switch: the first skinned frame has no old vertices")
{
    const double tolerance = Tests::GetTolerance("motion_vector.error_pixels") / static_cast<double>(IMAGE_SIZE);
    const RunResult fresh = RunSkinned(RunKind::Fresh);
    const RunResult switched = RunSkinned(RunKind::Switched);
    const RunResult control = RunSkinned(RunKind::Control);

    const double motion = MaxMotionDifference(switched.frame.motion_vectors, fresh.frame.motion_vectors);
    const double kept = MaxMotionDifference(control.frame.motion_vectors, fresh.frame.motion_vectors);
    const ImageDifference difference = Compare(switched.frame.output, fresh.frame.output);
    LogInfo(
        std::format("scene switch skinned: motion {:e}, control {:e}, image max {:.3f}", motion, kept, difference.max));
    CHECK(motion <= tolerance);
    CHECK(difference.mean <= Tests::GetTolerance("image_test.mean_absolute_error"));
    CHECK(difference.max <= Tests::GetTolerance("image_test.max_error"));
    // 捨てない回は、A の頂点からの動きが残る。
    CHECK(kept > tolerance);
    CHECK(fresh.debug_messages == 0);
    CHECK(switched.debug_messages == 0);
    CHECK(control.debug_messages == 0);
}

TEST_CASE("scene switch: the first image keeps a fixed exposure")
{
    Case test_case;
    test_case.a.lumens = BRIGHT_LUMENS;
    SUBCASE("fixed exposure")
    {
        test_case.shared.fixed_ev = 10.0f;
        CheckCase(test_case, false);
    }
    SUBCASE("physical camera")
    {
        test_case.shared.exposure = ExposureKind::None;
        CheckCase(test_case, false);
    }
    SUBCASE("automatic exposure on an extra view")
    {
        test_case.shared.exposure = ExposureKind::Automatic;
        test_case.shared.uses_extra_view = true;
        CheckCase(test_case, true);
    }
}
