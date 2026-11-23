using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// FR-SV-01 の受け入れ条件 4 の (2) の実際のフォーカス（U-13。L2。UI 自動化）: Inspector の数値欄に入力 → Scene View の子ウィンドウをクリック →
// Ctrl+Z で、入力が確定してから Undo される。子ウィンドウの Ctrl+Z は、InputQueue から ViewCameraService の ShortcutFilter を通って Shortcut として届く（FR-EDT-07）。ViewFocus が先に出る順は、ViewHostTests が確かめる。
// 利用者の入力を奪わないため、クリックは子ウィンドウへ WM_RBUTTONDOWN/UP を直接送り（左クリックは、選択の置き換えとギズモのドラッグを始めるので使わない。ギズモのドラッグの終わりが、確定した値を書き戻す）、Ctrl+Z は WM_KEYDOWN を直接送る。Ctrl の判定は、
// ランタイムのテスト用の入口（SDENGINE_TEST_INPUT_HOOK の「modifiers ctrl」）で、GetKeyState の代わりに差し替える。
public sealed class SceneViewFocusUiTests
{
    // 子ウィンドウの中心をクリックして選択を置き換えても Inspector が残るよう、メッシュを持つ Cube A（原点。既定のカメラの中心に写る。FR-SV-04）を選ぶ。
    private const string Scene = "Tests/Scenes/picking_basic.scene";
    private const string PositionX = "Inspector.Transform.localPosition.X";

    private const string TestInputHookVariable = "SDENGINE_TEST_INPUT_HOOK";
    private const uint TestInputCopyDataId = 0x49544453;

    [GpuDesktopFact]
    public void ClickingTheSceneViewCommitsTheTypedValueAndCtrlZUndoesIt()
    {
        var previous = Environment.GetEnvironmentVariable(TestInputHookVariable);
        Environment.SetEnvironmentVariable(TestInputHookVariable, "1");
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndScene(Scene, select: "Cube A");
            var view = SceneViewElements.Open(app);
            view.WaitForStatus("attach=1;detach=0");
            var child = view.WaitForChildWindow();
            var box = app.Inspector().TextBox(PositionX);
            var original = box.Text;

            // 結び付けは LostFocus で確定するので、フォーカスが外れるまで、データは元の値のまま。欄を論理フォーカスにして、ValuePattern で書き換える。
            box.Focus(); // 本物の入力: 欄を論理フォーカスにするための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            box.Text = "7";
            Assert.Equal("7", box.Text);

            // 子ウィンドウのクリック（右ボタン。WM_RBUTTONDOWN/UP）で、入力が確定する（子ウィンドウが ViewFocus を送り、エディタが WPF のフォーカスを外す）。
            NativeWindows.PostRightClickAtCenter(child);
            WaitUntil(() => app.Inspector().TextBox(PositionX).Text == "7", "確定した値が欄に残る");

            // Ctrl+Z: Ctrl の状態をテスト用の入口で差し替え、WM_KEYDOWN の Z を送る（実際のキーボードは使わない）。
            Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, "modifiers ctrl"), "子ウィンドウがテスト用の入口を受け取らなかった");
            NativeWindows.PostKeyDown(child, 'Z');

            // Undo は、確定した 7 を元の値に戻す。確定が先に起きていなければ、戻す対象が無く、7 のまま残る。
            WaitUntil(() => app.Inspector().TextBox(PositionX).Text == original, $"Ctrl+Z で元の値（{original}）に戻る。いまの値: {app.Inspector().TextBox(PositionX).Text}");
            Assert.Equal("attach=1;detach=0", view.Status());
            app.CloseNormally();
        }
        finally
        {
            Environment.SetEnvironmentVariable(TestInputHookVariable, previous);
        }
    }

    private static void WaitUntil(Func<bool> condition, string description)
    {
        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(10);
        while (DateTime.UtcNow < deadline)
        {
            if (condition())
            {
                return;
            }
            Thread.Sleep(100);
        }
        throw new TimeoutException($"10 秒以内に満たされなかった: {description}");
    }
}
