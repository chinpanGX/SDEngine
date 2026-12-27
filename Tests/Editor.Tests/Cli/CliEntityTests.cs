using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// エンティティの操作（create、delete、duplicate、reparent、rename）。
// CLI が書いたシーンと、同じ操作を Undo のコマンドで行って保存したシーンを、バイト列で比べる。
public sealed class CliEntityTests
{
    // Root の下に Child、その下に Grandchild がある、今の形のシーン。
    private static string Source => Path.Combine(RepoFile.Root, "Tests", "Scenes", "ecs06_three_levels.scene");

    private const string RootId = "0123456789abcdef0123456789abcdef";
    private const string ChildId = "11111111111111112222222222222222";
    private const string GrandchildId = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";

    public static TheoryData<string> Templates => [.. EntityTemplates.All.Select(template => template.Key)];

    private static EntityId Id(string text) => EntityId.TryParse(text, out var id) ? id : throw new ArgumentException(text);

    // 元のシーンをプロジェクトに写し、CLI に渡すパスを返す。
    private static string CopySource(CliTestHost host)
    {
        var path = host.PathOf("a.scene");
        File.Copy(Source, path);
        return path;
    }

    // 元のシーンを読み、同じ操作をコマンドで行って保存したファイルのパスを返す。
    private static string Expected(CliTestHost host, Func<SceneDocument, IUndoableCommand> command)
    {
        var serializer = new SceneSerializer(PrefabTestContext.Schema);
        var scene = new SceneDocument();
        serializer.Load(Source, scene);
        new UndoStack().Execute(command(scene));
        var path = host.PathOf("expected.scene");
        serializer.Save(scene, path);
        return path;
    }

    private static void AssertSameNormalized(string expectedPath, string actualPath)
    {
        Assert.Equal(CliTestHost.NormalizeIds(File.ReadAllText(expectedPath)), CliTestHost.NormalizeIds(File.ReadAllText(actualPath)));
    }

    private static CreateEntityCommand CreateCommand(SceneDocument scene, string key, EntityId? parent, string? name, Vector3? position)
    {
        var template = EntityTemplates.Get(key);
        var components = template.Build(PrefabTestContext.Schema);
        if (position is { } value && components.FirstOrDefault(c => c.TypeName == TransformView.TypeName) is { } transform)
        {
            new TransformView(transform).LocalPosition = value;
        }
        return new CreateEntityCommand(scene, EntityId.NewId(), parent, name ?? template.Name, components);
    }

