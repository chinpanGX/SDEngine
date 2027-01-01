#include "pch.h"
#include "Scene/Particles/ParticleCollisionEvents.h"

#include "Scene/Particles/ParticleScene.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    std::span<const ParticleCollisionEvent> GetParticleCollisionEvents(Scene& scene)
    {
        const ParticleScene* const particles = scene.GetParticleScene();
        return particles != nullptr ? particles->GetCollisionEvents() : std::span<const ParticleCollisionEvent>();
    }
}
