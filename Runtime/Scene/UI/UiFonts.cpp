#include "pch.h"
#include "Scene/UI/UiFonts.h"

namespace SDEngine::Scene
{
    namespace
    {
        Asset::FontLibrary* fonts = nullptr;
    }

    void SetUiFonts(Asset::FontLibrary* value) noexcept
    {
        fonts = value;
    }

    Asset::FontLibrary* GetUiFonts() noexcept
    {
        return fonts;
    }
}
