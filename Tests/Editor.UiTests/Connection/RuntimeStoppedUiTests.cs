using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests.Connection;

// ランタイム停止時の継続（L2。UI 自動化）。本物の Editor.exe が実際の Runtime.exe（--null-render）を起動してつなぎ、
// そのランタイムを強制終了する。ステータスバーが Stopped になり、Scene View のパネルに 停止の表示と再起動ボタンが出る。
// 押すのは UI Automation の Invoke（本物のマウスは使わない）。
public sealed class RuntimeStoppedUiTests
{
    private const string ConnectionStatusId = "Status.Connection";
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [DesktopFact]
    public void KillingTheRuntime_ShowsStoppedStatusAndRestartButton()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithNullRenderRuntime(settings.Path, initDelayMs: 0);
        app.ObserveText(ConnectionStatusId, until: "Runtime: Connected", TimeSpan.FromSeconds(30));
        var runtimeId = ChildProcesses.WaitForSingle(app.ProcessId, "Runtime.exe", s_wait);

        KillProcess(runtimeId);

        app.ObserveText(ConnectionStatusId, until: "Runtime: Stopped", s_wait);
        var text = app.WaitForElementAnywhere("RuntimeStoppedText", s_wait);
        Assert.NotNull(text);
        Assert.Equal("Runtime stopped", text.Name);
        var button = app.WaitForElementAnywhere("RestartRuntimeButton", s_wait);
        Assert.NotNull(button);
        Assert.Equal("Restart Runtime", button.Name);
        // エディタのプロセスは生きている（ウィンドウが応答する）。
        Assert.True(app.MainWindow.IsAvailable);

        // 再起動のボタン（UIA の Invoke）で、Connected に戻る。自動では戻らないので、押すまでは Stopped のまま。
        Thread.Sleep(1500);
        Assert.Equal("Runtime: Stopped", app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(ConnectionStatusId))?.Name);
        button.AsButton().Invoke();
        app.ObserveText(ConnectionStatusId, until: "Runtime: Connected", TimeSpan.FromSeconds(30));
        app.CloseNormally();
    }

    private static void KillProcess(int id)
    {
        using var process = System.Diagnostics.Process.GetProcessById(id);
        process.Kill();
        process.WaitForExit(s_wait);
    }
}
