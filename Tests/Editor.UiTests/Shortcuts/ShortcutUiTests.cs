using FlaUI.Core.AutomationElements;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Shortcuts;

// FR-EDT-07 の受け入れ条件 3（L2。UI 自動化）: Scene View の子ウィンドウにフォーカスを置いてキーを送り、ツールと Undo の状態が変わる。
// 利用者の入力を奪わないため、クリックは子ウィンドウへ WM_LBUTTONDOWN/UP（編集の確定のためのクリックだけは WM_RBUTTONDOWN/UP。左クリックだと、中心のギズモのドラッグの終わりが値を書き戻す）、キーは WM_KEYDOWN を直接送る（実際のマウスとキーボードは使わない）。
// Ctrl の判定は、ランタイムのテスト用の入口（SDENGINE_TEST_INPUT_HOOK の「modifiers ctrl」）で、GetKeyState の代わりに差し替える。
// 子ウィンドウから入力が届く道は、子ウィンドウ → InputQueue → ShortcutFilter → Shortcut → ShortcutMap（FR-EDT-07）。
public sealed class ShortcutUiTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";
    private const string PositionX = "Inspector.Transform.localPosition.X";

    private const string TestInputHookVariable = "SDENGINE_TEST_INPUT_HOOK";
    private const uint TestInputCopyDataId = 0x49544453;

    [GpuDesktopFact]
    public void KeysSentToTheSceneViewChildWindowSwitchTheToolAndUndo()
    {
        var previous = Environment.GetEnvironmentVariable(TestInputHookVariable);
        Environment.SetEnvironmentVariable(TestInputHookVariable, "1");
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndScene(Scene, select: "Cube");
            var view = SceneViewElements.Open(app);
            view.WaitForStatus("attach=1;detach=0");
            var child = view.WaitForChildWindow();

            // 子ウィンドウをクリックしてフォーカスを置き、E を送る: ツールバーの Rotate が選ばれる（既定は Move）。
            NativeWindows.PostLeftClickAtCenter(child);
            Assert.True(IsChecked(app, "Move"));
            NativeWindows.PostKeyDown(child, 'E');
            WaitUntil(() => IsChecked(app, "Rotate") && !IsChecked(app, "Move"), "E で Rotate が選ばれる");
            NativeWindows.PostKeyDown(child, 'W');
            WaitUntil(() => IsChecked(app, "Move") && !IsChecked(app, "Rotate"), "W で Move が選ばれる");

            // 編集を 1 つしてから Ctrl+Z を送る: 値が元に戻る（取り消す項目が無くなる）。
            var box = app.Inspector().TextBox(PositionX);
            var original = box.Text;
            box.Focus(); // 本物の入力: 欄を論理フォーカスにするための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            box.Text = "7";
            NativeWindows.PostRightClickAtCenter(child);
            WaitUntil(() => app.Inspector().TextBox(PositionX).Text == "7", "確定した値が欄に残る");
            Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, "modifiers ctrl"), "子ウィンドウがテスト用の入口を受け取らなかった");
            NativeWindows.PostKeyDown(child, 'Z');
            WaitUntil(() => app.Inspector().TextBox(PositionX).Text == original, $"Ctrl+Z で元の値（{original}）に戻る");
            app.CloseNormally();
        }
        finally
        {
            Environment.SetEnvironmentVariable(TestInputHookVariable, previous);
        }
    }

    private static bool IsChecked(EditorApp app, string tool)
    {
        var radio = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}"))!.AsRadioButton();
        return radio.IsChecked;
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
