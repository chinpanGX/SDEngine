#pragma once

#include "Core/Input.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    struct InputInjectorOptions
    {
        // --test-mode で起動したとき。false のときは、InjectInput を受け付けない（D-EDT-16）。
        bool test_mode = false;
    };

    // InjectInput を、Win32 の入力と同じ InputQueue
    // に入れる（FR-SV-03）。テストが、実際のマウスとキーボードを使わずに、 カメラ操作を起こすため。
    class InputInjector
    {
      public:
        InputInjector(InputInjectorOptions options, InputQueue& queue) : options(options), queue(queue)
        {
        }

        // 入れたら true。--test-mode でないときは、何も入れずにログに書いて false。
        bool Apply(const InjectInput& message);

        // InjectInput の 1 件を、キューに入れる形にする。
        [[nodiscard]] static InputEvent ToInputEvent(const InputEventMessage& message);

      private:
        InputInjectorOptions options;
        InputQueue& queue;
    };
}
