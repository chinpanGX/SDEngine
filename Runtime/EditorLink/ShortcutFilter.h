#pragma once

#include <cstdint>
#include <string_view>

#include "Core/Input.h"

namespace SDEngine::EditorLink
{
    // 入力 1 件の行き先（FR-EDT-07）。
    enum class KeyRole : uint8_t
    {
        // ショートカット。Shortcut として、エディタに返す（カメラには渡さない）。
        Shortcut,
        // カメラのキー（右ドラッグ中の W / A / S / D / Q / E）。エディタには返さない。
        Camera,
        // どちらでもない（マウス、キーの離し、ほかのキー）。
        None,
    };

    // 入力（Win32 の入力と InjectInput は同じ InputQueue
    // に入る）を、「ショートカット」「カメラのキー」「どちらでもない」に分ける （23_SceneView の
    // S-05、D-EDT-17）。右ドラッグ中かどうかを、MouseDown、MouseUp、Reset から覚える。 右ドラッグ中でない Q / W / E /
    // R、F、F2、Delete と、Ctrl+D、Ctrl+Z、Ctrl+Y、Ctrl+S がショートカット。 右ドラッグ中は、W / A / S / D / Q / E
    // がカメラのキー（Q / E は上下の移動）で、Ctrl の付いた 4 つのほかはショートカットにしない。
    // 入力は、定常状態でヒープを確保しない（D-ENG-37）。メインスレッドだけが使う。
    class ShortcutFilter
    {
      public:
        // 取り出した入力を、順に 1 件ずつ渡す（右ドラッグの状態を進めるため、マウスの入力も渡す）。
        KeyRole Classify(const InputEvent& event) noexcept;

        // KeyDown の chord（"Ctrl+Z"、"Q" の形。Shortcut メッセージの chord と同じ）。ショートカットでなければ空。
        // 返す文字列は静的な領域のもので、いつでも使える。
        [[nodiscard]] static std::string_view ChordOf(const InputEvent& event) noexcept;

        [[nodiscard]] bool IsRightDragging() const noexcept
        {
            return this->right_dragging;
        }

      private:
        bool right_dragging = false;
    };
}
