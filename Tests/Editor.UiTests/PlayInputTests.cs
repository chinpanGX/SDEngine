using FlaUI.Core.AutomationElements;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 再生中の数字キーのクリップの切り替え（L2。UI 自動化）: 再生してから Game View の子ウィンドウにフォーカスを置き、2 を送ると、
// Character の Current Clip が 1 になる。Current Clip は、ランタイムが Console に出す切り替えのログの 1 行で読む。
// 利用者の入力を奪わないため、クリックは子ウィンドウへ WM_LBUTTONDOWN/UP、キーは WM_KEYDOWN/UP を直接送る（実際のマウスとキーボードは使わない）。
public sealed class PlayInputTests
{
    private const string ClipSwitchLog = "Animator: Character clip -> 1";
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(30);

    // デモのシーンの資材に頼らずに確かめるための専用のシーンと、デモのシーンの両方で回す。
    [GpuDesktopTheory]
    [InlineData("Tests/Scenes/test_play_input.scene")]
    [InlineData("Samples/Demo/Assets/Scenes/demo_outdoor.scene")]
    public void PressingTwoInGameViewSwitchesCurrentClipToOne(string scene)
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene(scene, select: "Character");
        NativeWindows.EnsureDpiAware();
        RenderGraphViewerAppExtensions.ShowPanelTab(app, "Console");
        SelectGameTab(app);
        WaitUntil(() => HostStatus(app).StartsWith("attach=1", StringComparison.Ordinal), "Game View の入れ物がつながる");
        WaitUntil(() => FindGameChildWindow(app) != IntPtr.Zero, "Game View の中にランタイムの子ウィンドウが出る");

        app.Play();
        // 再生の最初のフレームで 2 を受けると、Animator がまだクリップ 0 を再生していないので、切り替えとして記録されず、
        // そのあと 2 を送り直してもログは出ない。ランタイムは再生の状態を返したフレームのウィンドウのメッセージを
        // 先に読み終えているので、エディタが再生中になった（一時停止を押せる）のを待ってから送れば、次のフレーム以降で受ける。
        WaitUntil(() => app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Playback.Pause"))?.IsEnabled == true,
            "ランタイムが再生を確かめる");
        // 再生を始めると子ウィンドウが作り直されることがあるので、ログが出るまで、子ウィンドウを探し直してクリックと 2 を送り直す。
        var deadline = DateTime.UtcNow + s_timeout;
        string? line = null;
        while (line is null && DateTime.UtcNow < deadline)
        {
            try
            {
                var child = FindGameChildWindow(app);
                if (child != IntPtr.Zero)
                {
                    NativeWindows.PostLeftClickAtCenter(child);
                    NativeWindows.PostKeyDown(child, '2');
                    NativeWindows.PostKeyUp(child, '2');
                }
            }
            catch (InvalidOperationException)
            {
                // 探したあとに子ウィンドウが壊された（作り直しの途中）。次の回で探し直す。
            }
            Thread.Sleep(500);
            line = RenderGraphViewerAppExtensions.FindLogLine(
                app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Console_List")), ClipSwitchLog);
        }
        if (line is null)
        {
            // 失敗の原因（再生していない、入力が届かない、ログが転送されない）を分けるため、Console の文字を添える。
            var seen = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Console_List"))
                ?.FindAllDescendants(cf => cf.ByControlType(FlaUI.Core.Definitions.ControlType.Text)).Select(text => text.Name).Take(40).ToList();
            Assert.Fail($"{s_timeout.TotalSeconds} 秒以内に、Console に「{ClipSwitchLog}」が出なかった。Console の文字: [{string.Join(" | ", seen ?? ["Console_List が無い"])}]");
        }
        app.CloseNormally();
    }

    internal static void SelectGameTab(EditorApp app)
    {
        var tab = app.MainWindow.FindAllDescendants(cf => cf.ByControlType(FlaUI.Core.Definitions.ControlType.TabItem))
            .FirstOrDefault(item => item.FindFirstDescendant(cf => cf.ByName("Game")) is not null)
            ?? throw new InvalidOperationException("Game のタブが見つからない");
        tab.Patterns.SelectionItem.Pattern.Select();
    }

    private static string HostStatus(EditorApp app)
    {
        return app.FindElementAnywhere("GameView.Host")?.Properties.ItemStatus.ValueOrDefault ?? string.Empty;
    }

    // Scene View の子ウィンドウも同じクラスなので、見えていて、中心が Game View の入れ物の中にあるものを選ぶ。
    // 無ければ 0。
    private static IntPtr FindGameChildWindow(EditorApp app)
    {
        var host = app.FindElementAnywhere("GameView.Host");
        if (host is null)
        {
            return IntPtr.Zero;
        }
        var bounds = host.BoundingRectangle;
        return NativeWindows.FindAllDescendantsInProcess(app.ProcessId, SceneViewElements.ChildWindowClass)
            .FirstOrDefault(handle =>
            {
                if (!NativeWindows.IsVisible(handle))
                {
                    return false;
                }
                var rect = NativeWindows.GetScreenRect(handle);
                var (x, y) = ((rect.Left + rect.Right) / 2, (rect.Top + rect.Bottom) / 2);
                return rect.Width > 0 && bounds.Contains(x, y);
            });
    }

    internal static void WaitUntil(Func<bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_timeout;
        while (DateTime.UtcNow < deadline)
        {
            if (condition())
            {
                return;
            }
            Thread.Sleep(100);
        }
        throw new TimeoutException($"{s_timeout.TotalSeconds} 秒以内に満たされなかった: {what}");
    }
}
