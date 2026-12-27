#pragma once

#include "Core/Result.h"
#include "Runtime/TestScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"

// 字の見本（12、16、32 px の日本語を、白地と黒地に並べる）。小さい字の読みやすさを、人が見て確かめる。

namespace SDEngine::TestScenes
{
    Result<TestSceneImage> RenderUiGlyphs(Rhi::Device& device, const TestSceneRequest& request);
}
