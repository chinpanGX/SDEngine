using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// Render Graph Viewer の要素を、UI 自動化の ID で読む窓口。列の見出し（パス）の ID は <c>RenderGraphPass_&lt;パス名&gt;</c>。
/// 画面の順（UI 自動化の木の順）で返す。画素は見ない。
/// </summary>
public sealed class RenderGraphViewerElements
{
    private const string PassIdPrefix = "RenderGraphPass_";
    private static readonly TimeSpan WaitTimeout = TimeSpan.FromSeconds(30);

    private readonly AutomationElement _viewer;

    internal RenderGraphViewerElements(AutomationElement viewer)
    {
        _viewer = viewer;
    }

    /// <summary>パスの列の見出しの名前（画面の順）。</summary>
    public IReadOnlyList<string> PassNames()
    {
        return _viewer.FindAllDescendants()
            .Where(element => element.AutomationId.StartsWith(PassIdPrefix, StringComparison.Ordinal))
            .Select(element => element.AutomationId[PassIdPrefix.Length..])
            .ToList();
    }

    /// <summary>パスの見出しが <paramref name="count"/> 個になるまで待ってから、名前を返す。</summary>
    public IReadOnlyList<string> WaitForPassNames(int count)
    {
        var deadline = DateTime.UtcNow + WaitTimeout;
        var names = PassNames();
        while (names.Count != count && DateTime.UtcNow < deadline)
        {
            Thread.Sleep(50);
            names = PassNames();
        }
        return names;
    }
}

/// <summary>パネルを出す操作と、ランタイムのログを読む操作（Console パネル経由）。</summary>
public static class RenderGraphViewerAppExtensions
{
    private const string LogPrefix = "Render Graph のスナップショットを送った: パス=";
    private static readonly TimeSpan WaitTimeout = TimeSpan.FromSeconds(60);

    /// <summary>
    /// Rendering Debugger のパネルを出し、一覧から <paramref name="panelName"/> を選んで、その Render Graph Viewer を返す。
    /// 選ぶのは UIA の SelectionItem パターンで行う（合成マウス入力は使わない）。
    /// </summary>
    public static RenderGraphViewerElements OpenRenderingDebugger(this EditorApp app, string panelName)
    {
        ShowPanelTab(app, "Rendering Debugger");
        var deadline = DateTime.UtcNow + WaitTimeout;
        while (DateTime.UtcNow < deadline)
        {
            // 一覧の行の名前は ViewModel の型名になるので、行の中の文字（パネル名）で探す。
            var item = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("RenderingDebugger_PanelList"))
                ?.FindAllDescendants(cf => cf.ByControlType(ControlType.ListItem))
                .FirstOrDefault(row => row.FindFirstDescendant(cf => cf.ByName(panelName)) is not null);
            if (item?.Patterns.SelectionItem.PatternOrDefault is { } selection)
            {
                selection.Select();
                var viewer = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("RenderGraphViewer"));
                if (viewer is not null)
                {
                    return new RenderGraphViewerElements(viewer);
                }
            }
            Thread.Sleep(100);
        }
        var listed = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("RenderingDebugger_PanelList"))
            ?.FindAllDescendants().Select(element => $"{element.ControlType}:{element.Name}").Take(20).ToList();
        throw new TimeoutException(
            $"{WaitTimeout.TotalSeconds} 秒以内に Rendering Debugger の「{panelName}」が出なかった。一覧: [{string.Join(" | ", listed ?? ["RenderingDebugger_PanelList が無い"])}]");
    }

    /// <summary>
    /// ランタイムがグラフの情報を送ったときに書くログの 1 行（<c>Render Graph のスナップショットを送った: パス=…</c>）を、
    /// Console パネルから読み、パス名の並びを返す。最後に出た行を使う。
    /// </summary>
    public static IReadOnlyList<string> ReadLoggedRenderGraphPassNames(this EditorApp app)
    {
        ShowPanelTab(app, "Console");
        var deadline = DateTime.UtcNow + WaitTimeout;
        while (DateTime.UtcNow < deadline)
        {
            var line = FindLogLine(app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Console_List")), LogPrefix);
            if (line is not null)
            {
                var start = line.IndexOf(LogPrefix, StringComparison.Ordinal) + LogPrefix.Length;
                return line[start..].Trim().Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
            }
            Thread.Sleep(100);
        }
        var seen = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Console_List"))
            ?.FindAllDescendants(cf => cf.ByControlType(ControlType.Text)).Select(text => text.Name).Take(40).ToList();
        throw new TimeoutException(
            $"{WaitTimeout.TotalSeconds} 秒以内に、ランタイムのグラフの情報のログが Console に出なかった。Console の文字: [{string.Join(" | ", seen ?? ["Console_List が無い"])}]");
    }

    // 一覧は仮想化されていて、画面に見えている行しか UIA に出ないので、上から下へスクロールしながら探す。見つけた最後の行を返す。
    internal static string? FindLogLine(AutomationElement? list, string text)
    {
        if (list is null)
        {
            return null;
        }
        string? found = null;
        var scroll = list.Patterns.Scroll.PatternOrDefault;
        var visible = scroll is not null && scroll.VerticallyScrollable.ValueOrDefault ? scroll.VerticalViewSize.ValueOrDefault : 100;
        var step = Math.Max(visible / 2, 5);
        for (var percent = 0.0; ; percent += step)
        {
            var position = Math.Min(percent, 100);
            if (scroll is not null && scroll.VerticallyScrollable.ValueOrDefault)
            {
                scroll.SetScrollPercent(FlaUI.Core.Patterns.ScrollPatternConstants.NoScroll, position);
            }
            found = list.FindAllDescendants(cf => cf.ByControlType(ControlType.ListItem))
                .SelectMany(item => new[] { item.Name }.Concat(item.FindAllDescendants().Select(child => child.Name)))
                .LastOrDefault(name => name is not null && name.Contains(text, StringComparison.Ordinal))
                ?? found;
            if (position >= 100 || scroll is null || !scroll.VerticallyScrollable.ValueOrDefault)
            {
                return found;
            }
        }
    }

    // 同じ段にタブで重なっていることがあるので、見出しを選んで前に出す。見出しの文字（TextBlock）の親が TabItem で、UIA の SelectionItem で選ぶ
    // （合成マウス入力は使わない）。すでに前に出ている（見出しが無い）ときは何もしない。
    internal static void ShowPanelTab(EditorApp app, string title)
    {
        var header = app.MainWindow.FindFirstDescendant(cf => cf.ByControlType(ControlType.Text).And(cf.ByName(title)));
        for (var element = header; element is not null; element = element.Parent)
        {
            if (element.ControlType == ControlType.TabItem)
            {
                element.Patterns.SelectionItem.PatternOrDefault?.Select();
                return;
            }
        }
    }
}
