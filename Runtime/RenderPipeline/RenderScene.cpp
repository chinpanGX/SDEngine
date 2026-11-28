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
        this->cameras.clear();
        this->main_camera_name.clear();
        this->sun.reset();
        this->reflection_probes.clear();
    }
}
