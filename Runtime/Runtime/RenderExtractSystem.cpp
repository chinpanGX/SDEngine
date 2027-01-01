#include "Runtime/RenderExtractSystem.h"

#include <algorithm>
#include <cmath>

#include <DirectXMath.h>

#include "Core/FrameTiming.h"
#include "Runtime/AudioGizmoExtract.h"
#include "Runtime/ColliderGizmoExtract.h"
#include "Runtime/ParticleExtract.h"
#include "Scene/Camera.h"
#include "Scene/MainCamera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/LocalToWorld.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/ReflectionProbe.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/SkinBinding.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/SkinningPoseSystem.h"
#include "Scene/SunLight.h"
#include "Scene/Vrm/VrmSkinBinder.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine
{
    namespace
    {
        constexpr float DEGREES_TO_RADIANS = 0.017453292519943295f;

        Matrix4x4 ToMatrix(const DirectX::XMFLOAT4X4& source)
        {
            Matrix4x4 result;
            for (int32_t row = 0; row < 4; ++row)
            {
                for (int32_t column = 0; column < 4; ++column)
                {
                    result.m[row][column] = source.m[row][column];
                }
            }
            return result;
        }

        // ワールド行列は、ワールド行列を持たない（Transform の無い）エンティティでは単位行列。
        DirectX::XMFLOAT4X4 GetWorld(Scene::Entity entity)
        {
            return entity.Has<Scene::LocalToWorld>() ? entity.Read<Scene::LocalToWorld>().matrix
                                                     : Scene::LocalToWorld{}.matrix;
        }

        bool IsActive(Scene::Entity entity)
        {
            return !entity.Has<Scene::EntityInfo>() || entity.Read<Scene::EntityInfo>().is_active;
        }

        // 行列の行（拡大縮小が掛かった軸）の向き。長さ 0 の行は +Z にする。
        Float3 RowDirection(const DirectX::XMFLOAT4X4& world, int32_t row)
        {
            return Normalize(Float3{world.m[row][0], world.m[row][1], world.m[row][2]}, {0.0f, 0.0f, 1.0f});
        }

        // 位置と回転（拡大縮小は捨てる）を、描画の Camera にする。回転は、行の長さを 1 にしてクォータニオンにする。
        RenderPipeline::Camera MakeCamera(const DirectX::XMFLOAT4X4& world, const Scene::Camera& camera)
        {
            DirectX::XMFLOAT4X4 rotation = world;
            for (int32_t row = 0; row < 3; ++row)
            {
                const Float3 axis = RowDirection(world, row);
                rotation.m[row][0] = axis.x;
                rotation.m[row][1] = axis.y;
                rotation.m[row][2] = axis.z;
            }
            rotation.m[3][0] = rotation.m[3][1] = rotation.m[3][2] = 0.0f;
            rotation.m[0][3] = rotation.m[1][3] = rotation.m[2][3] = 0.0f;
            rotation.m[3][3] = 1.0f;
            DirectX::XMFLOAT4 quaternion;
            DirectX::XMStoreFloat4(&quaternion,
                                   DirectX::XMQuaternionRotationMatrix(DirectX::XMLoadFloat4x4(&rotation)));

            RenderPipeline::Camera result;
            result.position = {world.m[3][0], world.m[3][1], world.m[3][2]};
            result.rotation = {quaternion.x, quaternion.y, quaternion.z, quaternion.w};
            result.fov_y = camera.field_of_view * DEGREES_TO_RADIANS;
            result.near_plane = camera.near_clip_plane;
            result.far_plane = camera.far_clip_plane;
            return result;
        }

        RenderPipeline::RenderLightType ToRenderLightType(Scene::LightType type)
        {
            switch (type)
            {
            case Scene::LightType::Spot:
                return RenderPipeline::RenderLightType::Spot;
            case Scene::LightType::Point:
                return RenderPipeline::RenderLightType::Point;
            case Scene::LightType::Directional:
                break;
            }
            return RenderPipeline::RenderLightType::Directional;
        }
    }

    RenderExtractContext& GetRenderExtractContext()
    {
        static RenderExtractContext context;
        return context;
    }

    void RenderExtractSystem::Update(Scene::SystemContext& context)
    {
        Scene::Scene& scene = context.scene;
        RenderExtractContext& extract = GetRenderExtractContext();
        RenderPipeline::RenderScene& out = extract.scene;
        out.Clear();
        out.delta_seconds = context.time.delta_seconds;
        // シーンを切り替えたフレームは、前のフレームの値を使わない。同じ GUID のカメラと物でも、別のシーンの
        // 物なので、前の位置との差を動きとして渡さないため。
        // シーンを足すか閉じるだけのフレームでは、残った物の前のフレームの値を使い続ける。
        if (context.scene_manager != nullptr && context.scene_manager->GetSwitchCount() != this->switch_count)
        {
            this->switch_count = context.scene_manager->GetSwitchCount();
            this->previous_camera.reset();
            this->previous_camera_entity = {};
            this->previous_camera_pick_id = 0;
            this->previous_worlds.clear();
        }

        // カメラ: Tag が MainCamera の最初のカメラ（Hierarchy の順）を描く。無いときは、最初の有効でアクティブなカメラ
        // （Tag を付けていないシーンの絵を変えないため。Game View は is_main
        // が偽なら「メインカメラがありません」を出す）。 Volume パネルの Camera
        // の候補には、有効でアクティブなカメラをすべて、Tag が MainCamera のものを先頭に並べる。
        const std::optional<Scene::Entity> main_camera = Scene::FindMainCamera(scene);
        if (main_camera && main_camera->Has<Scene::EntityInfo>())
        {
            out.main_camera_name = main_camera->Read<Scene::EntityInfo>().name;
        }
        size_t main_camera_count = 0;
        Guid chosen_entity{};
        uint32_t chosen_pick_id = 0;
        scene.ForEach<Scene::Camera>([&](Scene::Entity entity) {
            const Scene::Camera& camera = entity.Read<Scene::Camera>();
            if (!camera.enabled || !IsActive(entity))
            {
                return;
            }
            const RenderPipeline::Camera render_camera = MakeCamera(GetWorld(entity), camera);
            const bool is_chosen = main_camera ? entity.GetGuid() == main_camera->GetGuid() : !out.camera.has_value();
            if (is_chosen)
            {
                chosen_entity = entity.GetGuid();
                chosen_pick_id = entity.GetPickId();
                out.camera = RenderPipeline::RenderCamera{
                    .camera = render_camera,
                    .volume_mask = camera.volume_mask.bits,
                    .aperture = camera.aperture,
                    .shutter_speed = camera.shutter_speed,
                    .iso = camera.iso,
                    .dithering = camera.dithering,
                    .anti_aliasing = static_cast<RenderPipeline::AntiAliasingMode>(camera.antialiasing),
                    .is_main = main_camera.has_value(),
                    .solid_background = camera.background_type == Scene::CameraBackgroundType::SolidColor,
                    .background_color = {camera.background_color.r, camera.background_color.g,
                                         camera.background_color.b}};
            }
            RenderPipeline::RenderCameraEntry entry{.entity = entity.GetGuid(),
                                                    .position = render_camera.position,
                                                    .volume_mask = camera.volume_mask.bits,
                                                    .entity_index = entity.GetPickId()};
            bool is_main = false;
            if (entity.Has<Scene::EntityInfo>())
            {
                const Scene::EntityInfo& info = entity.Read<Scene::EntityInfo>();
                is_main = info.tag_string == "MainCamera";
            }
            if (is_main)
            {
                out.cameras.insert(out.cameras.begin() + static_cast<std::ptrdiff_t>(main_camera_count),
                                   std::move(entry));
                ++main_camera_count;
            }
            else
            {
                out.cameras.push_back(std::move(entry));
            }
        });

        if (out.camera)
        {
            if (chosen_entity == this->previous_camera_entity && chosen_pick_id == this->previous_camera_pick_id)
            {
                out.camera->previous_camera = this->previous_camera;
            }
            this->previous_camera = out.camera->camera;
            this->previous_camera_entity = chosen_entity;
            this->previous_camera_pick_id = chosen_pick_id;
        }

        // 光: 有効でアクティブなもの。Directional の向きは、ワールド行列の +Z（Unity
        // と同じ）の逆が、面から光源への向き。
        scene.ForEach<Scene::Light>([&](Scene::Entity entity) {
            const Scene::Light& light = entity.Read<Scene::Light>();
            if (!light.enabled || !IsActive(entity))
            {
                return;
            }
            const DirectX::XMFLOAT4X4 world = GetWorld(entity);
            const Float3 forward = RowDirection(world, 2);
            out.lights.push_back({.type = ToRenderLightType(light.type),
                                  .position = {world.m[3][0], world.m[3][1], world.m[3][2]},
                                  .to_light = {-forward.x, -forward.y, -forward.z},
                                  .color = {light.color.r, light.color.g, light.color.b},
                                  .intensity = light.intensity,
                                  .cast_shadows = light.shadow_type != Scene::ShadowType::NoShadows,
                                  .depth_bias = light.depth_bias,
                                  .normal_bias = light.normal_bias,
                                  .range = light.range,
                                  .spot_angle = light.spot_angle,
                                  .inner_spot_angle = light.inner_spot_angle,
                                  .entity_index = entity.GetPickId()});
        });

        out.environment_intensity = scene.GetRenderSettings().ambient_intensity;
        out.reflection_intensity = scene.GetRenderSettings().reflection_intensity;
        // 太陽: RenderSettings の Sun Source を優先し、空か参照先が無ければ最も明るい Directional
        // Light（ResolveSunLight）。向きは lights の Directional と同じ。
        if (const std::optional<Scene::Entity> sun = Scene::ResolveSunLight(scene))
        {
            const Scene::Light& light = sun->Read<Scene::Light>();
            const DirectX::XMFLOAT4X4 world = GetWorld(*sun);
            const Float3 forward = RowDirection(world, 2);
            out.sun = RenderPipeline::RenderSun{.to_light = {-forward.x, -forward.y, -forward.z},
                                                .color = {light.color.r, light.color.g, light.color.b},
                                                .intensity = light.intensity};
        }

        // Reflection Probe: アクティブなもの。箱は軸に沿った箱にし、ワールドの拡大縮小の絶対値を大きさに掛ける。
        scene.ForEach<Scene::ReflectionProbe>([&](Scene::Entity entity) {
            if (!IsActive(entity))
            {
                return;
            }
            const Scene::ReflectionProbe& probe = entity.Read<Scene::ReflectionProbe>();
            const DirectX::XMFLOAT4X4 world = GetWorld(entity);
            const auto axis_length = [&](int32_t row) {
                return std::sqrt(world.m[row][0] * world.m[row][0] + world.m[row][1] * world.m[row][1] +
                                 world.m[row][2] * world.m[row][2]);
            };
            const Float3 position = {world.m[3][0], world.m[3][1], world.m[3][2]};
            out.reflection_probes.push_back(
                {.box_center = {position.x + probe.box_offset.x, position.y + probe.box_offset.y,
                                position.z + probe.box_offset.z},
                 .box_size = {probe.box_size.x * axis_length(0), probe.box_size.y * axis_length(1),
                              probe.box_size.z * axis_length(2)},
                 .box_projection = probe.box_projection,
                 .capture_position = position});
        });

        // メッシュ: MeshFilter と有効な MeshRenderer を持つアクティブなエンティティ。
        this->current_worlds.clear();
        if (extract.models != nullptr)
        {
            ModelLibrary& models = *extract.models;
            const auto add_mesh = [&](Scene::Entity entity, const AssetRef& mesh_ref,
                                      const std::vector<AssetRef>& materials, bool skinned) {
                const auto mesh = models.FindMesh(mesh_ref);
                if (!mesh)
                {
                    return;
                }
                RenderPipeline::RenderMeshItem item;
                if (skinned)
                {
                    // skin を結び直し（初回だけ）、ボーン行列を作り直す（変わったときだけ）。
                    if (!Scene::BindVrmSkin(entity, models.GetModel(mesh->model), mesh->mesh))
                    {
                        return;
                    }
                    Scene::UpdateSkinPose(scene, entity);
                    const Scene::SkinBinding& binding = entity.Read<Scene::SkinBinding>();
                    item.bone_first = static_cast<uint32_t>(out.bone_matrices.size());
                    item.bone_count = static_cast<uint32_t>(binding.bone_matrices.size());
                    for (const DirectX::XMFLOAT4X4& matrix : binding.bone_matrices)
                    {
                        out.bone_matrices.push_back(ToMatrix(matrix));
                    }
                }
                item.world = ToMatrix(GetWorld(entity));
                const Guid entity_guid = entity.GetGuid();
                const auto previous =
                    std::ranges::lower_bound(this->previous_worlds, entity_guid, {}, &EntityWorld::entity);
                const uint32_t pick_id = entity.GetPickId();
                item.previous_world = previous != this->previous_worlds.end() && previous->entity == entity_guid &&
                                              previous->pick_id == pick_id
                                          ? previous->world
                                          : item.world;
                this->current_worlds.push_back({.entity = entity_guid, .world = item.world, .pick_id = pick_id});
                item.model = mesh->model;
                item.mesh = mesh->mesh;
                item.material_first = static_cast<uint32_t>(out.materials.size());
                for (const AssetRef& reference : materials)
                {
                    if (models.IsLitMaterialFile(reference))
                    {
                        out.materials.push_back(RenderPipeline::RenderMaterialRef{.asset = reference});
                        continue;
                    }
                    const auto material = models.FindMaterial(reference);
                    out.materials.push_back(
                        material
                            ? RenderPipeline::RenderMaterialRef{.model = material->model,
                                                                .material = material->material,
                                                                .mtoon =
                                                                    !models.GetMToonMaterials(material->model).empty()}
                            : RenderPipeline::RenderMaterialRef{});
                }
                item.material_count = static_cast<uint32_t>(materials.size());
                item.selected = std::ranges::find(extract.selection, entity.GetGuid()) != extract.selection.end();
                item.entity_index = pick_id;
                out.meshes.push_back(item);
            };
            scene.ForEach<Scene::MeshRenderer>([&](Scene::Entity entity) {
                const Scene::MeshRenderer& renderer = entity.Read<Scene::MeshRenderer>();
                if (!renderer.enabled || !entity.Has<Scene::MeshFilter>() || !IsActive(entity))
                {
                    return;
                }
                add_mesh(entity, entity.Read<Scene::MeshFilter>().mesh, renderer.materials, false);
            });
            scene.ForEach<Scene::SkinnedMeshRenderer>([&](Scene::Entity entity) {
                const Scene::SkinnedMeshRenderer& renderer = entity.Read<Scene::SkinnedMeshRenderer>();
                if (!renderer.enabled || !IsActive(entity))
                {
                    return;
                }
                add_mesh(entity, renderer.mesh, renderer.materials, true);
            });
        }

        std::ranges::sort(this->current_worlds, {}, &EntityWorld::entity);
        std::swap(this->previous_worlds, this->current_worlds);

        // Volume: Layer、有効、ワールド行列は VolumeInputBuilder が入れる。
        static const VolumeProfileResolver NO_PROFILES = [](std::string_view) { return nullptr; };
        const VolumeProfileResolver& resolve_profile = extract.volume_profiles ? extract.volume_profiles : NO_PROFILES;
        this->volume_inputs.Build(scene, resolve_profile, out.volumes);
        // 選択: 選んでいる Volume のギズモを強調する。
        for (RenderPipeline::VolumeInput& volume : out.volumes)
        {
            volume.selected = std::ranges::find(extract.selection, volume.entity) != extract.selection.end();
        }
        // 選択: 選んでいるエンティティの Collider の線。
        ExtractColliderGizmos(scene, extract.selection, out.colliders);
        // 音のアイコンは、ライト、カメラ、Volume のアイコンが出るエンティティを飛ばす。3 つの列を埋めたあとに集める。
        ExtractAudioRanges(scene, extract.selection, out.audio_ranges);
        ExtractAudioIcons(scene, out);
        ExtractParticles(scene, out, extract.models);
        this->particle_shape_gizmos.Extract(scene, extract.selection, out.particle_shapes);
    }

    // Presentation は、Simulation（Transform の計算）のあと。停止中の編集も画面に出すので、Always。
    SDENGINE_SYSTEM(RenderExtractSystem, FrameTiming::Presentation, .after = {"SkinningPoseSystem"},
                    .run_mode = Scene::SystemRunMode::Always)
}
