#include "pch.h"

#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    void RenderScene::Clear() noexcept
    {
        this->meshes.clear();
        this->materials.clear();
        this->bone_matrices.clear();
        this->lights.clear();
        this->camera.reset();
        this->volumes.clear();
        this->colliders.clear();
        this->audio_ranges.clear();
        this->particle_shapes.clear();
        this->audio_icons.clear();
        this->cameras.clear();
        this->main_camera_name.clear();
        this->sun.reset();
        this->reflection_probes.clear();
        this->particles.clear();
        this->particle_batches.clear();
    }

    std::optional<Float3> ResolveBackgroundColor(const RenderScene& scene) noexcept
    {
        if (!scene.camera)
        {
            return std::nullopt;
        }
        // shortcut: 「空がある」を、太陽か一様な環境があることで決める（renderer は Volume の Physically Based Sky を
        // まだ解かず、既定の空を描く。太陽が無い空は黒い）、Volume の解決が renderer
        // に入ったら、オーバーライドの有無に替える。
        const bool has_sky = scene.sun.has_value() || scene.uniform_environment.has_value();
        if (scene.camera->solid_background || !has_sky)
        {
            return scene.camera->background_color;
        }
        return std::nullopt;
    }
}
