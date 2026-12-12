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
