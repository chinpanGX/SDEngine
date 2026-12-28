#include "pch.h"
#include "Scene/Physics/PhysicsMaterialProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        IPhysicsMaterialProvider* provider = nullptr;
    }

    void SetPhysicsMaterialProvider(IPhysicsMaterialProvider* value) noexcept
    {
        provider = value;
    }

    IPhysicsMaterialProvider* GetPhysicsMaterialProvider() noexcept
    {
        return provider;
    }
}
