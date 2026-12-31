#include "pch.h"
#include "Scene/Physics/PhysicsMeshProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        IPhysicsMeshProvider* provider = nullptr;
    }

    void SetPhysicsMeshProvider(IPhysicsMeshProvider* value) noexcept
    {
        provider = value;
    }

    IPhysicsMeshProvider* GetPhysicsMeshProvider() noexcept
    {
        return provider;
    }
}
