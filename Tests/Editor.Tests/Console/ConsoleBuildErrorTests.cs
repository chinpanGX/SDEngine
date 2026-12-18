using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Console;

public class ConsoleBuildErrorTests
{
    private static readonly string s_projectDir = Path.Combine(Path.GetTempPath(), "SDEngineProject");

    private static ScriptBuildResult Failed(params ScriptBuildError[] errors) => new(errors, []);

    private static ScriptBuildResult Succeeded() => new([], []);

    private static List<ConsoleEntryViewModel> BuildErrors(ConsoleViewModel console) =>
        [.. console.VisibleEntries.Where(e => e.IsBuildError)];

    [Fact]   // 1
    public void Failed_build_shows_each_error_with_relative_file_line_and_message()
    {
        var console = new ConsoleViewModel();
        var file = Path.Combine(s_projectDir, "Scripts", "Player.cpp");
        console.ApplyBuildResult(Failed(
            new ScriptBuildError(file, 12, "error C2065: 'speed': undeclared identifier"),
            new ScriptBuildError("", 0, "LINK : fatal error LNK1104")), s_projectDir);

        var rows = BuildErrors(console);
        Assert.Equal(2, rows.Count);
        Assert.All(rows, r => Assert.Equal(LogLevel.Error, r.Level));
        Assert.Equal(Path.Combine("Scripts", "Player.cpp"), rows[0].RelativePath);
        Assert.Equal(12, rows[0].Line);
        Assert.Equal("error C2065: 'speed': undeclared identifier", rows[0].Message);
        Assert.Equal("", rows[1].RelativePath);
        Assert.Equal(0, rows[1].Line);
        Assert.Equal("LINK : fatal error LNK1104", rows[1].Message);
        Assert.Equal(2, console.ErrorCount);
    }

    [Fact]   // 2
    public void Clear_keeps_build_errors_and_removes_other_logs()
    {
        var console = new ConsoleViewModel();
        console.Add(LogFixture.Entry(LogLevel.Info, "a"));
        console.Add(LogFixture.Entry(LogLevel.Error, "b"));
        console.ApplyBuildResult(Failed(new ScriptBuildError("A.cpp", 3, "x")), s_projectDir);

        console.ClearCommand.Execute(null);

        var row = Assert.Single(console.VisibleEntries);
        Assert.True(row.IsBuildError);
        Assert.Equal("x", row.Message);
        Assert.Equal((0, 0, 1), (console.InfoCount, console.WarningCount, console.ErrorCount));
    }

    [Fact]   // 3
    public void Succeeded_build_removes_all_build_errors()
    {
        var console = new ConsoleViewModel();
        console.Add(LogFixture.Entry(LogLevel.Info, "a"));
        console.ApplyBuildResult(Failed(new ScriptBuildError("A.cpp", 3, "x")), s_projectDir);

        console.ApplyBuildResult(Succeeded(), s_projectDir);

        Assert.Empty(BuildErrors(console));
        Assert.Single(console.VisibleEntries);
        Assert.Equal(0, console.ErrorCount);
    }

    [Fact]   // 4
    public void Second_failed_build_replaces_the_first_errors()
    {
        var console = new ConsoleViewModel();
        console.ApplyBuildResult(Failed(
            new ScriptBuildError("A.cpp", 1, "first1"),
            new ScriptBuildError("A.cpp", 2, "first2")), s_projectDir);

        console.ApplyBuildResult(Failed(new ScriptBuildError("B.cpp", 5, "second")), s_projectDir);

        var row = Assert.Single(BuildErrors(console));
        Assert.Equal("second", row.Message);
        Assert.Equal("B.cpp", row.RelativePath);
        Assert.Equal(1, console.ErrorCount);
    }

    [Fact]
    public void Build_errors_are_not_collapsed_and_follow_the_error_filter()
    {
        var console = new ConsoleViewModel { IsCollapsed = true };
        console.ApplyBuildResult(Failed(
            new ScriptBuildError("A.cpp", 1, "same"),
            new ScriptBuildError("A.cpp", 2, "same")), s_projectDir);

        Assert.Equal(2, BuildErrors(console).Count);

        console.ShowError = false;
        Assert.Empty(BuildErrors(console));
    }
}
