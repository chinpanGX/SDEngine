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
            return 4;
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
            }
            Check(false, "知らない形式");
            return DXGI_FORMAT_UNKNOWN;
        }
    }
}
