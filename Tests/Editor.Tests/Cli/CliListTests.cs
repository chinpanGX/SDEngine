using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// list（シーンのエンティティと環境の設定の一覧）。
public sealed class CliListTests
{
    private static string ScenesFolder => Path.Combine(RepoFile.Root, "Tests", "Scenes");

    private static CliResult Run(string projectRoot, params string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", projectRoot], output, error);
        return new CliResult(code, output.ToString(), error.ToString());
    }

    // Hierarchy の順: 根から深さ優先、親の次に子。
    private static List<EntityData> HierarchyOrder(SceneDocument scene)
    {
        var order = new List<EntityData>();
        foreach (var root in scene.Roots)
        {
            Visit(root);
        }
        return order;

        void Visit(EntityId id)
        {
            var entity = scene.Find(id)!;
            order.Add(entity);
            foreach (var child in entity.Children)
            {
                Visit(child);
            }
        }
    }

    [Fact]
    public void ListMatchesSceneDocument()
    {
        // Car（子 Body）のインスタンスの根の下に、別の Prefab Wheel のインスタンスがあり、普通の Ground もある。
        using var context = PrefabTestContext.WithNestedInstance("Car", "Wheel", "Body");
        var path = context.Files.Full("Assets/list.scene");
        new SceneSerializer(PrefabTestContext.Schema).Save(context.Scene, path);
        var expected = new SceneDocument();
        new SceneSerializer(PrefabTestContext.Schema).Load(path, expected, context.Files.Database);

        var result = Run(context.Files.Root, "list", path);
        Assert.True(result.ExitCode == 0, result.Error);
        var entities = JsonNode.Parse(result.Output)!["entities"]!.AsArray();

        var order = HierarchyOrder(expected);
        Assert.Equal(4, order.Count);
        Assert.Equal(order.Select(e => e.Id.ToString()), entities.Select(e => e!["id"]!.GetValue<string>()));
        var prefabs = 0;
        for (var i = 0; i < order.Count; ++i)
        {
            var entity = order[i];
            var json = entities[i]!;
            Assert.Equal(new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!).Name, json["name"]!.GetValue<string>());
            Assert.Equal(entity.Parent?.ToString(), json["parent"]?.GetValue<string>());
            Assert.Equal(entity.Children.Select(c => c.ToString()), json["children"]!.AsArray().Select(c => c!.GetValue<string>()));
            if (entity.PrefabLink is { } link)
            {
                ++prefabs;
                var root = entity;
                while (root.Parent is { } parent && expected.Find(parent)!.PrefabLink?.Instance == link.Instance)
                {
                    root = expected.Find(parent)!;
                }
                Assert.Equal(link.Instance.SourcePrefab, json["prefab"]!["source"]!.GetValue<string>());
                Assert.Equal(root.Id.ToString(), json["prefab"]!["instanceRoot"]!.GetValue<string>());
            }
            else
            {
                Assert.Null(json["prefab"]);
            }
            var transform = json["components"]!.AsArray().Single(c => c!["type"]!.GetValue<string>() == TransformView.TypeName)!;
            Assert.True(JsonNode.DeepEquals(entity.FindComponent(TransformView.TypeName)!.Get("localPosition"), transform["values"]!["localPosition"]));
        }
        // Car、Body、Wheel がインスタンスの中、Ground は外。
        Assert.Equal(3, prefabs);
        var wheel = entities.Single(e => e!["name"]!.GetValue<string>() == "Wheel")!;
        Assert.Equal(wheel["id"]!.GetValue<string>(), wheel["prefab"]!["instanceRoot"]!.GetValue<string>());

        // --entity は 1 つだけを返す。
        var one = Run(context.Files.Root, "list", path, "--entity", order[1].Id.ToString());
        Assert.True(one.ExitCode == 0, one.Error);
        Assert.True(JsonNode.DeepEquals(entities[1], JsonNode.Parse(one.Output)!["entity"]));
    }

    [Fact]
    public void ListReturnsEnvironment()
    {
        using var host = new CliTestHost();
        var result = host.Run("list", Path.Combine(ScenesFolder, "lighting_environment.scene"));
        Assert.True(result.ExitCode == 0, result.Error);
        var environment = JsonNode.Parse(result.Output)!["environment"]!;
        // ファイルの m_Sun の fileID と、m_AmbientIntensity、m_ReflectionIntensity。
        Assert.Equal(-6799976246779207407L, environment["sunFileId"]!.GetValue<long>());
        Assert.Equal(1f, environment["ambientIntensity"]!.GetValue<float>());
        Assert.Equal(1f, environment["reflectionIntensity"]!.GetValue<float>());
    }

    [Theory]
    [InlineData("0123456789abcdef0123456789abcdef")]
    [InlineData("not-an-id")]
    public void UnknownEntityReturnsOne(string id)
    {
        using var host = new CliTestHost();
        var result = host.Run("list", Path.Combine(ScenesFolder, "lighting_environment.scene"), "--entity", id);
        Assert.Equal(1, result.ExitCode);
        Assert.Equal("", result.Output);
    }
}
