#pragma once

// RenderHardwareInterface の .cpp だけが読むヘッダ（d3d12.h を RenderHardwareInterface
// の外に出さないため。cpp-runtime.md）。

#include "RenderHardwareInterface/Format.h"

namespace SDEngine::RenderHardwareInterface::Detail
{
    [[nodiscard]] DXGI_FORMAT ToDxgiFormat(Format format) noexcept;
}
