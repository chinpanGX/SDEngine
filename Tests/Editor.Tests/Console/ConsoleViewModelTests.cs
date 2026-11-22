using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Logging;
using Xunit;

namespace SDEngine.Editor.Tests.Console;

public class ConsoleViewModelTests
{
    private static LogEntry Info(string text) => LogFixture.Entry(LogLevel.Info, text);
    private static LogEntry Warning(string text) => LogFixture.Entry(LogLevel.Warning, text);
    private static LogEntry Error(string text) => LogFixture.Entry(LogLevel.Error, text);

    [Fact]   // 1
    public void Entries_are_listed_in_arrival_order_with_counts_per_level()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("Agility SDK loaded: D3D12SDKVersion = 620"));
        console.Add(Warning("Brick_Normal.png: imported as sRGB, expected linear"));
        console.Add(Error("Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'"));

        Assert.Equal(3, console.VisibleEntries.Count);
        Assert.Equal((1, 1, 1), (console.InfoCount, console.WarningCount, console.ErrorCount));
    }

    [Fact]   // 2
    public void Hiding_a_level_removes_its_entries_but_keeps_the_counts()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("a"));
        console.Add(Warning("b"));
        console.Add(Error("c"));
        Assert.True(console.ShowInfo && console.ShowWarning && console.ShowError);   // 初めは 3 つとも ON

        console.ShowInfo = false;      // 3 つは独立した切り替え
        console.ShowWarning = false;

        Assert.Equal(["c"], console.VisibleEntries.Select(entry => entry.FirstLine));
        Assert.Equal((1, 1, 1), (console.InfoCount, console.WarningCount, console.ErrorCount));
    }

    [Fact]   // 2 の続き: 隠している種類のログが後から届いても出ない
    public void Entries_added_while_a_level_is_hidden_stay_hidden_until_shown()
    {
        var console = new ConsoleViewModel();
        console.ShowInfo = false;
        console.Add(Info("a"));
        console.Add(Error("b"));
        Assert.Equal(["b"], console.VisibleEntries.Select(entry => entry.FirstLine));

        console.ShowInfo = true;
        Assert.Equal(["a", "b"], console.VisibleEntries.Select(entry => entry.FirstLine));
    }

    [Fact]   // 3
    public void Collapse_merges_identical_messages_and_shows_the_count()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("other"));
        console.Add(Warning("same"));
        console.Add(Info("same"));      // 種類が違えば別の行
        console.Add(Warning("same"));

        console.IsCollapsed = true;

        Assert.Equal([("other", 1), ("same", 2), ("same", 1)],
                     console.VisibleEntries.Select(entry => (entry.FirstLine, entry.Count)));   // 最初に届いた位置
        Assert.Equal(LogLevel.Warning, console.VisibleEntries[1].Level);
    }

    [Fact]   // 3 の続き: Collapse のまま届いたログも畳まれ、解くと元に戻る
    public void Collapse_keeps_merging_new_entries_and_can_be_turned_off()
    {
        var console = new ConsoleViewModel();
        console.IsCollapsed = true;
        console.Add(Warning("same"));
        console.Add(Warning("same"));
        console.Add(Info("x"));
        Assert.Equal([("same", 2), ("x", 1)], console.VisibleEntries.Select(entry => (entry.FirstLine, entry.Count)));

        console.IsCollapsed = false;
        Assert.Equal(3, console.VisibleEntries.Count);
        Assert.All(console.VisibleEntries, entry => Assert.Equal(1, entry.Count));
    }

    [Fact]   // 4
    public void Clear_empties_the_list_and_the_counts()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("a"));
        console.Add(Warning("b"));
        console.Add(Error("c"));
        console.SelectedEntry = console.VisibleEntries[0];

        console.ClearCommand.Execute(null);

        Assert.Empty(console.VisibleEntries);
        Assert.Equal((0, 0, 0), (console.InfoCount, console.WarningCount, console.ErrorCount));
        Assert.Null(console.SelectedEntry);
        Assert.Equal("", console.DetailText);
    }

    [Fact]   // 5
    public void Selecting_an_entry_shows_its_full_text_in_the_detail()
    {
        var console = new ConsoleViewModel();
        console.Add(Error("Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'\n    float3 c = albedo2 * light;"));
        console.SelectedEntry = console.VisibleEntries.Single();
        Assert.Contains("float3 c = albedo2 * light;", console.DetailText);
        Assert.Equal("Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'", console.SelectedEntry.FirstLine);
    }

    [Fact]   // 時刻は S-06 の 12:01:03 の形
    public void Time_text_uses_hours_minutes_seconds()
    {
        var console = new ConsoleViewModel();
        console.Add(new LogEntry(LogLevel.Info, new DateTimeOffset(2026, 11, 23, 12, 1, 3, TimeSpan.Zero), "General", "a"));
        var expected = new DateTimeOffset(2026, 11, 23, 12, 1, 3, TimeSpan.Zero).ToLocalTime().ToString("HH:mm:ss");
        Assert.Equal(expected, console.VisibleEntries.Single().TimeText);
    }

    [Fact]   // LogStore につなぐと、それまでのログも、あとから届くログも出る
    public void Attach_replays_existing_entries_and_follows_new_ones()
    {
        var store = new LogStore();
        store.Add(Info("old"));
        var console = new ConsoleViewModel();

        console.Attach(store);
        store.Add(Warning("new"));

        Assert.Equal(["old", "new"], console.VisibleEntries.Select(entry => entry.FirstLine));
    }
}
