#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

namespace SDEngine
{
    enum class InputEventType : uint8_t
    {
        KeyDown,
        KeyUp,
        MouseDown,
        MouseUp,
        MouseMove,
        MouseWheel,
        // 押している状態をすべて捨てる（フォーカスを失ったときなど。押したままのキーやボタンが残らないように）。
        Reset,
        // seconds だけカメラの時間を進める（テスト用。InjectInput だけが作る）。
        Advance,
        // ウィンドウがキーボードのフォーカスを得た、失った（FR-PLAY-01。Game View の入力が使う）。
        FocusGained,
        FocusLost,
    };

    enum class MouseButton : uint8_t
    {
        Left,
        Right,
        Middle,
    };

    // 入力 1 件。座標は、描画先の画素（左上が原点）。key は Windows の仮想キーコード（W は 'W'、Alt は VK_MENU）。
    // wheel は 1 目盛りを 1 とした値（奥へ回すと正。WM_MOUSEWHEEL と同じ向き）。修飾キーは、その入力の時点の状態。
    struct InputEvent
    {
        InputEventType type = InputEventType::Reset;
        MouseButton button = MouseButton::Left;
        int32_t key = 0;
        float x = 0.0f;
        float y = 0.0f;
        float wheel = 0.0f;
        float seconds = 0.0f;
        bool ctrl = false;
        bool shift = false;
        bool alt = false;
    };

    // ウィンドウのスレッドで積み、メインスレッドがフレームの先頭で取り出す。並びは 2 本を入れ替えて使い回し、
    // 定常状態でヒープを確保しない（D-ENG-37）。
    class InputQueue
    {
      public:
        void Push(const InputEvent& event);

        // 積まれている入力を、積まれた順に out へ入れる（out の中身は捨てる）。空にする。
        void DrainInto(std::vector<InputEvent>& out);

        // テスト用に、新しい並びで返す。
        [[nodiscard]] std::vector<InputEvent> Drain();

      private:
        std::mutex mutex;
        std::vector<InputEvent> pending;
    };
}
