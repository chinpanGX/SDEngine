using System.IO;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Tests;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>本物の MainWindow で、Inspector の欄に打っている途中に Ctrl+S の操作を実行すると、打った値がファイルに入る。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class SaveCommitsFocusedInputTests
{
    [Theory]
    [InlineData("^Inspector\\.Camera\\.fieldOfView$", "47", "m_FieldOfView: 47")]
    [InlineData("^Inspector_Name$", "Main Cam", "m_Name: \"Main Cam\"")]
    [InlineData("^Inspector\\.Transform\\.\\w+\\.X$", "7.5", "m_LocalPosition: {x: 7.5, y: 1, z: -10}")]
    public void Save_WritesTheTextBeingTyped_AsOneUndoStep(string automationId, string typed, string expectedLine) => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var window = host.Window;
        var save = SaveCommand(host);
        var box = Type(host, automationId, typed);
        var undoBefore = window.UndoStack.UndoCount;

        save.Execute(null);

        Assert.Contains(expectedLine, File.ReadAllText(ScenePath(folder.Path)));
        Assert.Equal(undoBefore + 1, window.UndoStack.UndoCount);
        Assert.False(window.Scene.IsDirty);
        // 続けて打てるように、フォーカスとキャレットは欄に残る。
        Assert.True(box.IsFocused);
        Assert.Equal(typed, box.Text);
        Assert.Equal(typed.Length, box.CaretIndex);

        // 値を変えていなければ、もう一度保存しても Undo は増えない。
        save.Execute(null);
        Assert.Equal(undoBefore + 1, window.UndoStack.UndoCount);
        Assert.False(window.Scene.IsDirty);
    });

    [Fact]
    public void Save_WithTextThatIsNotANumber_KeepsTheOldValue() => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var window = host.Window;
        Type(host, "^Inspector\\.Camera\\.fieldOfView$", "abc");
        var undoBefore = window.UndoStack.UndoCount;

        SaveCommand(host).Execute(null);

        Assert.Contains("m_FieldOfView: 60", File.ReadAllText(ScenePath(folder.Path)));
        Assert.Equal(undoBefore, window.UndoStack.UndoCount);
        Assert.False(window.Scene.IsDirty);
    });

    [Fact]
    public void Commit_OfABoxWithoutABinding_RunsItsLostFocusHandler_AndKeepsTheFocus() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var commits = 0;
        var box = new TextBox();
        box.LostFocus += (_, _) => commits++;
        var window = new Window { Content = box, Left = -32000, Top = -32000, ShowInTaskbar = false, ShowActivated = false };
        window.Show();
        try
        {
            box.Focus();
            box.Text = "2";

            new FocusedTextCommitter().Commit();

            Assert.Equal(1, commits);
            Assert.True(box.IsFocused);
        }
        finally
        {
            window.Close();
        }
    });

    // Enter も、欄の外のクリックもしていない状態にする（フォーカスを入れて、文字だけを替える）。
    private static TextBox Type(MainWindowTestHost host, string automationId, string text)
    {
        var box = host.FindAll<TextBox>(b => Regex.IsMatch(AutomationProperties.GetAutomationId(b), automationId)).FirstOrDefault();
        Assert.True(box is not null, $"AutomationId {automationId} の欄が見つからない");
        box!.Focus();
        Assert.True(box.IsFocused);
        box.Text = text;
        box.CaretIndex = text.Length;
        return box;
    }

    private static ICommand SaveCommand(MainWindowTestHost host)
    {
        // 名前の無いシーンだと、保存先を聞く窓が出て、テストが止まる。
        Assert.False(string.IsNullOrEmpty(host.Window.Scene.FilePath));
        Assert.False(host.Window.Scene.IsDirty);
        return host.Window.InputBindings.OfType<KeyBinding>().Single(b => b.Key == Key.S && b.Modifiers == ModifierKeys.Control).Command;
    }

    private static TempFolder CreateProject()
    {
        var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets", "Scenes"));
        File.Copy(Path.Combine(RepoFile.Root, "Tests", "Scenes", "inspector_basic.scene"), ScenePath(folder.Path));
        return folder;
    }

    private static string ScenePath(string projectRoot)
    {
        return Path.Combine(projectRoot, "Assets", "Scenes", "inspector_basic.scene");
    }

    private static MainWindowTestHost Show(string projectRoot)
    {
        return MainWindowTestHost.Show(
            projectRoot: projectRoot,
            testScene: TestSceneOptions.FromArgs(
                [TestSceneOptions.TestSceneArgument, ScenePath(projectRoot), TestSceneOptions.SelectArgument, "Camera"]));
    }
}
