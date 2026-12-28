#include "pch.h"
#include "Scene/Particles/ParticleSystemRenderer.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(ParticleSortMode, None, ByDistance, OldestInFront, YoungestInFront)

    SDENGINE_COMPONENT(ParticleSystemRenderer, "Effects", ClassId::ParticleSystemRenderer, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(material, .asset_type = "Material"), SDENGINE_FIELD(sort_mode),
                       SDENGINE_FIELD(min_particle_size), SDENGINE_FIELD(max_particle_size))
}
