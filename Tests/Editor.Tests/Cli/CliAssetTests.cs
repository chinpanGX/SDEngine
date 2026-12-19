using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// asset のグループ。作成は AssetFactory で別のフォルダに作ったものとバイト列で比べ、ほかは AssetDatabase の引き当てと比べる。
public sealed class CliAssetTests : IDisposable
{
    private static readonly SchemaDocument s_schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));

    private readonly CliTestHost _host = new();

    public void Dispose()
    {
        _host.Dispose();
    }

    [Theory]
    [InlineData("scene", AssetKind.Scene)]
    [InlineData("volume", AssetKind.VolumeProfile)]
    [InlineData("material", AssetKind.Material)]
    public void CreateMatchesAssetFactory(string kind, AssetKind assetKind)
    {
        var expected = new AssetFactory(new AssetDatabase(_host.Root), s_schema).Create(assetKind, "Assets/Expected");

        var json = RunOk("asset", "create", kind, "Assets/Actual");
        var actualPath = json["path"]!.GetValue<string>();
        Assert.Equal(expected.Path.Replace("Assets/Expected/", "Assets/Actual/"), actualPath);
        Assert.Equal(32, json["guid"]!.GetValue<string>().Length);
        // シーンはエンティティの ID が、.meta は GUID が毎回変わるので、番号に置き換えて比べる。
        foreach (var suffix in new[] { "", ".meta" })
        {
            Assert.Equal(CliTestHost.NormalizeIds(File.ReadAllText(_host.PathOf(expected.Path + suffix))),
                CliTestHost.NormalizeIds(File.ReadAllText(_host.PathOf(actualPath + suffix))));
        }

        // 同じ名前があれば、Project の新規作成と同じ規則で番号を足す。
        var second = RunOk("asset", "create", kind, "Assets/Actual")["path"]!.GetValue<string>();
        var (name, extension) = NewAssetTemplates.NameOf(assetKind);
        Assert.Equal($"Assets/Actual/{name} 1{extension}", second);

        var named = RunOk("asset", "create", kind, "Assets/Actual", "--name", "Mine")["path"]!.GetValue<string>();
        Assert.Equal($"Assets/Actual/Mine{extension}", named);
    }

    [Theory]
    [InlineData("component", AssetKind.ScriptComponent, "Mover", "Mover")]
    [InlineData("system", AssetKind.ScriptSystem, "Mover", "Mover")]
    [InlineData("component", AssetKind.ScriptComponent, "Player Health", "PlayerHealth")]
    [InlineData("system", AssetKind.ScriptSystem, "2D-Mover", "_2DMover")]
    [InlineData("component", AssetKind.ScriptComponent, "体力", "NewComponent")]
    [InlineData("system", AssetKind.ScriptSystem, "", "NewSystem")]
    public void CreateScriptMatchesAssetFactory(string kind, AssetKind assetKind, string name, string typeName)
    {
        new AssetFactory(new AssetDatabase(_host.Root), s_schema).Create(assetKind, "Assets/Expected", name);

        var json = RunOk("asset", "create", kind, "Assets/Actual", "--name", name);

        string[] files = assetKind == AssetKind.ScriptComponent
            ? [$"{typeName}.cpp", $"{typeName}.cpp.meta", $"{typeName}.h", $"{typeName}.h.meta"]
            : [$"{typeName}.cpp", $"{typeName}.cpp.meta"];
        Assert.Equal(files, Directory.GetFiles(_host.PathOf("Assets/Actual")).Select(Path.GetFileName).Order(StringComparer.Ordinal));
        foreach (var file in files)
        {
            Assert.Equal(CliTestHost.NormalizeIds(File.ReadAllText(_host.PathOf("Assets/Expected/" + file))),
                CliTestHost.NormalizeIds(File.ReadAllText(_host.PathOf("Assets/Actual/" + file))));
        }

        var path = $"Assets/Actual/{typeName}" + (assetKind == AssetKind.ScriptComponent ? ".h" : ".cpp");
        Assert.Equal(new[] { "path", "guid" }, json.AsObject().Select(p => p.Key));
        Assert.Equal(path, json["path"]!.GetValue<string>());
        Assert.Equal(GuidOf(path), json["guid"]!.GetValue<string>());
    }

    [Theory]
    [InlineData("component", "Foo.h", "Foo")]
    [InlineData("component", "Foo.cpp", "Foo")]
    [InlineData("system", "Foo.h", "Foo")]
    [InlineData("system", "Foo.cpp", "Foo")]
    [InlineData("component", "foo.h", "Foo")]
    [InlineData("component", "PlayerHealth.h", "Player Health")]
    [InlineData("component", "NewComponent.h", "体力")]
    public void CreateScriptWithTakenNameFailsWithoutChange(string kind, string existing, string name)
    {
        // .meta を置かない。判定が資産の表の読み込みより後ろだと、.meta が増えて落ちる。
        Directory.CreateDirectory(_host.PathOf("Assets/Scripts"));
        File.WriteAllText(_host.PathOf("Assets/Scripts/" + existing), "// user\n");
        var before = Snapshot();

        var result = _host.Run("asset", "create", kind, "Assets/Scripts", "--name", name);

        Assert.Equal(1, result.ExitCode);
        Assert.Equal("", result.Output);
        Assert.Contains(existing, result.Error, StringComparison.OrdinalIgnoreCase);
        Assert.Equal(before, Snapshot());
    }

    [Theory]
    [InlineData("component")]
    [InlineData("system")]
    public void CreateScriptWithoutNameReturnsTwo(string kind)
    {
        Directory.CreateDirectory(_host.PathOf("Assets/Scripts"));
        File.WriteAllText(_host.PathOf("Assets/Scripts/Other.h"), "// user\n");
        var before = Snapshot();

        var result = _host.Run("asset", "create", kind, "Assets/Scripts");

        Assert.Equal(2, result.ExitCode);
        Assert.Equal("", result.Output);
        Assert.Contains("--name", result.Error.Split('\n')[0]);
        Assert.Equal(before, Snapshot());
    }

    [Fact]
    public void RenameAndMoveKeepGuid()
    {
        var created = RunOk("asset", "create", "material", "Assets");
        var path = created["path"]!.GetValue<string>();
        var guid = created["guid"]!.GetValue<string>();

        var renamed = RunOk("asset", "rename", path, "Stone");
        Assert.Equal("Assets/Stone.mat", renamed["path"]!.GetValue<string>());
        Assert.Equal(guid, renamed["guid"]!.GetValue<string>());
        AssertMoved(path, "Assets/Stone.mat", guid);

        Directory.CreateDirectory(_host.PathOf("Assets/Sub"));
        var moved = RunOk("asset", "move", "Assets/Stone.mat", "Assets/Sub");
        Assert.Equal("Assets/Sub/Stone.mat", moved["path"]!.GetValue<string>());
        Assert.Equal(guid, moved["guid"]!.GetValue<string>());
        AssertMoved("Assets/Stone.mat", "Assets/Sub/Stone.mat", guid);
    }

    [Fact]
    public void DuplicateAndDelete()
    {
        var created = RunOk("asset", "create", "volume", "Assets");
        var path = created["path"]!.GetValue<string>();

        var copy = RunOk("asset", "duplicate", path);
        var copyPath = copy["path"]!.GetValue<string>();
        Assert.Equal(path.Replace(".volumeprofile", " 1.volumeprofile"), copyPath);
        CliTestHost.AssertSameBytes(_host.PathOf(path), _host.PathOf(copyPath));
        Assert.NotEqual(created["guid"]!.GetValue<string>(), copy["guid"]!.GetValue<string>());
        Assert.Equal(copy["guid"]!.GetValue<string>(), GuidOf(copyPath));

        RunOk("asset", "delete", copyPath);
        Assert.False(File.Exists(_host.PathOf(copyPath)));
        Assert.False(File.Exists(_host.PathOf(copyPath + ".meta")));
        Assert.True(File.Exists(_host.PathOf(path)));

        Directory.CreateDirectory(_host.PathOf("Assets/Folder"));
        var folder = _host.Run("asset", "delete", "Assets/Folder");
        Assert.Equal(1, folder.ExitCode);
        Assert.True(Directory.Exists(_host.PathOf("Assets/Folder")));
    }

    [Fact]
    public void GuidAndPathRoundTrip()
    {
        var path = RunOk("asset", "create", "scene", "Assets/Scenes")["path"]!.GetValue<string>();
        var database = new AssetDatabase(_host.Root);
        database.Refresh();
        Assert.True(database.TryGetGuid(path, out var expected));

        var guid = RunOk("asset", "guid", path)["guid"]!.GetValue<string>();
        Assert.Equal(expected.ToString(), guid);
        Assert.Equal(path, RunOk("asset", "path", guid)["path"]!.GetValue<string>());
    }

    [Fact]
    public void ListWithKind()
    {
        var scene = RunOk("asset", "create", "scene", "Assets/A");
        var material = RunOk("asset", "create", "material", "Assets/B");

        var all = RunOk("asset", "list")["assets"]!.AsArray();
        Assert.Equal(2, all.Count);
        Assert.Equal(scene["path"]!.GetValue<string>(), all[0]!["path"]!.GetValue<string>());
        Assert.Equal(scene["guid"]!.GetValue<string>(), all[0]!["guid"]!.GetValue<string>());
        Assert.Equal("Scene", all[0]!["kind"]!.GetValue<string>());
        Assert.Equal("Material", all[1]!["kind"]!.GetValue<string>());

        var materials = RunOk("asset", "list", "--kind", "Material")["assets"]!.AsArray();
        Assert.Equal(material["path"]!.GetValue<string>(), Assert.Single(materials)!["path"]!.GetValue<string>());

        var inFolder = RunOk("asset", "list", "Assets/A")["assets"]!.AsArray();
        Assert.Equal(scene["path"]!.GetValue<string>(), Assert.Single(inFolder)!["path"]!.GetValue<string>());
    }

    [Fact]
    public void MissingPathOrNameClashReturnsOne()
    {
        var path = RunOk("asset", "create", "material", "Assets")["path"]!.GetValue<string>();
        RunOk("asset", "create", "material", "Assets", "--name", "Other");
        var hash = CliTestHost.Hash(_host.PathOf(path));

        Assert.Equal(1, _host.Run("asset", "rename", path, "Other").ExitCode);
        Assert.Equal(1, _host.Run("asset", "rename", "Assets/None.mat", "X").ExitCode);
        Assert.Equal(1, _host.Run("asset", "move", "Assets/None.mat", "Assets").ExitCode);
        Assert.Equal(1, _host.Run("asset", "duplicate", "Assets/None.mat").ExitCode);
        Assert.Equal(1, _host.Run("asset", "delete", "Assets/None.mat").ExitCode);
        Assert.Equal(1, _host.Run("asset", "guid", "Assets/None.mat").ExitCode);
        Assert.Equal(1, _host.Run("asset", "path", "0123456789abcdef0123456789abcdef").ExitCode);
        Assert.Equal(1, _host.Run("asset", "create", "texture", "Assets").ExitCode);

        // ぶつかった名前の変更は、元のファイルを変えない。
        Assert.Equal(hash, CliTestHost.Hash(_host.PathOf(path)));
    }

    private JsonNode RunOk(params string[] args)
    {
        var result = _host.Run(args);
        Assert.True(result.ExitCode == 0, result.Error);
        return JsonNode.Parse(result.Output)!;
    }

    // プロジェクトの全ファイルの名前と中身のハッシュ。
    private string[] Snapshot() =>
        [.. Directory.GetFiles(_host.Root, "*", SearchOption.AllDirectories).Order(StringComparer.Ordinal)
            .Select(f => f + " " + CliTestHost.Hash(f))];

    private string GuidOf(string path)
    {
        var database = new AssetDatabase(_host.Root);
        database.Refresh();
        Assert.True(database.TryGetGuid(path, out var guid));
        return guid.ToString();
    }

    private void AssertMoved(string from, string to, string guid)
    {
        Assert.False(File.Exists(_host.PathOf(from)));
        Assert.False(File.Exists(_host.PathOf(from + ".meta")));
        Assert.True(File.Exists(_host.PathOf(to)));
        Assert.True(File.Exists(_host.PathOf(to + ".meta")));
        Assert.Equal(guid, GuidOf(to));
    }
}
