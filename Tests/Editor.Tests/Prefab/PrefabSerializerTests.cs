using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Tests.SceneFiles;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>.prefab の読み書きと、Project での種類。</summary>
public sealed class PrefabSerializerTests
{
    private static readonly SchemaDocument Schema = SampleScenes.LoadSchema();

    private static EntityId Id(int n) => EntityId.Parse("aa" + new string('b', 28) + n.ToString("x2"));

    private static EntityData Entity(int n, int? parent, string name, params ComponentData[] extra)
    {
        return new EntityData(
            Id(n),
            parent is { } p ? Id(p) : null,
            [SceneFileFixtures.Info(Schema, name), SceneFileFixtures.Transform(Schema, n), .. extra]);
    }

    /// <summary>親 1、子 2。2 つ目の子は、全フィールドを既定値と違う値にした MeshRenderer を持つ。</summary>
    private static EntityData[] ThreeEntities()
    {
        var renderer = SceneFileFixtures.Mutated(Schema, Schema.FindComponent("MeshRenderer")!, Id(1));
        return [Entity(1, null, "Box"), Entity(2, 1, "Lid"), Entity(3, 1, "Body", renderer)];
    }

    // AssertSameData とシーンの書き方に渡すために、同じ中身のシーンを作る。
    private static SceneDocument ToScene(PrefabAsset prefab)
    {
        var scene = new SceneDocument();
        scene.ReplaceAll(prefab.Entities.Select(entity => new EntityData(entity.Id, entity.Parent, entity.Components)));
        return scene;
    }

    [Fact]
    public void RoundTrip_ThreeEntitiesWithHierarchy_IsStable()
    {
        var prefab = new PrefabAsset(ThreeEntities());

        var text = PrefabSerializer.Write(prefab, Schema);
        var read = PrefabSerializer.Read(text, Schema);

        Assert.Equal([Id(1), Id(2), Id(3)], read.Entities.Select(entity => entity.Id));
        Assert.Equal(Id(1), read.Root.Id);
        Assert.Equal([Id(2), Id(3)], read.Root.Children);
        SceneFileFixtures.AssertSameData(ToScene(prefab), ToScene(read));
        Assert.Equal(text, PrefabSerializer.Write(read, Schema));   // もう一度書いても変わらない
    }

    [Fact]
    public void Write_UsesTheSameTextAsAScene()
    {
        var prefab = new PrefabAsset(ThreeEntities());

        Assert.Equal(SceneYaml.Write(ToScene(prefab), Schema), PrefabSerializer.Write(prefab, Schema));
    }

    [Fact]
    public void Asset_DoesNotShareComponentsWithTheSource()
    {
        var source = ThreeEntities();
        var prefab = new PrefabAsset(source);

        source[0].FindComponent("EntityInfo")!.Set("name", "Renamed");

        Assert.Equal("Box", prefab.Root.FindComponent("EntityInfo")!.Get("name")!.GetValue<string>());
    }

    [Fact]
    public void TwoRoots_AreRejected()
    {
        EntityData[] twoRoots = [Entity(1, null, "A"), Entity(2, null, "B")];
        var scene = new SceneDocument();
        scene.ReplaceAll(twoRoots);

        Assert.Throws<ArgumentException>(() => new PrefabAsset([Entity(1, null, "A"), Entity(2, null, "B")]));
        Assert.Throws<ArgumentException>(() => new PrefabAsset([]));
        Assert.Throws<SceneYamlException>(() => PrefabSerializer.Read(SceneYaml.Write(scene, Schema), Schema));
    }

    [Fact]
    public void PrefabExtension_ResolvesToPrefabKind()
    {
        Assert.Equal("Prefab", AssetTypeResolver.Resolve("Assets/Box.prefab"));
        Assert.Contains("Prefab", AssetTypeResolver.KnownTypes);   // 検索の t:Prefab に書ける
    }
}
