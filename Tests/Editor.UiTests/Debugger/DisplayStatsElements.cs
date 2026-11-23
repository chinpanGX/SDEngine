using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// Rendering Debugger の値のウィジェット（ReadOnlyValue）を、UI 自動化の ID（<c>DebugValue_&lt;ウィジェット名&gt;</c>）で読む窓口（FR-DBG-02）。
/// </summary>
public sealed class DebuggerValueElements
{
    private readonly AutomationElement _window;

    internal DebuggerValueElements(AutomationElement window)
    {
        _window = window;
    }

    public AutomationElement? FindValue(string widgetName)
    {
        return _window.FindFirstDescendant(cf => cf.ByAutomationId($"DebugValue_{widgetName}"));
    }

    /// <summary>
    /// 値の文字を、短い間隔で <paramref name="duration"/> のあいだ読み続け、前と違う文字になった回数を返す。
    /// UIA の変更イベントは登録のあとの変化しか届かないので、読み取りで観察する（<see cref="EditorApp.ObserveText"/> と同じ）。
    /// </summary>
    public int CountTextChanges(string widgetName, TimeSpan duration)
    {
        var changes = 0;
        string? previous = null;
        var deadline = DateTime.UtcNow + duration;
        while (DateTime.UtcNow < deadline)
        {
            var text = FindValue(widgetName)?.Name;
            if (text is not null)
            {
                if (previous is not null && previous != text)
                {
                    changes++;
                }
                previous = text;
            }
            Thread.Sleep(10);
        }
        return changes;
    }
}

/// <summary>Rendering Debugger のパネルを選ぶ操作と、ツールバーの再生（FR-DBG-02）。</summary>
public static class DisplayStatsAppExtensions
{
    private static readonly TimeSpan WaitTimeout = TimeSpan.FromSeconds(60);

    /// <summary>Rendering Debugger を前に出し、一覧から <paramref name="panelName"/> を選んで、その値を読む窓口を返す。選ぶのは UIA の SelectionItem で行う。</summary>
    public static DebuggerValueElements OpenDebuggerPanel(this EditorApp app, string panelName)
    {
        RenderGraphViewerAppExtensions.ShowPanelTab(app, "Rendering Debugger");
        var deadline = DateTime.UtcNow + WaitTimeout;
        while (DateTime.UtcNow < deadline)
        {
            var item = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("RenderingDebugger_PanelList"))
                ?.FindAllDescendants(cf => cf.ByControlType(ControlType.ListItem))
                .FirstOrDefault(row => row.FindFirstDescendant(cf => cf.ByName(panelName)) is not null);
            if (item?.Patterns.SelectionItem.PatternOrDefault is { } selection)
            {
                selection.Select();
                return new DebuggerValueElements(app.MainWindow);
            }
            Thread.Sleep(100);
        }
        throw new TimeoutException($"{WaitTimeout.TotalSeconds} 秒以内に Rendering Debugger の「{panelName}」が一覧に出なかった");
    }

    /// <summary>ツールバーの再生ボタン（<c>Playback.Play</c>）を、UIA の Invoke で押す。</summary>
    public static void Play(this EditorApp app)
    {
        var button = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Playback.Play"))
            ?? throw new InvalidOperationException("再生ボタン（Playback.Play）が無い");
        button.Patterns.Invoke.Pattern.Invoke();
    }
}
