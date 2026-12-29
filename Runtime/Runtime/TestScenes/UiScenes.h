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

    // Input Field。空（Placeholder が出る）、文字、全部を選んだ入力中、Password、複数行。
    // 選択とカーソルは、再生と入力が無いと出ないので、入力を渡して撮る。
    Result<TestSceneImage> RenderUiInputFieldEmpty(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiInputFieldText(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiInputFieldSelection(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiInputFieldPassword(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiInputFieldMultiLine(Rhi::Device& device, const TestSceneRequest& request);

    // 日本語入力。空の欄を押しただけ、変換中の文字（下線）、文節を変換している（終わりの 2 字が太い下線）。
    Result<TestSceneImage> RenderUiInputFieldImeOff(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiInputFieldImeTyping(Rhi::Device& device, const TestSceneRequest& request);
    Result<TestSceneImage> RenderUiInputFieldImeConverting(Rhi::Device& device, const TestSceneRequest& request);
}
