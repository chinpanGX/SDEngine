using FlaUI.Core.AutomationElements;
using SDEngine.Editor.Core.Connection;
using Xunit;

namespace SDEngine.Editor.UiTests;

// PIX キャプチャボタン（L2）。本物の Editor.exe が本物の Runtime.exe（GPU）を起動してつなぎ、Rendering Debugger の上の行に Capture (PIX) の
// ボタンがあり、有効かどうかが「PIX が入っているか」（ランタイムの PixStatus）と一致することを確かめる。本物のクリックはしない
// （キャプチャそのものは、RunTests.bat の PIX の行が Runtime.exe で確かめる）。GPU や対話のデスクトップが無いときは SKIP。
public sealed class PixCaptureButtonTests
{
    private static readonly TimeSpan WaitTimeout = TimeSpan.FromSeconds(60);

    [GpuDesktopFact]
    public void Capture_pix_button_is_enabled_only_when_pix_is_installed()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);
        RenderGraphViewerAppExtensions.ShowPanelTab(app, "Rendering Debugger");

        var expectEnabled = PixInstallation.IsInstalled();
        var deadline = DateTime.UtcNow + WaitTimeout;
        AutomationElement? button = null;
        var enabled = false;
        while (DateTime.UtcNow < deadline)
        {
            button = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("RenderingDebugger.CapturePix"));
            enabled = button?.IsEnabled ?? false;
            if (button is not null && enabled == expectEnabled)
            {
                break;
            }
            Thread.Sleep(100);
        }

        Assert.NotNull(button);
        Assert.Equal(expectEnabled, enabled);
        app.CloseNormally();
    }
}
