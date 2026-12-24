using FlaUI.Core.AutomationElements;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.UiTests;

// デモのシーン（Assets/Scenes/demo_outdoor.scene）は Git に入れたファイルが正本。エディタで開いて保存しても中身が変わらないこと、
// シーンが参照する資材が .meta の GUID と subAssets にそろっていること（Inspector で Missing にならない）を確かめる。
public partial class DemoSceneRoundTripTests
{
    private const string DemoScene = "Samples/Demo/Assets/Scenes/demo_outdoor.scene";
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [GeneratedRegex(@"\{fileID: (-?\d+), guid: ([0-9a-f]{32})")]
    private static partial Regex ReferencePattern();

    [DesktopFact]
    public void OpeningAndSavingTheDemoSceneKeepsTheFileByteForByte()
    {
        var original = Path.Combine(BuildOutput.RepositoryRoot, DemoScene);
        // 作業用のコピーで行い、Git のファイルは書き換えない。プロジェクトの根（Assets/ の親）を同じにするため、リポジトリの Build/ の下に置く。
        var folder = Path.Combine(BuildOutput.BuildRoot, "roundtrip", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        try
        {
            var copy = Path.Combine(folder, Path.GetFileName(original));
            File.Copy(original, copy);
            var before = new DateTime(2000, 1, 1, 0, 0, 0, DateTimeKind.Utc);
            File.SetLastWriteTimeUtc(copy, before);

            using (var app = EditorApp.Launch(copy, select: null))
            {
                // 開いただけでも File > Save は書く（保存先は開いたファイル）。
                app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
                app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();

                var deadline = DateTime.UtcNow + s_wait;
                while (File.GetLastWriteTimeUtc(copy) == before && DateTime.UtcNow < deadline)
                {
                    Thread.Sleep(50);
                }
                Assert.NotEqual(before, File.GetLastWriteTimeUtc(copy));
                app.RequestClose();
                Assert.True(app.WaitForExit(s_wait), "保存のあと、Editor.exe が終わらない");
            }

            var expected = File.ReadAllBytes(original);
            var actual = File.ReadAllBytes(copy);
            var firstDifference = Enumerable.Range(0, Math.Min(expected.Length, actual.Length)).FirstOrDefault(i => expected[i] != actual[i], -1);
            Assert.True(expected.AsSpan().SequenceEqual(actual),
                $"保存したシーンが元と違う（元 {expected.Length} バイト、保存 {actual.Length} バイト、最初の違いは {firstDifference} バイト目）: {copy}");
        }
        finally
        {
            try
            {
                Directory.Delete(folder, recursive: true);
            }
            catch (IOException)
            {
                // 消せなくても、Build/ の下なので Git には入らない。
            }
        }
    }

    [Fact]
    public void EveryAssetTheDemoSceneReferencesIsFoundInTheMetaFiles()
    {
        var root = BuildOutput.DemoProject;
        var database = new AssetDatabase(root);
        database.Refresh();
        var catalog = new AssetReferenceCatalog(database, new PhysicalAssetFileSystem(root));

        var text = File.ReadAllText(Path.Combine(BuildOutput.RepositoryRoot, DemoScene));
        var references = ReferencePattern().Matches(text).Select(match => (FileId: long.Parse(match.Groups[1].Value), Guid: match.Groups[2].Value)).Distinct().ToList();
        Assert.NotEmpty(references);
        var missing = references
            .Where(reference => catalog.FindName(new JsonObject { ["guid"] = reference.Guid, ["fileID"] = reference.FileId }) is null)
            .Select(reference => $"{{fileID: {reference.FileId}, guid: {reference.Guid}}}")
            .ToList();
        Assert.True(missing.Count == 0, "見つからない参照（Missing）: " + string.Join(", ", missing));
    }
}
