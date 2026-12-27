#pragma once

#include "Core/Result.h"
#include "Runtime/TestScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"

// ゲーム内 UI の部品の画像テスト。状態や色を直に書かず、入力を渡して、登録したシステムに状態を作らせる。

namespace SDEngine::TestScenes
{
    // Button の 4 つの状態の色。マウスが外、マウスが上、左を押したまま、Interactable が偽。
    Result<TestSceneImage> RenderUiButtonNormal(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiButtonHighlighted(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiButtonPressed(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiButtonDisabled(Rhi::Device& device, const TestSceneRequest& request);
}
