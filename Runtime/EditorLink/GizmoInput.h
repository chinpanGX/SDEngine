#pragma once

#include <vector>

#include "Core/Input.h"

namespace SDEngine::EditorLink
{
    // ギズモの入力の受け取りと、入力の状態（GizmoController の部品。NFR-14）。
    // ほかの部品の状態（Ctrl、ドラッグ中か）は、GizmoController が引数で渡す。
    struct GizmoInput
    {
        // 入力 1 件をためる（左ボタンとマウスの位置を ImGui へ渡すため）。
        void HandleInput(const InputEvent& event);
        // ためた入力を、ImGui の io へ渡す（ImGui のフレームの前）。ctrl_down には、最後の入力の Ctrl
        // の状態を書く。 dragging のときの Esc と Reset は、cancel_requested を立てる。
        void BeforeFrame(bool dragging, bool& ctrl_down);

        std::vector<InputEvent> pending_input;
        // ImGui に左ボタンの押下を渡したか（離すまで、位置と一緒に渡す）。
        bool left_down_fed = false;
        // 押した左ボタンが、ギズモの上だったか（Picking に渡さない）。
        bool press_on_gizmo = false;
        bool cancel_requested = false;
        // 取りやめたあとに、ImGui のボタンを離した扱いにする（ImGuizmo の操作を終えるため）。
        bool force_release = false;
        // 取りやめたドラッグが、ImGuizmo の側で終わるまで、新しいドラッグを始めない。
        bool ignore_using = false;
        // 取りやめたドラッグの ImGuizmo
        // の状態（使用中の印）を、次のフレームで消す（ツールを変えたときに、別の操作が残らない）。
        bool reset_imguizmo = false;
    };
}
