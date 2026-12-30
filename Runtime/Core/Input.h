#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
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
        // ウィンドウがキーボードのフォーカスを得た、失った（Game View の入力が使う）。
        FocusGained,
        FocusLost,
        // 押したままのキーのくり返し。押したキーの集合は変えない。
        KeyRepeat,
        // 確定した文字。text に UTF-8 で入る。
        Text,
        // 変換中の文字の今の値。text が空なら、変換が終わった。
        Composition,
    };

    enum class MouseButton : uint8_t
    {
        Left,
        Right,
        Middle,
    };

    // 入力 1 件が持つ文字（UTF-8）。空のときは、作っても写してもヒープを確保しない。
    // std::string を直接持たせない。MSVC の Debug では、空の std::string も作るたびにヒープを確保する。
    // そのため、文字の無い入力（マウスの移動など）を毎フレーム作るだけで、確保が起きる。
    // std::optional<std::string> にしない。空の文字列を入れたときも「無い」の 1 つにそろえ、読む側が std::string
    // と同じ書き方で読めるようにする。
    class InputText
    {
      public:
        InputText() = default;

        // explicit にしない。文字列をそのまま代入できるようにする。
        template <typename T>
            requires std::convertible_to<const T&, std::string_view>
        InputText(const T& value_)
        {
            const std::string_view view = value_;
            if (!view.empty())
            {
                this->value = std::make_shared<const std::string>(view);
            }
        }

        operator std::string_view() const noexcept
        {
            return this->value ? std::string_view(*this->value) : std::string_view();
        }

        // empty と size は、std::string と同じ名前にする。std::string を読む書き方のまま使えるようにする。
        [[nodiscard]] bool empty() const noexcept
        {
            return !this->value;
        }

        [[nodiscard]] size_t size() const noexcept
        {
            return this->value ? this->value->size() : 0;
        }

        [[nodiscard]] bool operator==(std::string_view other) const noexcept
        {
            return std::string_view(*this) == other;
        }

      private:
        // 入力は、窓のスレッドからメインスレッドへ、並びを移しながら何度も写す。中身は変えないので、共有する。
        std::shared_ptr<const std::string> value;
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
        // Text と Composition の文字（UTF-8）。下の位置は、text のバイトの位置。
        InputText text;
        uint32_t composition_cursor = 0;
        // 変換している文節。begin と end が同じなら、無い。
        uint32_t composition_target_begin = 0;
        uint32_t composition_target_end = 0;
        // 日本語入力から来たものだけに付く。受けたときの TextInputRequest の番号。キーボードの文字は 0。
        uint32_t generation = 0;
    };

    // 文字を入力する部品が、窓に頼むこと。
    struct TextInputRequest
    {
        bool ime_enabled = false;
        // カーソルの左上と高さ。窓のクライアントの px。候補の窓を、ここに重ならないように出す。
        int32_t caret_x = 0;
        int32_t caret_y = 0;
        int32_t caret_height = 0;
        // 増やすと、窓が変換中の文字を捨てる。古い番号の文字は、PlayInputSystem が捨てる。
        uint32_t generation = 1;

        [[nodiscard]] bool operator==(const TextInputRequest&) const = default;
    };

    // ウィンドウのスレッドで積み、メインスレッドがフレームの先頭で取り出す。並びは 2 本を入れ替えて使い回し、
    // 定常状態でヒープを確保しない。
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
