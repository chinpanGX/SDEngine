#include "pch.h"
#include "Scene/Particles/ParticleSystemRenderer.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(ParticleSortMode, None, ByDistance, OldestInFront, YoungestInFront)
    SDENGINE_ENUM(ParticleRenderMode, Billboard, Stretch, HorizontalBillboard, VerticalBillboard, Mesh)
    SDENGINE_ENUM(ParticleRenderAlignment, View, World, Local, Facing, Velocity)

    SDENGINE_COMPONENT(
        ParticleSystemRenderer, "Effects", ClassId::ParticleSystemRenderer, SDENGINE_FIELD(enabled),
        SDENGINE_FIELD(material, .asset_type = "Material"), SDENGINE_FIELD(sort_mode),
        SDENGINE_FIELD(min_particle_size), SDENGINE_FIELD(max_particle_size), SDENGINE_FIELD(render_mode),
        SDENGINE_FIELD(render_alignment, .visible_if = FieldCondition::In("renderMode", {"Billboard", "Mesh"})),
        SDENGINE_FIELD(speed_scale, .visible_if = FieldCondition::Equals("renderMode", "Stretch")),
        SDENGINE_FIELD(length_scale, .visible_if = FieldCondition::Equals("renderMode", "Stretch")),
        SDENGINE_FIELD(mesh, .visible_if = FieldCondition::Equals("renderMode", "Mesh"), .asset_type = "Mesh"))
}
