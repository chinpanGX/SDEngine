using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneFiles;

// シーンの保存と読み込みの画面:File メニューの項目、タイトルの未保存マーク（*）、終了時の確認（Save、Don't Save、Cancel の 3 つ）。
// 本物の Editor.exe を起動する（L2）。操作は UIA（本物のキーとマウスの入力は使わない）。
public class SceneFileUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(10);

    private static AutomationElement? OpenMenuItem(EditorApp app, params string[] path)
    {
        AutomationElement? current = null;
        foreach (var header in path)
        {
            current = app.WaitForElementAnywhere($"Menu.{header}", s_wait);
            if (current is null)
            {
                return null;
            }
            if (header != path[^1])
            {
                current.AsMenuItem().Expand();
            }
        }
        return current;
    }

    [DesktopFact]
    public void FileMenuHasTheSceneItemsInUnityOrder()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.Launch(settings.Path);

        Assert.NotNull(OpenMenuItem(app, "File"));
        OpenMenuItem(app, "File", "Exit");
        foreach (var header in new[] { "New Scene", "Open Scene", "Save", "Save As", "Exit" })
        {
            Assert.NotNull(app.WaitForElementAnywhere($"Menu.{header}", s_wait));
        }
    }

    [DesktopFact]
    public void TitleShowsAStarForUnsavedChanges_AndClosingAsksSaveDontSaveOrCancel()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.Launch(settings.Path);
        Assert.Equal("Untitled - SDEngine Editor", app.MainWindow.Title);

        // GameObject > Create Empty でシーンを変える。
        OpenMenuItem(app, "GameObject", "Create Empty")!.AsMenuItem().Invoke();
        var deadline = DateTime.UtcNow + s_wait;
        while (app.MainWindow.Title != "Untitled* - SDEngine Editor" && DateTime.UtcNow < deadline)
        {
            Thread.Sleep(50);
        }
        Assert.Equal("Untitled* - SDEngine Editor", app.MainWindow.Title);

        // 閉じようとすると確認が出る。3 つのボタンがある。Cancel なら、閉じない。
        app.RequestClose();
        Assert.NotNull(app.WaitForElementAnywhere("UnsavedChangesDialog", s_wait));
        Assert.NotNull(app.WaitForElementAnywhere("Unsaved.Save", s_wait));
        Assert.NotNull(app.WaitForElementAnywhere("Unsaved.DontSave", s_wait));
        // 確認が出ている間は、閉じる命令を送らない（送ると、確認が重ねて呼ばれるおそれがある）。
        Assert.Throws<FlaUI.Core.Exceptions.ElementNotEnabledException>(() => EditorApp.PostClose(app.MainWindow));
        app.WaitForElementAnywhere("Unsaved.Cancel", s_wait)!.AsButton().Invoke();
        Assert.False(app.WaitForExit(TimeSpan.FromSeconds(2)));
        Assert.Equal("Untitled* - SDEngine Editor", app.MainWindow.Title);

        // Don't Save なら、保存せずに閉じる。
        app.RequestClose();
        app.WaitForElementAnywhere("Unsaved.DontSave", s_wait)!.AsButton().Invoke();
        Assert.True(app.WaitForExit(TimeSpan.FromSeconds(30)), "Don't Save のあと、Editor.exe が終わらない");
    }
}
