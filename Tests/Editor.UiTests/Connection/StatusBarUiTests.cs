using Xunit;

namespace SDEngine.Editor.UiTests.Connection;

// ランタイム接続の状態表示（UI 自動化）。本物の Editor.exe が、実際の Runtime.exe（--null-render）を起動してつなぐ。
public sealed class StatusBarUiTests
{
    // ステータスバーの接続状態の要素の自動化 ID。
    private const string ConnectionStatusId = "Status.Connection";

    [DesktopFact]
    public void StatusBar_ShowsConnectingThenConnected()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithNullRenderRuntime(settings.Path);

        var texts = app.ObserveText(ConnectionStatusId, until: "Runtime: Connected", TimeSpan.FromSeconds(10));

        Assert.Equal(["Runtime: Connecting", "Runtime: Connected"], texts.Distinct());
        app.CloseNormally();
    }
}
