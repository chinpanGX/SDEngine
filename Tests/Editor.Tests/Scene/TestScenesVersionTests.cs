using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Scene;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// リポジトリのテストシーン（Tests/Scenes/、Tests/Data/ の下のシーン）とデモのシーン（Assets/Scenes/）と、
// デモのスクリプトのテストのシーン（Assets/Tests/Scenes/）、ビジュアルテストのシーン（Assets/VisualTests/）が現行の版である。
// 「古い版の見本」（移行のテストが読む Tests/Data/Scene/Migration/）は、古い版であるのが役目なので、対象にしない。
public sealed partial class TestScenesVersionTests
{
    [GeneratedRegex(@"^--- !u!\d+ &-?\d+\r?\n[^\r\n]+:\r?\n  serializedVersion: \d+\r?$", RegexOptions.Multiline)]
    private static partial Regex DocumentWithVersion();

    [GeneratedRegex(@"^--- !u!", RegexOptions.Multiline)]
    private static partial Regex DocumentStart();

    private static IEnumerable<string> SceneFiles()
    {
        var folders = new[] { "Tests/Scenes", "Tests/Data", "Samples/Demo/Assets/Scenes", "Samples/Demo/Assets/Tests/Scenes", "Samples/Demo/Assets/VisualTests" };
        foreach (var folder in folders)
        {
            var full = Path.Combine(RepoFile.Root, folder);
            if (!Directory.Exists(full))
            {
                continue;
            }
            foreach (var file in Directory.EnumerateFiles(full, "*.scene", SearchOption.AllDirectories))
            {
                var relative = Path.GetRelativePath(RepoFile.Root, file).Replace('\\', '/');
                if (!relative.StartsWith("Tests/Data/Scene/Migration/", StringComparison.Ordinal))
                {
                    yield return relative;
                }
            }
        }
    }

    public static IEnumerable<object[]> Files() => SceneFiles().Select(file => new object[] { file });

    [Fact]
    public void ThereAreSceneFilesToCheck()
    {
        Assert.NotEmpty(SceneFiles());
    }

    [Theory]
    [MemberData(nameof(Files))]
    public void EveryDocumentOfTheSceneFile_IsAtTheCurrentVersionOfItsType(string file)
    {
        var schema = SampleScenes.LoadSchema();
        var yaml = File.ReadAllText(Path.Combine(RepoFile.Root, file));

        // 何も移行せずに通る（現行の版でなければ、SceneMigrator が止まるか、移行したことになる）。
        var migrated = new SceneMigrator().Migrate(yaml, schema, out var changed);

        Assert.False(changed, $"{file}: 現行の版でないドキュメントがある");
        Assert.Same(yaml, migrated);
        // どのドキュメントも serializedVersion を持つ（型情報に無い型のものも）。
        Assert.Equal(DocumentStart().Count(yaml), DocumentWithVersion().Count(yaml));
    }
}