    [Theory]
    [MemberData(nameof(Templates))]
    public void CreateMatchesCreateEntityCommand(string template)
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        var result = host.Run("create", path, template);
        Assert.Equal(0, result.ExitCode);
        var id = JsonNode.Parse(result.Output)!["id"]!.GetValue<string>();
        Assert.Contains(id, File.ReadAllText(path), StringComparison.Ordinal);
        AssertSameNormalized(Expected(host, scene => EntityTemplates.Get(template) is { NeedsCanvas: true } ui
            ? EntityCreator.Build(scene, PrefabTestContext.Schema, ui, null).Command
            : CreateCommand(scene, template, null, null, null)), path);
    }

    [Fact]
    public void CreateImageAddsACanvas()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        var result = host.Run("create", path, "Image");
        Assert.Equal(0, result.ExitCode);

        var scene = new SceneDocument();
        new SceneSerializer(PrefabTestContext.Schema).Load(path, scene);
        var image = scene.Find(Id(JsonNode.Parse(result.Output)!["id"]!.GetValue<string>()))!;
        Assert.NotNull(image.FindComponent("Image"));
        Assert.NotNull(scene.Find(image.Parent!.Value)!.FindComponent("Canvas"));
    }

    [Fact]
    public void CreateWithParentNamePosition()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        var result = host.Run("create", path, "Cube", "--parent", ChildId, "--name", "箱", "--position", "[1.5,-2,3]");
        Assert.Equal(0, result.ExitCode);
        AssertSameNormalized(Expected(host, scene => CreateCommand(scene, "Cube", Id(ChildId), "箱", new Vector3(1.5f, -2, 3))), path);
    }

    [Fact]
    public void CreateWithoutTemplateIsCreateEmpty()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        Assert.Equal(0, host.Run("create", path).ExitCode);
        AssertSameNormalized(Expected(host, scene => CreateCommand(scene, "CreateEmpty", null, null, null)), path);
    }

    [Fact]
    public void DeleteMatchesDeleteEntitiesCommand()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        var result = host.Run("delete", path, ChildId);
        Assert.Equal(0, result.ExitCode);
        Assert.Equal("a.scene", JsonNode.Parse(result.Output)!["path"]!.GetValue<string>());
        CliTestHost.AssertSameBytes(Expected(host, scene => DeleteEntitiesCommand.Create(scene, [Id(ChildId)])), path);
    }

    [Fact]
    public void DuplicateMatchesDuplicateEntitiesCommand()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        var result = host.Run("duplicate", path, ChildId);
        Assert.Equal(0, result.ExitCode);
        var ids = JsonNode.Parse(result.Output)!["ids"]!.AsArray();
        Assert.Single(ids);
        Assert.Contains(ids[0]!.GetValue<string>(), File.ReadAllText(path), StringComparison.Ordinal);
        AssertSameNormalized(Expected(host, scene => DuplicateEntitiesCommand.Create(scene, [Id(ChildId)])), path);
    }

    [Fact]
    public void ReparentWithIndexMatchesReparentCommand()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        Assert.Equal(0, host.Run("reparent", path, GrandchildId, "root", "--index", "0").ExitCode);
        CliTestHost.AssertSameBytes(Expected(host, scene => new ReparentCommand(scene, Id(GrandchildId), null, 0)), path);
    }

    [Fact]
    public void ReparentWithoutIndexAppends()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        Assert.Equal(0, host.Run("reparent", path, GrandchildId, RootId).ExitCode);
        CliTestHost.AssertSameBytes(Expected(host, scene => new ReparentCommand(scene, Id(GrandchildId), Id(RootId), int.MaxValue)), path);
    }

    [Fact]
    public void RenameMatchesSetFieldsCommand()
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        Assert.Equal(0, host.Run("rename", path, ChildId, "新しい名前").ExitCode);
        CliTestHost.AssertSameBytes(
            Expected(host, scene => SetFieldsCommand.Create(scene, Id(ChildId), EntityInfoView.TypeName, ("name", JsonValue.Create("新しい名前")))),
            path);
    }

    [Theory]
    [InlineData("reparent", RootId, GrandchildId)]
    [InlineData("reparent", RootId, RootId)]
    [InlineData("reparent", "ffffffffffffffffffffffffffffffff", "root")]
    [InlineData("reparent", ChildId, "ffffffffffffffffffffffffffffffff")]
    [InlineData("delete", "ffffffffffffffffffffffffffffffff")]
    [InlineData("duplicate", "ffffffffffffffffffffffffffffffff")]
    [InlineData("rename", "ffffffffffffffffffffffffffffffff", "x")]
    [InlineData("create", "--parent", "ffffffffffffffffffffffffffffffff")]
    [InlineData("create", "NoSuchTemplate")]
    [InlineData("create", "--position", "[1,2]")]
    public void UnknownIdAndDescendantParentReturnOne(string verb, params string[] rest)
    {
        using var host = new CliTestHost();
        var path = CopySource(host);
        var before = CliTestHost.Hash(path);
        var result = host.Run([verb, path, .. rest]);
        Assert.Equal(1, result.ExitCode);
        Assert.Equal("", result.Output);
        Assert.NotEqual("", result.Error);
        Assert.Equal(before, CliTestHost.Hash(path));
    }
}
