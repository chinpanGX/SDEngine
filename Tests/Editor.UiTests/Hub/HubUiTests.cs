using System.Diagnostics;
using FlaUI.Core.AutomationElements;
using FlaUI.UIA3;
using SDEngine.Editor.Core.Hub;
using SDEngine.Editor.Core.Settings;
using Xunit;

namespace SDEngine.Editor.UiTests.Hub;

/// <summary>本物の Hub.exe でプロジェクトを作り、起動した Editor.exe でシーンが開くまで。</summary>
public sealed class HubUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    [DesktopFact]
    public void NewProject_OpensSampleSceneInTheEditor()
    {
        using var folder = TempFolder.Create();
        var settings = Path.Combine(folder.Path, "settings");
        var projects = Directory.CreateDirectory(Path.Combine(folder.Path, "projects")).FullName;
        using var automation = new UIA3Automation();
        using var hub = StartHub(settings);
        try
        {
            Find(automation, hub, "Hub.New").Patterns.Invoke.Pattern.Invoke();
            Find(automation, hub, "NewProject.Name").Patterns.Value.Pattern.SetValue("My ゲーム");
            Find(automation, hub, "NewProject.Location").Patterns.Value.Pattern.SetValue(projects);
            Find(automation, hub, "NewProject.Create").Patterns.Invoke.Pattern.Invoke();

            var process = Process.GetProcessById(ChildProcesses.WaitForSingle(hub.Id, "Editor.exe", s_wait));
            // 先にハンドルを開いておかないと、終わったあとに終了コードを読めない。
            _ = process.SafeHandle;
            using var editor = EditorApp.Attach(process, EditorApp.ProjectLaunchTimeout);

            Assert.True(
                WaitUntil(() => editor.MainWindow.Title.StartsWith("SampleScene", StringComparison.Ordinal)),
                $"タイトルが {editor.MainWindow.Title}");
            Assert.Equal("MainWindow", editor.MainWindow.AutomationId);
            var hierarchy = editor.WaitForElementAnywhere("HierarchyList", s_wait);
            Assert.NotNull(hierarchy);
            foreach (var name in new[] { "Main Camera", "Directional Light" })
            {
                Assert.True(WaitUntil(() => hierarchy.FindFirstDescendant(cf => cf.ByName(name)) is not null), $"Hierarchy に {name} が無い");
            }
            Assert.False(hub.HasExited);
            var entry = Assert.Single(ProjectList.Load(Path.Combine(settings, "Projects.json")).Entries);
            Assert.Equal(Path.Combine(projects, "My ゲーム"), entry.Path);

            editor.CloseNormally();
            Assert.True(File.Exists(Path.Combine(settings, "Layout.xml")));
            Assert.False(hub.HasExited);
        }
        finally
        {
            // Runtime.exe は Editor.exe の子なので、一緒に終わる。
            foreach (var id in ChildProcesses.Find(hub.Id, "Editor.exe"))
            {
                KillTree(id);
            }
            KillTree(hub.Id);
        }
    }

    private static Process StartHub(string settings)
    {
        var exe = BuildOutput.BinFile("Hub.exe");
        var startInfo = new ProcessStartInfo(exe) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(exe)! };
        foreach (var argument in new[] { EditorSettingsPaths.SettingsDirArgument, settings, EditorLaunchOptions.NoActivateArgument })
        {
            startInfo.ArgumentList.Add(argument);
        }
        return Process.Start(startInfo) ?? throw new InvalidOperationException($"起動できない: {exe}");
    }

    private static AutomationElement Find(UIA3Automation automation, Process hub, string automationId)
    {
        AutomationElement? found = null;
        Assert.True(
            WaitUntil(() =>
            {
                found = automation.GetDesktop().FindAllChildren(cf => cf.ByProcessId(hub.Id))
                    .Select(window => window.FindFirstDescendant(cf => cf.ByAutomationId(automationId)))
                    .FirstOrDefault(element => element is not null);
                return found is not null;
            }),
            $"要素が無い: {automationId}");
        return found!;
    }

    private static bool WaitUntil(Func<bool> condition) => SpinWait.SpinUntil(condition, s_wait);

    private static void KillTree(int id)
    {
        try
        {
            using var process = Process.GetProcessById(id);
            process.Kill(entireProcessTree: true);
            process.WaitForExit(s_wait);
        }
        catch (Exception exception) when (exception is ArgumentException or InvalidOperationException)
        {
            // すでに終わっている。
        }
    }
}
