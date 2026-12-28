#pragma once

#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::EditorLink
{
    // エディタの Clear All PlayerPrefs を受ける。自分の命令でなければ何もしない。メインスレッドで呼ぶ。
    void HandlePlayerPrefsMessage(const Envelope& envelope);
}
