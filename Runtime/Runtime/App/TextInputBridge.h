#pragma once

#include <span>

#include "Core/Input.h"

struct HWND__;

namespace SDEngine::App
{
    // 最後に頼みを渡した窓と、その頼み。メインループが 1 つ持つ。
    struct TextInputBridge
    {
        HWND__* window = nullptr;
        TextInputRequest request;
    };

    // 文字の入力の頼みを渡す窓。ゲームを見せている窓を選ぶ。無ければ nullptr。
    // 書き出したゲームは最上位の窓、エディタは Game View の子ウィンドウ。
    [[nodiscard]] HWND__* ChooseTextInputWindow(bool is_player, HWND__* player_window,
                                                HWND__* game_view_window) noexcept;

    // 窓か頼みが前と違うときだけ、窓に頼みを投げる。毎フレーム呼ぶ。window が nullptr なら、投げない。
    // overlay_has_keyboard が真の間は、日本語入力を無効にして渡す。オーバーレイへのキーを、日本語入力に取らせないため。
    void UpdateTextInput(TextInputBridge& bridge, HWND__* window, TextInputRequest request, bool overlay_has_keyboard);

    // 届いた Text を、1 件 1 行でログに書く。利用者の入力をログに残さないように、テスト用の起動のときだけ呼ぶ。
    void LogTextEvents(std::span<const InputEvent> events);
} // namespace SDEngine::App
