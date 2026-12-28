#include "pch.h"
#include "Scene/UI/UiContentProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        IUiContentProvider* provider = nullptr;
    }

    void SetUiContentProvider(IUiContentProvider* value) noexcept
    {
        provider = value;
    }

    IUiContentProvider* GetUiContentProvider() noexcept
    {
        return provider;
    }
}
