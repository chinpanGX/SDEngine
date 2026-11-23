using System.Text;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// FR-EDT-09 受け入れ条件 1: 保存 → 読み込みの往復で差分がない（機械判定）
public sealed class SceneSerializerTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-scene-" + System.Guid.NewGuid().ToString("N"));
    private readonly Core.Schema.SchemaDocument _schema = SampleScenes.LoadSchema();

    public SceneSerializerTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        Directory.Delete(_folder, recursive: true);
    }

    [Fact]
    public void SceneWithEveryComponent_SavedAndLoadedBack_HasTheSameDataAndTheSameBytes()
    {
        var scene = SceneFileFixtures.EveryComponent(_schema);
        // 型情報のコンポーネント（EntityInfo と Transform を除く）が、すべてどれかのエンティティに入っている。
        var used = scene.Entities().SelectMany(entity => entity.Components.Select(component => component.TypeName)).ToHashSet();
        Assert.All(_schema.Components, component => Assert.Contains(component.TypeName, used));

        var serializer = new SceneSerializer(_schema);
        var first = Path.Combine(_folder, "first.scene");
        serializer.Save(scene, first);

        var loaded = new SceneDocument();
        var result = serializer.Load(first, loaded);
        var second = Path.Combine(_folder, "second.scene");
        serializer.Save(loaded, second);

        SceneFileFixtures.AssertSameData(scene, loaded);
        Assert.Equal(File.ReadAllBytes(first), File.ReadAllBytes(second));
        Assert.Equal(scene.EntityCount, result.EntityCount);
        Assert.False(result.Migrated);
    }

    [Fact]
    public void Roots_Children_AndSiblingOrder_AreKept()
    {
        var scene = SceneFileFixtures.EveryComponent(_schema);
        var path = Path.Combine(_folder, "order.scene");
        var serializer = new SceneSerializer(_schema);
        serializer.Save(scene, path);

        var loaded = new SceneDocument();
        serializer.Load(path, loaded);

        Assert.Equal(scene.Roots, loaded.Roots);
        Assert.Equal(scene.Entities().Select(entity => entity.Id), loaded.Entities().Select(entity => entity.Id));
        var parent = scene.Roots[1];
        Assert.Equal(3, scene.Find(parent)!.Children.Count);
        Assert.Equal(scene.Find(parent)!.Children, loaded.Find(parent)!.Children);
    }

    [Fact]
    public void AssetAndEntityReferences_AreWrittenWithFileIdGuidAndType_AndReadBack()
    {
        var scene = SceneFileFixtures.EveryComponent(_schema);
        var serializer = new SceneSerializer(_schema);
        var yaml = serializer.Serialize(scene);

        // アセットの参照は {fileID, guid, type}、メッシュなどは type: 3（D-ENG-59 (A)）。
        Assert.Contains("{fileID: 4300000, guid: 0123456789abcdef0123456789abcd01, type: 3}", yaml);
        var loaded = new SceneDocument();
        loaded.ReplaceAll(serializer.Deserialize(yaml, out _));
        var filter = loaded.Entities().Select(entity => entity.FindComponent("MeshFilter")).First(component => component is not null)!;
        Assert.Equal("0123456789abcdef0123456789abcd01", filter.Get("mesh")!["guid"]!.GetValue<string>());
        Assert.Equal(4300000, filter.Get("mesh")!["fileID"]!.GetValue<long>());
    }

    [Fact]
    public void FileIsUtf8WithoutBomAndLf_AndLeavesNoTemporaryFile()
    {
        var path = Path.Combine(_folder, "format.scene");
        new SceneSerializer(_schema).Save(SceneFileFixtures.EveryComponent(_schema), path);

        var bytes = File.ReadAllBytes(path);
        Assert.False(bytes.Length >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF);
        Assert.DoesNotContain((byte)'\r', bytes);
        Assert.StartsWith("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n", Encoding.UTF8.GetString(bytes));
        Assert.Equal([path], Directory.GetFiles(_folder));
    }

    [Fact]
    public void Load_SetsTheFilePath_AndLeavesTheSceneSaved()
    {
        var path = Path.Combine(_folder, "Level.scene");
        var serializer = new SceneSerializer(_schema);
        serializer.Save(SampleScenes.ThreeLevelHierarchy(_schema), path);

        var scene = new SceneDocument();
        serializer.Load(path, scene);

        Assert.Equal(path, scene.FilePath);
        Assert.Equal("Level", scene.DisplayName);
        Assert.False(scene.IsDirty);
    }

    [Fact]
    public void Load_OfABrokenFile_ThrowsAndLeavesTheSceneAsItWas()
    {
        var path = Path.Combine(_folder, "broken.scene");
        File.WriteAllText(path, "%YAML 1.1\n--- !u!1 &1\nGameObject: [\n");
        var scene = SampleScenes.ThreeLevelHierarchy(_schema);
        scene.MarkSaved();

        Assert.ThrowsAny<Exception>(() => new SceneSerializer(_schema).Load(path, scene));

        Assert.Equal(3, scene.EntityCount);
        Assert.False(scene.IsDirty);
        Assert.Null(scene.FilePath);
    }

    [Fact]
    public void Load_OfAMissingFile_ThrowsFileNotFound()
    {
        Assert.Throws<FileNotFoundException>(() => new SceneSerializer(_schema).Load(Path.Combine(_folder, "none.scene"), new SceneDocument()));
    }

    [Fact]
    public void Save_FailureKeepsTheOldFile()
    {
        var path = Path.Combine(_folder, "keep.scene");
        File.WriteAllText(path, "old");
        var scene = SampleScenes.ThreeLevelHierarchy(_schema);
        // 型情報に無く、ファイルから読んだものでもないコンポーネントは書けない。
        scene.AddComponent(scene.Roots[0], new ComponentData("NoSuchType"));

        Assert.Throws<SceneYamlException>(() => new SceneSerializer(_schema).Save(scene, path));

        Assert.Equal("old", File.ReadAllText(path));
    }

    [Fact]
    public void EmptyScene_RoundTrips()
    {
        var serializer = new SceneSerializer(_schema);
        var yaml = serializer.Serialize(new SceneDocument());
        Assert.Empty(serializer.Deserialize(yaml, out var migrated));
        Assert.False(migrated);
    }
}
