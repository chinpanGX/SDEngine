using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Windows.Controls;
using System.Windows.Threading;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.PhysicsManager;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Tests;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>本物の MainWindow で、物理の設定のファイルを作る、置く、消すと、ヘッダの Layer の一覧が変わる。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class LayerNamesWiringTests
{
    private static readonly LayerOption[] s_builtin =
        [new(0, "Default"), new(1, "TransparentFX"), new(2, "Ignore Raycast"), new(4, "Water"), new(5, "UI")];

    [Fact]
    public void CreatedAssetNamesAppearInTheHeader() => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var inspector = Inspector(host);
        var cube = host.Window.Selection.Selected[0];
        Assert.Equal(s_builtin, inspector.Header!.LayerChoices);
        var project = Assert.IsType<ProjectViewModel>(host.FindByAutomationId<ListBox>("Project_Items").DataContext);

        // Dispatcher を回すと、ファイル監視の知らせでも一覧が変わり、作成のつなぎの抜けが隠れる。
        project.CreateAsset!.CreateCommand.Execute(AssetKind.PhysicsManager);
        Assert.IsType<PhysicsManagerInspectorViewModel>(inspector.AssetView).LayerNameItems[6].Name = "Player";
        // 未保存のまま窓を閉じると、保存の確認が出る。
        host.Window.DirtyAssets.SaveAll();
        host.Window.Selection.Set([cube], cube);

        Assert.Equal([.. s_builtin, new(6, "Player")], inspector.Header!.LayerChoices);
    });

    [Fact]
    public void ExternalChangesUpdateTheHeader() => StaTest.Run(() =>
    {
        using var folder = CreateProject();
        using var host = Show(folder.Path);
        var inspector = Inspector(host);
        var cube = host.Window.Selection.Selected[0];
        var asset = Path.Combine(folder.Path, "Assets", "Settings", "PhysicsManager.asset");

        File.Copy(Path.Combine(RepoFile.Root, "Tests", "Data", "PhysicsManager", "known.asset"), asset + ".tmp");
        File.Move(asset + ".tmp", asset);
        WaitForCount(inspector, 7);
        Assert.Equal([.. s_builtin, new(8, "Player"), new(9, "Bullet")], inspector.Header!.LayerChoices);

        File.Delete(asset);
        WaitForCount(inspector, 5);
        Assert.Equal(s_builtin, inspector.Header!.LayerChoices);
        Assert.Equal([cube], host.Window.Selection.Selected);
    });

    private static TempFolder CreateProject()
    {
        var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets", "Settings"));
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
                [TestSceneOptions.TestSceneArgument, ScenePath(projectRoot), TestSceneOptions.SelectArgument, "Cube"]));
    }

    private static InspectorViewModel Inspector(MainWindowTestHost host)
    {
        return Assert.IsType<InspectorPanelViewModel>(host.FindByAutomationId<InspectorPanel>("Panel_Inspector").DataContext).Inspector!;
    }

    private static void WaitForCount(InspectorViewModel inspector, int count)
    {
        var elapsed = Stopwatch.StartNew();
        while (inspector.Header!.LayerChoices.Count != count)
        {
            Assert.True(elapsed.Elapsed < TimeSpan.FromSeconds(8), $"一覧が {count} 個にならない（{inspector.Header.LayerChoices.Count} 個）");
            Dispatcher.CurrentDispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
            Thread.Sleep(20);
        }
    }
}
