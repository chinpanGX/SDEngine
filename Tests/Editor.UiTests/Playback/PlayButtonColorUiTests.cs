using Xunit;

namespace SDEngine.Editor.UiTests.Playback;

// 再生と一時停止のボタンの塗り（L2。UI 自動化）。UI Automation からはブラシを読めないので、塗ったボタンが出す ItemStatus を読む。
// ブラシがテーマの青に解決されることは、Editor.Windows.Tests の PlayTintBrushTests が確かめる。
// ボタンは UIA の Invoke で押す（実際のマウスとキーボードは使わない）。描いた結果は見ないので、ランタイムは描画なしで動かす。
public sealed class PlayButtonColorUiTests
{
    private const string Play = "Playback.Play";
    private const string Pause = "Playback.Pause";
    private const string Highlighted = "Highlighted";

    [DesktopFact]
    public void PlayAndPauseButtonsTurnBlue()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithNullRenderRuntime(settings.Path, initDelayMs: 0);
        app.ObserveText("Status.Connection", until: "Runtime: Connected", TimeSpan.FromSeconds(30));
        Assert.False(IsHighlighted(app, Play));
        Assert.False(IsHighlighted(app, Pause));

        Press(app, Play);
        PlayInputTests.WaitUntil(() => IsHighlighted(app, Play) && !IsHighlighted(app, Pause), "再生中は再生ボタンだけが青い");

        Press(app, Pause);
        PlayInputTests.WaitUntil(() => IsHighlighted(app, Pause) && !IsHighlighted(app, Play), "一時停止中は一時停止ボタンだけが青い");

        // 一時停止中の再生ボタンは再開。再生中にもう一度押すと停止する。
        Press(app, Play);
        PlayInputTests.WaitUntil(() => IsHighlighted(app, Play) && !IsHighlighted(app, Pause), "再開すると再生ボタンだけが青い");
        Press(app, Play);
        PlayInputTests.WaitUntil(() => !IsHighlighted(app, Play) && !IsHighlighted(app, Pause), "停止すると両方が元に戻る");

        app.CloseNormally();
    }

    private static void Press(EditorApp app, string id) =>
        (app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(id)) ?? throw new InvalidOperationException($"ボタン（{id}）が無い"))
            .Patterns.Invoke.Pattern.Invoke();

    private static bool IsHighlighted(EditorApp app, string id) =>
        app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(id))?.Properties.ItemStatus.ValueOrDefault == Highlighted;
}
