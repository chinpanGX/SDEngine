using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>構造体の並びの中の、エンティティの参照（Sub Emitters の system）を、Prefab に合わせて付け替える。</summary>
public sealed class PrefabStructReferenceTests
{
    private const string TypeName = ParticleSystemEditor.TypeName;

    [Fact]
    public void Placing_PointsAtTheChildOfEachInstance()
    {
        using var ctx = new PrefabTestContext();
        var root = ctx.Add("Box");
        var child = ctx.Add("Spark", "Box");
        var outside = ctx.Add("Outside");
        ctx.Scene.AddComponent(root, SystemTo(child, outside));

        var asset = ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets")!.Value;

        var prefab = ctx.ReadPrefab(asset.Path);
        Assert.Equal(ChildOf(prefab.Entities, prefab.Root.Id), Target(prefab.Root, 0));
        // Prefab の外を指す参照は、Prefab に持てない。
        Assert.Null(Target(prefab.Root, 1));

        var first = ctx.Entity("Box").Id;
        var second = ctx.Place(asset.Guid.ToString(), null);
        foreach (var id in new[] { first, second })
        {
            Assert.Equal(ChildOf(ctx.Scene.Entities(), id), Target(ctx.Scene.Find(id)!, 0));
        }
        Assert.NotEqual(Target(ctx.Scene.Find(first)!, 0), Target(ctx.Scene.Find(second)!, 0));
    }

    [Fact]
    public void ApplyingAndReverting_AnAddedComponent_KeepsTheReferenceInside()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", "Spark");
        var first = ctx.Entity("Box").Id;
        var child = ctx.Entity("Spark").Id;
        var guid = ctx.Instance("Box").SourcePrefab;
        var path = ctx.PathOfGuid(guid)!;
        var second = ctx.Place(guid, null);
        ctx.Undo.Execute(new AddComponentCommand(ctx.Scene, first, PrefabTestContext.Schema, TypeName));
        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, first, TypeName, ("subEmitters", Rows(child))));

        Assert.True(ctx.ApplyRevert.ApplyComponent(first, TypeName));

        var prefab = ctx.ReadPrefab(path);
        Assert.Equal(ChildOf(prefab.Entities, prefab.Root.Id), Target(prefab.Root, 0));
        foreach (var id in new[] { first, second })
        {
            Assert.Equal(ChildOf(ctx.Scene.Entities(), id), Target(ctx.Scene.Find(id)!, 0));
        }

        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, first, TypeName, ("duration", 3f)));
        Assert.True(ctx.ApplyRevert.RevertComponent(first, TypeName));
        Assert.Equal(child.ToString(), Target(ctx.Scene.Find(first)!, 0));
        Assert.Empty(ctx.Warnings);
    }

    private static string ChildOf(IEnumerable<EntityData> entities, EntityId root)
    {
        return entities.Single(entity => entity.Parent == root).Id.ToString();
    }

    private static string? Target(EntityData entity, int row)
    {
        return entity.FindComponent(TypeName)!.Get("subEmitters")![row]!["system"]?["entity"]!.GetValue<string>();
    }

    private static ComponentData SystemTo(params EntityId[] targets)
    {
        var system = ComponentData.CreateDefault(PrefabTestContext.Schema, TypeName);
        system.Set("subEmitters", Rows(targets));
        return system;
    }

    private static JsonArray Rows(params EntityId[] targets)
    {
        var element = PrefabTestContext.Schema.FindComponent(TypeName)!.FindField("subEmitters")!.Element!.DefaultValue!;
        var rows = new JsonArray();
        foreach (var target in targets)
        {
            var row = element.DeepClone();
            row["system"] = new JsonObject { ["entity"] = target.ToString() };
            rows.Add(row);
        }
        return rows;
    }
}
