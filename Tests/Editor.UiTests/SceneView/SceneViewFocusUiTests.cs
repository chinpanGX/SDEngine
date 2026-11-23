using FlaUI.Core.Input;
using FlaUI.Core.WindowsAPI;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// FR-SV-01 の受け入れ条件 4 の (2) の実際のフォーカス（U-13。L2。UI 自動化）: Inspector の数値欄に入力 → Scene View の子ウィンドウをクリック →
// Ctrl+Z で、入力が確定してから Undo される。子ウィンドウから Ctrl+Z を届ける最小の転送（D-PH-17）も、ここで判定する。
public sealed class SceneViewFocusUiTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";
    private const string PositionX = "Inspector.Transform.localPosition.X";

    [GpuDesktopFact]
    public void ClickingTheSceneViewCommitsTheTypedValueAndCtrlZUndoesIt()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene(Scene, select: "Cube");
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();
        var box = app.Inspector().TextBox(PositionX);
        var original = box.Text;

        // キー入力は、前面の窓に届く。テストの窓の後ろに隠れていないよう、前面に出す。入力中のまま（Enter も Tab も押さない）にする。
        app.MainWindow.SetForeground();
        Thread.Sleep(300);
        // UIA の Focus では WPF のキーボードフォーカスが移らないので、マウスで欄をクリックして、実際に入力する。
        // 結び付けは LostFocus で確定するので、フォーカスが外れるまで、データは元の値のまま。
        box.Click();
        // 欄の文字は ValuePattern で書き換える（クリックで欄にフォーカスがあるあいだに）。キー入力は、この環境で欄に届かなかった。
        box.Text = "7";
        Assert.Equal("7", box.Text);

        ClickCenter(child);
        // クリックで、入力が確定する（Scene View の子ウィンドウが ViewFocus を送り、エディタが WPF のフォーカスを外す）。
        WaitUntil(() => app.Inspector().TextBox(PositionX).Text == "7", "確定した値が欄に残る");

        Keyboard.TypeSimultaneously(VirtualKeyShort.CONTROL, VirtualKeyShort.KEY_Z);

        // Undo は、確定した 7 を元の値に戻す。確定が先に起きていなければ、戻す対象が無く、7 のまま残る。
        WaitUntil(() => app.Inspector().TextBox(PositionX).Text == original, $"Ctrl+Z で元の値（{original}）に戻る。いまの値: {app.Inspector().TextBox(PositionX).Text}");
        Assert.Equal("attach=1;detach=0", view.Status());
        app.CloseNormally();
    }

    private static void ClickCenter(IntPtr window)
    {
        var rect = NativeWindows.GetScreenRect(window);
        Mouse.Click(new System.Drawing.Point(rect.Left + (rect.Width / 2), rect.Top + (rect.Height / 2)));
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
