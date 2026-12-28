#include "Runtime/App/MaterialEdits.h"

#include "Asset/MaterialLoader.h"
#include "Asset/ParticleMaterialLoader.h"

namespace SDEngine::App
{
    bool ApplyMaterialEdit(RenderPipeline::MaterialCache& materials,
                           RenderPipeline::ParticleMaterialCache& particle_materials, const PendingMaterialEdit& edit)
    {
        if (!edit.is_set)
        {
            return particle_materials.IsParticleMaterial(edit.guid)
                       ? particle_materials.PatchDocument(edit.guid, edit.path, edit.value)
                       : materials.PatchDocument(edit.guid, edit.path, edit.value);
        }
        // 粒を先に試す。粒の表は、粒でない YAML を、警告を書かずに断る。
        if (particle_materials.SetDocument(edit.guid, edit.yaml))
        {
            materials.SetOtherShader(edit.guid);
            return true;
        }
        if (materials.SetDocument(edit.guid, edit.yaml))
        {
            particle_materials.SetOtherShader(edit.guid);
            return true;
        }
        return false;
    }

    bool IsValidMaterialEdit(const PendingMaterialEdit& edit)
    {
        if (edit.is_set)
        {
            return Asset::LoadMaterial(edit.yaml).has_value() || Asset::LoadParticleMaterial(edit.yaml).has_value();
        }
        Asset::LitMaterialDesc lit;
        Asset::ParticleMaterialDesc particle;
        return Asset::ApplyMaterialPatch(lit, edit.path, edit.value) ||
               Asset::ApplyParticleMaterialPatch(particle, edit.path, edit.value);
    }
}
