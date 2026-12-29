using System.Diagnostics;
using System.Security.Cryptography;
using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests;

// リポジトリの外のプロジェクトを --project で開く（L2）。Project パネル、スクリプトのビルド、起動のシーン、
// ランタイムに渡すフォルダが、どれもそのプロジェクトのものになることを、本物の Editor.exe で確かめる。
public sealed class OpenProjectIntegrationTests : IDisposable
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    private readonly TempFolder _settings = TempFolder.Create();
    private readonly TempFolder _projects = TempFolder.Create();
    private readonly string _project;
    private readonly string _marker;

    public OpenProjectIntegrationTests()
    {
        // 空白と日本語の入ったパスでも開けることを、一緒に確かめる。
        _project = Path.Combine(_projects.Path, "My ゲーム");
        _marker = Path.Combine(_project, "Assets", "OnlyHere", "Marker.scene");
        Directory.CreateDirectory(Path.GetDirectoryName(_marker)!);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "inspector_lights.scene"), _marker);
    }

    public void Dispose()
    {
        _settings.Dispose();
        _projects.Dispose();
    }

    [DesktopFact]
    public void ProjectPanelShowsOnlyTheGivenProject()
    {
        var before = RepositoryAssets();
        using (var editor = EditorApp.LaunchProject(_settings.Path, _project, "--no-spawn"))
        {
            var root = WaitFor(editor, "Project_Tree").FindFirstChild(cf => cf.ByControlType(ControlType.TreeItem).And(cf.ByName("Assets")));
            Assert.NotNull(root);
            var folders = root.FindAllChildren(cf => cf.ByControlType(ControlType.TreeItem));
            // Settings は、起動のときに既定の描画の設定と一緒にできる。
            Assert.Equal(["OnlyHere", "Settings"], folders.Select(folder => folder.Name).Order());

            folders.Single(folder => folder.Name == "OnlyHere").Patterns.SelectionItem.Pattern.Select();
            WaitFor(editor, "Project_Item:Assets/OnlyHere/Marker.scene");
            editor.CloseNormally();
        }

        Assert.Equal(before, RepositoryAssets());
        Assert.True(File.Exists(_marker + ".meta"));
        Assert.True(File.Exists(Path.Combine(_project, "Assets", "Settings", "DefaultPipeline.renderpipeline")));
    }

    [DesktopFact]
    public void WithoutTheProjectArgument_TheDemoIsOpen()
    {
        using var editor = EditorApp.LaunchDefaultProject(
            _settings.Path, "--no-spawn", "--scene", "Assets/Scenes/demo_outdoor.scene");

        var root = WaitFor(editor, "Project_Tree").FindFirstChild(cf => cf.ByControlType(ControlType.TreeItem).And(cf.ByName("Assets")));
        Assert.NotNull(root);
        var folders = root.FindAllChildren(cf => cf.ByControlType(ControlType.TreeItem));
        Assert.Equal(
            ["Audio", "Characters", "Environment", "Motions", "Scenes", "Scripts", "Settings", "Tests", "VisualTests"],
            folders.Select(folder => folder.Name).Order(StringComparer.Ordinal));
        folders.Single(folder => folder.Name == "Scenes").Patterns.SelectionItem.Pattern.Select();
        WaitFor(editor, "Project_Item:Assets/Scenes/demo_outdoor.scene");

        // 窓はシーンを開く前に出るので、タイトルが変わるまで待つ。
        Assert.True(
            SpinWait.SpinUntil(() => editor.MainWindow.Title.StartsWith("demo_outdoor", StringComparison.Ordinal), s_wait),
            $"シーンが開いていない: {editor.MainWindow.Title}");
        editor.CloseNormally();
    }

    [DesktopFact]
    public void ScriptInTheProjectAppearsInAddComponent()
    {
        WriteHubProbe();
        using (var editor = EditorApp.LaunchProject(_settings.Path, _project, "--no-spawn"))
        {
            // 起動のときのビルドは、窓が出る前に終わっている。
            var output = Path.Combine(_project, "Library", "ScriptAssemblies");
            Assert.True(File.Exists(Path.Combine(output, "Assembly-Cpp.dll")), "スクリプトの DLL ができていない");
            Assert.Contains("HubProbe", File.ReadAllText(Path.Combine(output, "schema.json")));
            editor.CloseNormally();
        }

        // 型情報はビルドより前に読むので、増えた型は次の起動から出る。
        using (var editor = EditorApp.LaunchProject(
            _settings.Path, _project, "--no-spawn", "--test-scene", _marker, "--select", "Point Light"))
        {
            // ポップアップが開いたままだと、窓への Close が効かない。このポップアップは Esc では閉じないので、項目を選んで閉じる。
            FindInAddComponent(editor, "HubProbe", displayName: "Hub Probe").Patterns.Invoke.Pattern.Invoke();
            editor.CloseNormally();
        }
    }

    [DesktopFact]
    public void SceneArgumentOpensTheScene_AndTheRuntimeGetsTheProject()
    {
        using var editor = EditorApp.LaunchProject(
            _settings.Path, _project, "--scene", "Assets/OnlyHere/Marker.scene", "--runtime-arg", "--null-render");

        // 窓はシーンを開く前に出るので、タイトルが変わるまで待つ。
        Assert.True(
            SpinWait.SpinUntil(() => editor.MainWindow.Title.StartsWith("Marker", StringComparison.Ordinal), s_wait),
            $"シーンが開いていない: {editor.MainWindow.Title}");
        var runtime = ChildProcesses.WaitForSingle(editor.ProcessId, "Runtime.exe", s_wait);
        var commandLine = CommandLineOf(runtime);
        Assert.Contains($"--project-dir \"{_project}\"", commandLine);
        Assert.Contains("--persistent-data-dir", commandLine);
        editor.CloseNormally();
    }

    private void WriteHubProbe()
    {
        var scripts = Directory.CreateDirectory(Path.Combine(_project, "Assets", "Scripts")).FullName;
        File.WriteAllText(Path.Combine(scripts, "HubProbe.h"), """
            #pragma once

            #include <cstdint>

            namespace SDEngine::Scene
            {
                struct HubProbe
                {
                    uint8_t padding = 0;
                };
            }
            """);
        File.WriteAllText(Path.Combine(scripts, "HubProbe.cpp"), """
            #include "HubProbe.h"

            #include "Core/Reflection/Reflect.h"
            #include "Scene/ComponentRegistration.h"

            namespace SDEngine::Scene
            {
                SDENGINE_COMPONENT(HubProbe, "Scripts", ClassId::Script)
            }
            """);
    }

    // 窓が前面でないとポップアップが閉じることがあるので、項目が見つかるまでボタンを押し直す。
    private static AutomationElement FindInAddComponent(EditorApp editor, string typeName, string displayName)
    {
        var button = WaitFor(editor, "Inspector_AddComponent");
        var deadline = DateTime.UtcNow + s_wait;
        while (DateTime.UtcNow < deadline)
        {
            button.Patterns.Invoke.Pattern.Invoke();
            var search = editor.WaitForElementAnywhere("AddComponent_Search", TimeSpan.FromSeconds(2));
            if (search is null)
            {
                continue;
            }
            // 検索は、型の名前ではなく表示名で絞る。
            search.Patterns.Value.Pattern.SetValue(displayName);
            if (editor.WaitForElementAnywhere($"AddComponent_Item_{typeName}", TimeSpan.FromSeconds(2)) is { } item)
            {
                return item;
            }
        }
        throw new TimeoutException($"Add Component の一覧に {typeName} が無い");
    }

    private static AutomationElement WaitFor(EditorApp editor, string automationId)
    {
        var found = editor.WaitForElementAnywhere(automationId, s_wait);
        Assert.True(found is not null, $"要素が無い: {automationId}");
        return found;
    }

    private static List<string> RepositoryAssets()
    {
        var assets = Path.Combine(BuildOutput.DemoProject, "Assets");
        return [.. Directory.EnumerateFiles(assets, "*", SearchOption.AllDirectories)
            .Order(StringComparer.Ordinal)
            .Select(file =>
            {
                using var stream = File.OpenRead(file);
                return $"{Path.GetRelativePath(assets, file)} {Convert.ToHexString(SHA256.HashData(stream))}";
            })];
    }

    private static string CommandLineOf(int processId)
    {
        var startInfo = new ProcessStartInfo("powershell.exe")
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            StandardOutputEncoding = System.Text.Encoding.UTF8,
        };
        startInfo.ArgumentList.Add("-NoProfile");
        startInfo.ArgumentList.Add("-Command");
        startInfo.ArgumentList.Add(
            "[Console]::OutputEncoding = [Text.Encoding]::UTF8; "
            + $"(Get-CimInstance Win32_Process -Filter 'ProcessId={processId}').CommandLine");
        using var process = Process.Start(startInfo)!;
        var output = process.StandardOutput.ReadToEnd();
        process.WaitForExit();
        return output;
    }
}
