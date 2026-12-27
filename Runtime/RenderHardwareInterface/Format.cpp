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
        case Format::Rg16Float:
        case Format::D32Float:
        case Format::Rgb10A2Unorm:
        case Format::R32Float:
            return 4;
        case Format::Rgba16Float:
        case Format::D32FloatS8X24Uint:
            return 8;
        case Format::R8Unorm:
            return 1;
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
            case Format::Rgba16Float:
                return DXGI_FORMAT_R16G16B16A16_FLOAT;
            case Format::Rg16Float:
                return DXGI_FORMAT_R16G16_FLOAT;
            case Format::D32FloatS8X24Uint:
                return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            case Format::D32Float:
                return DXGI_FORMAT_D32_FLOAT;
            case Format::Rgb10A2Unorm:
                return DXGI_FORMAT_R10G10B10A2_UNORM;
            case Format::R32Float:
                return DXGI_FORMAT_R32_FLOAT;
            case Format::R8Unorm:
                return DXGI_FORMAT_R8_UNORM;
            }
            Check(false, "知らない形式");
            return DXGI_FORMAT_UNKNOWN;
        }
    }
}
