using System.IO;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Hierarchy;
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
    public void Save_WithFocusOnlyInABox_DoesNotWriteBackTheRoundedText() => StaTest.Run(() =>
    {
        // 欄は 6 桁に丸めて出す。打っていない欄を確定すると、丸めた値がファイルに入ってしまう。
        using var folder = CreateProject(text => text.Replace("m_FieldOfView: 60", "m_FieldOfView: 123.45678"));
        using var host = Show(folder.Path);
        var window = host.Window;
        var save = SaveCommand(host);
        var box = Find(host, "^Inspector\\.Camera\\.fieldOfView$");
        box.Focus();
        Assert.True(box.IsFocused);
        // 保存は未保存マークを消すので、マークが付いたかは、シーンの変更の知らせで数える。
        var changes = 0;
        window.Scene.Changed += (_, _) => changes++;
        var undoBefore = window.UndoStack.UndoCount;

        save.Execute(null);

        Assert.Contains("m_FieldOfView: 123.45678", File.ReadAllText(ScenePath(folder.Path)));
        Assert.Equal(undoBefore, window.UndoStack.UndoCount);
        Assert.Equal(0, changes);
    });

    [Fact]
    public void Save_DuringAHierarchyRename_WritesTheNewName_AsOneUndoStep() => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var window = host.Window;
        var save = SaveCommand(host);
        var hierarchy = Assert.IsType<HierarchyPanelViewModel>(host.FindByAutomationId<HierarchyPanel>("Panel_Hierarchy").DataContext).Hierarchy!;
        hierarchy.BeginRename(window.Selection.Selected[0]);
        window.UpdateLayout();
        Type(host, "^HierarchyRenameBox$", "Main Cam");
        var undoBefore = window.UndoStack.UndoCount;

        save.Execute(null);

        Assert.Contains("m_Name: \"Main Cam\"", File.ReadAllText(ScenePath(folder.Path)));
        Assert.Equal(undoBefore + 1, window.UndoStack.UndoCount);
        Assert.Null(hierarchy.EditingRow);
        Assert.False(window.Scene.IsDirty);
    });

    [Theory]
    [InlineData("Renamed", "Renamed")]
    // 同じ名前があるときと、使えない名前のときは、Enter と同じく、何も動かさずに編集を終える。
    [InlineData("Other", "Look")]
    [InlineData("a/b", "Look")]
    public void Save_DuringAProjectRename_CommitsItLikeEnter(string typed, string expectedFolder) => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var project = BeginProjectRename(host, typed);

        SaveCommand(host).Execute(null);

        Assert.Null(project.RenamingItem);
        Assert.True(Directory.Exists(Path.Combine(folder.Path, "Assets", expectedFolder)));
        Assert.True(Directory.Exists(Path.Combine(folder.Path, "Assets", "Other")));
    });

    [Fact]
    public void Closing_DuringAProjectRename_CommitsItBeforeTheUnsavedCheck() => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        BeginProjectRename(host, "Renamed");

        host.Window.Close();

        Assert.True(Directory.Exists(Path.Combine(folder.Path, "Assets", "Renamed")));
    });

    [Fact]
    public void Save_WhileTypingInTheLightingPanel_WritesTheTypedValue() => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var window = host.Window;
        var save = SaveCommand(host);
        var menu = Assert.IsType<MainWindowViewModel>(window.DataContext).Menu;
        Flatten(menu.Items).First(item => item.Header == "Lighting" && item.Command is not null).Command!.Execute(null);
        window.UpdateLayout();
        var box = Type(host, "^AmbientBox$", "2", b => b.Name);

        save.Execute(null);

        Assert.Equal(2f, window.Scene.Environment.AmbientIntensity);
        Assert.False(window.Scene.IsDirty);
        Assert.True(box.IsFocused);
    });

    private static IEnumerable<MenuItemViewModel> Flatten(IEnumerable<MenuItemViewModel> items)
    {
        return items.SelectMany(item => Flatten(item.Children).Prepend(item));
    }

    private static ProjectViewModel BeginProjectRename(MainWindowTestHost host, string typed)
    {
        var project = Assert.IsType<ProjectViewModel>(host.FindByAutomationId<ListBox>("Project_Items").DataContext);
        project.BeginRename(project.Items.First(item => item.Name == "Look"));
        host.Window.UpdateLayout();
        Type(host, "^Project_RenameBox$", typed);
        return project;
    }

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
    private static TextBox Type(MainWindowTestHost host, string pattern, string text, Func<TextBox, string>? id = null)
    {
        var box = Find(host, pattern, id);
        box.Focus();
        Assert.True(box.IsFocused);
        box.Text = text;
        box.CaretIndex = text.Length;
        return box;
    }

    // パネルは、浮いた別の窓に開くことがある。そのため、このスレッドの窓を全部探す。名前の欄は行ごとにあるので、見えているものだけを取る。
    private static TextBox Find(MainWindowTestHost host, string pattern, Func<TextBox, string>? id = null)
    {
        id ??= AutomationProperties.GetAutomationId;
        var stack = new Stack<DependencyObject>();
        foreach (PresentationSource source in PresentationSource.CurrentSources)
        {
            if (source.CheckAccess() && source.RootVisual is { } root)
            {
                stack.Push(root);
            }
        }
        while (stack.Count > 0)
        {
            var node = stack.Pop();
            if (node is TextBox { IsVisible: true } box && Regex.IsMatch(id(box), pattern))
            {
                return box;
            }
            for (var i = VisualTreeHelper.GetChildrenCount(node) - 1; i >= 0; i--)
            {
                stack.Push(VisualTreeHelper.GetChild(node, i));
            }
        }
        Assert.Fail($"{pattern} の欄が見つからない（{host.Window.Title}）");
        return null!;
    }

    private static ICommand SaveCommand(MainWindowTestHost host)
    {
        // 名前の無いシーンだと、保存先を聞く窓が出て、テストが止まる。
        Assert.False(string.IsNullOrEmpty(host.Window.Scene.FilePath));
        Assert.False(host.Window.Scene.IsDirty);
        return host.Window.InputBindings.OfType<KeyBinding>().Single(b => b.Key == Key.S && b.Modifiers == ModifierKeys.Control).Command;
    }

    private static TempFolder CreateProject(Func<string, string>? editScene = null)
    {
        var folder = TempFolder.Create();
        foreach (var name in (string[])["Scenes", "Look", "Other"])
        {
            Directory.CreateDirectory(Path.Combine(folder.Path, "Assets", name));
        }
        var scene = File.ReadAllText(Path.Combine(RepoFile.Root, "Tests", "Scenes", "inspector_basic.scene"));
        File.WriteAllText(ScenePath(folder.Path), editScene?.Invoke(scene) ?? scene);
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
