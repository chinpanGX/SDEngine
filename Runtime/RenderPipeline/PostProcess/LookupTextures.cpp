#include "pch.h"
#include "RenderPipeline/PostProcess/LookupTextures.h"

namespace SDEngine::RenderPipeline
{
    bool IsValidLookupTexture(const LookupTextureInfo& info)
    {
        return !info.srgb && info.mip_count == 1 && info.height >= 2 && info.width == info.height * info.height;
    }
}
