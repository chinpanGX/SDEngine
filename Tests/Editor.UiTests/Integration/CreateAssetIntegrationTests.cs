using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.UiTests.Integration;

// アセットの新規作成（L2-i）:ランタイム（Runtime.exe。--null-render）に接続した状態で、Material と Volume Profile を作り、編集 → 保存 → 読み直しを行う。
// Editor.Tests の CreateAssetViewModelTests と同じ結果になり、そのあいだ接続が保たれる（ファイルはエディタが直接書くので、ランタイムの状態に依らない）。
public sealed class CreateAssetIntegrationTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    [Fact]
    public async Task Create_edit_save_reload_with_the_runtime_connected()
    {
        var root = Path.Combine(Path.GetTempPath(), "sdengine-create-" + System.Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(root, "Assets", "Look"));
        try
        {
            var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
            var logs = new LogStore();
            var database = new AssetDatabase(root, logs);
            database.Refresh();
            var project = new ProjectViewModel(new PhysicalAssetFileSystem(root), ProjectViewModel.DefaultRoot, database, logs);
            project.NavigateCommand.Execute("Assets/Look");
            var selection = new AssetSelectionService();
            var create = new CreateAssetViewModel(new AssetFactory(database, schema), project, selection);
            var materials = new MaterialStore(root);
            var profiles = new VolumeProfileStore(schema, root, null, database);
            var undo = new UndoStack();
            using var inspector = new InspectorViewModel(
                new SceneDocument(), new SelectionService(), undo, schema, profiles: profiles, materials: materials, assetSelection: selection);

            using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render");
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

            // Material: 作る → Smoothness を変える → 保存 → 読み直して一致
            var material = create.Execute(AssetKind.Material)!.Value;
            Assert.Equal(material.Path, selection.Path);
            var lit = Assert.IsType<LitMaterialInspectorViewModel>(inspector.Material);
            lit.Sections[1].Rows.OfType<MaterialSliderRowViewModel>().Single(row => row.Label == "Smoothness").Value = 0.8f;
            materials.Open(material.Path).Save();
            var reloaded = MaterialSerializer.Load(Path.Combine(root, material.Path));
            Assert.Equal(0.8f, reloaded.GetFloat("_Smoothness"));
            Assert.Equal(File.ReadAllText(Path.Combine(root, material.Path)), MaterialSerializer.Write(reloaded));

            // Volume Profile: 作る → オーバーライドを足す → 保存 → 読み直して一致
            var created = create.Execute(AssetKind.VolumeProfile)!.Value;
            var profile = Assert.IsType<VolumeProfileAssetInspectorViewModel>(inspector.AssetInfo);
            undo.Execute(VolumeProfileCommands.AddComponent(profile.Profile, "DummyOverrideA"));
            profile.Save();
            var profileFile = Path.Combine(root, created.Path);
            var loaded = VolumeProfileSerializer.Load(profileFile, schema);
            Assert.Equal(["DummyOverrideA"], loaded.Components.Select(component => component.TypeName));
            Assert.Equal(File.ReadAllText(profileFile), VolumeProfileSerializer.Write(loaded));

            Assert.Equal(ConnectionState.Connected, manager.State);
            Assert.Equal(2, undo.UndoCount);   // 積まれているのは、Smoothness の編集と、オーバーライドの追加だけ（作成は積まない）
        }
        finally
        {
            try
            {
                Directory.Delete(root, recursive: true);
            }
            catch (IOException)
            {
            }
            catch (UnauthorizedAccessException)
            {
            }
        }
    }

    // 本物の Editor.exe は、リポジトリの Assets/ に書くので、作られたファイルは終わりに消す。
    [DesktopFact]
    public void AssetsMenuCreatesAMaterialInTheOpenFolder()
    {
        const string Folder = "Assets/Settings";
        var settingsFolder = Path.Combine(BuildOutput.RepositoryRoot, "Assets", "Settings");
        var before = MaterialFiles();
        var file = AssetNaming.MakeUnique(settingsFolder, "New Material", ".mat") + ".mat";
        string[] expected = [Path.Combine(settingsFolder, file), Path.Combine(settingsFolder, file + ".meta")];
        try
        {
            using var settings = TempFolder.Create();
            using var app = EditorApp.Launch(settings.Path);
            var tree = app.WaitForElementAnywhere("Project_Tree", s_wait);
            Assert.NotNull(tree);
            var folder = tree.FindFirstDescendant(cf => cf.ByControlType(ControlType.TreeItem).And(cf.ByName("Settings")));
            Assert.NotNull(folder);
            folder.Patterns.SelectionItem.Pattern.Select();
            Assert.NotNull(app.WaitForElementAnywhere($"Project_Item:{Folder}/DefaultVolumeProfile.volumeprofile", s_wait));

            RenderGraphViewerAppExtensions.ShowPanelTab(app, "Console");
            Assert.True(SpinWait.SpinUntil(() => !IsOnScreen(app, "Project_Items"), s_wait), "Project が裏に回らない");

            app.WaitForElementAnywhere("Menu.Assets", s_wait)!.AsMenuItem().Expand();
            app.WaitForElementAnywhere("Menu.Create", s_wait)!.AsMenuItem().Expand();
            app.WaitForElementAnywhere("Menu.Material", s_wait)!.AsMenuItem().Invoke();

            Assert.True(SpinWait.SpinUntil(() => expected.All(File.Exists), s_wait), $"{Folder}/{file} と .meta ができない");
            Assert.True(SpinWait.SpinUntil(() => IsOnScreen(app, "Project_Items"), s_wait), "Project が前に出ない");
            Assert.True(
                SpinWait.SpinUntil(
                    () => app.FindElementAnywhere($"Project_Item:{Folder}/{file}")
                        ?.FindFirstDescendant(cf => cf.ByAutomationId("Project_RenameBox")) is { IsOffscreen: false },
                    s_wait),
                "名前の編集が始まらない");
            Assert.Equal(expected.Order(), MaterialFiles().Except(before).Order());
            app.CloseNormally();
        }
        finally
        {
            foreach (var created in MaterialFiles().Except(before))
            {
                File.Delete(created);
            }
        }
    }

    private static bool IsOnScreen(EditorApp app, string automationId)
    {
        return app.FindElementAnywhere(automationId) is { IsOffscreen: false };
    }

    private static HashSet<string> MaterialFiles()
    {
        var assets = Path.Combine(BuildOutput.RepositoryRoot, "Assets");
        return Directory.EnumerateFiles(assets, "*.mat", SearchOption.AllDirectories)
            .Concat(Directory.EnumerateFiles(assets, "*.mat.meta", SearchOption.AllDirectories))
            .ToHashSet();
    }
}
