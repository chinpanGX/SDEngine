#include "pch.h"

#include "RenderHardwareInterface/Format.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Internal.h"

namespace SDEngine::RenderHardwareInterface
{
    uint32_t GetBytesPerPixel(Format format) noexcept
    {
        switch (format)
        {
        case Format::Rgba8Unorm:
        case Format::Rgba8UnormSrgb:
        case Format::R32Uint:
            return 4;
        case Format::D32FloatS8X24Uint:
            return 8;
        }
        Check(false, "知らない形式");
        return 0;
    }

    namespace Detail
    {
        DXGI_FORMAT ToDxgiFormat(Format format) noexcept
        {
            switch (format)
            {
            case Format::Rgba8Unorm:
                return DXGI_FORMAT_R8G8B8A8_UNORM;
            case Format::Rgba8UnormSrgb:
                return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            case Format::R32Uint:
                return DXGI_FORMAT_R32_UINT;
            case Format::D32FloatS8X24Uint:
                return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            }
            Check(false, "知らない形式");
            return DXGI_FORMAT_UNKNOWN;
        }
    }
}
