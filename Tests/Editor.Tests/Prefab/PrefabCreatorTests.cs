using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Hierarchy のエンティティから Prefab を作る（<c>.prefab</c> と <c>.meta</c>、元のエンティティのインスタンス化、Undo）。</summary>
public sealed class PrefabCreatorTests
{
    [Fact]
    public void CreateFromEntity_WritesPrefabAndLinksInstance_UndoRestores()
    {
        using var ctx = PrefabTestContext.WithEntity("Box");
        var original = ctx.Entity("Box").Id;

        var created = ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");

        Assert.True(ctx.Files.Exists("Assets/Box.prefab") && ctx.Files.Exists("Assets/Box.prefab.meta"));
        Assert.Equal("Assets/Box.prefab", created?.Path);
        Assert.Contains("\nPrefabImporter:", ctx.Files.Read("Assets/Box.prefab.meta"));
        Assert.Equal("Box", PrefabTestContext.NameOf(ctx.ReadPrefab("Assets/Box.prefab").Root));
        var link = ctx.Entity("Box").PrefabLink;
        Assert.NotNull(link);
        Assert.Equal(ctx.Files.Guid("Assets/Box.prefab").ToString(), link.Instance.SourcePrefab);
        Assert.Equal(1, ctx.Undo.UndoCount);

        ctx.Undo.Undo();
        Assert.Null(ctx.Entity("Box").PrefabLink);
        Assert.Equal(original, ctx.Entity("Box").Id);
        // 作ったファイルは、Undo で消さない（Unity と同じ）。
        Assert.True(ctx.Files.Exists("Assets/Box.prefab"));

        ctx.Undo.Redo();
        Assert.Same(link.Instance, ctx.Entity("Box").PrefabLink?.Instance);
    }

    [Fact]
    public void CreateFromEntity_KeepsTheSubtree_ThePlace_AndSurvivesASceneRoundTrip()
    {
        using var ctx = new PrefabTestContext();
        ctx.Add("Parent");
        ctx.Add("Before", "Parent");
        ctx.Add("Box", "Parent");
        ctx.Add("After", "Parent");
        ctx.Add("Lid", "Box");
        ctx.Add("Body", "Box");

        ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets/Prefabs");

        // 無いフォルダは作る。Prefab の根は親を持たず、子の並びは元のまま。
        var prefab = ctx.ReadPrefab("Assets/Prefabs/Box.prefab");
        Assert.Equal(["Box", "Lid", "Body"], prefab.Entities.Select(PrefabTestContext.NameOf));
        Assert.Null(prefab.Root.Parent);

        // 元の場所（同じ親の同じ位置）に、同じインスタンスの 3 つが並ぶ。
        var names = ctx.Scene.Entities().Select(PrefabTestContext.NameOf).ToList();
        Assert.Equal(["Parent", "Before", "Box", "Lid", "Body", "After"], names);
        var instance = ctx.Entity("Box").PrefabLink!.Instance;
        Assert.All(new[] { "Lid", "Body" }, name => Assert.Same(instance, ctx.Entity(name).PrefabLink?.Instance));
        Assert.Null(ctx.Entity("After").PrefabLink);
        Assert.Equal(ctx.Entity("Parent").Id, ctx.Entity("Box").Parent);

        // 書いて読み戻すと、同じ ID、同じ親子のエンティティに展開される（位置の値も元のまま）。
        var reloaded = ctx.Reload();
        Assert.Equal(ctx.Scene.Entities().Select(entity => (entity.Id, entity.Parent)), reloaded.Select(entity => (entity.Id, entity.Parent)));
        Assert.Equal(
            ctx.Entity("Body").FindComponent("Transform")!.Get("localPosition")!.ToJsonString(),
            reloaded.Single(entity => entity.Id == ctx.Entity("Body").Id).FindComponent("Transform")!.Get("localPosition")!.ToJsonString());

        ctx.Undo.Undo();
        Assert.Equal(names, ctx.Scene.Entities().Select(PrefabTestContext.NameOf));
        Assert.All(ctx.Scene.Entities(), entity => Assert.Null(entity.PrefabLink));
    }

    [Fact]
    public void CreateFromEntity_PicksAnotherName_WhenTheFileExists()
    {
        using var ctx = PrefabTestContext.WithEntity("Box");
        ctx.Files.Write("Assets/Box.prefab");

        var created = ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");

        Assert.Equal("Assets/Box 1.prefab", created?.Path);
        Assert.Equal("x", ctx.Files.Read("Assets/Box.prefab"));
    }

    [Fact]
    public void CreateFromEntity_RepointsReferences_AndDropsTheOnesThatLeaveThePrefab()
    {
        using var ctx = new PrefabTestContext();
        const string holder = "TimeOfDay";
        const string field = "sunSource";
        var outside = ctx.Add("Outside");
        var box = ctx.Add("Box");
        ctx.Scene.AddComponent(outside, HolderTo(box));
        ctx.Scene.AddComponent(box, HolderTo(outside));

        ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");

        // 外から中への参照は、インスタンスの新しい ID に付け替わる。中から外への参照は、Prefab に持てないので外れる。
        Assert.Equal(ctx.Entity("Box").Id.ToString(), ctx.Entity("Outside").FindComponent(holder)!.Get(field)!["entity"]!.GetValue<string>());
        Assert.Null(ctx.ReadPrefab("Assets/Box.prefab").Root.FindComponent(holder)!.Get(field));

        ctx.Undo.Undo();
        Assert.Equal(box.ToString(), ctx.Entity("Outside").FindComponent(holder)!.Get(field)!["entity"]!.GetValue<string>());
        Assert.Equal(outside.ToString(), ctx.Entity("Box").FindComponent(holder)!.Get(field)!["entity"]!.GetValue<string>());

        ComponentData HolderTo(EntityId target)
        {
            var data = ComponentData.CreateDefault(PrefabTestContext.Schema, holder);
            data.Set(field, new JsonObject { ["entity"] = target.ToString() });
            return data;
        }
    }

    [Theory]
    [InlineData(PrefabCreateKind.Cancel)]
    [InlineData(PrefabCreateKind.Variant)]
    public void CreateFromEntity_OnAnInstance_AsksAndDoesNothing_WhenNotOriginal(PrefabCreateKind answer)
    {
        using var ctx = PrefabTestContext.WithEntity("Box");
        ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");
        var link = ctx.Entity("Box").PrefabLink;
        ctx.Choice.Answer = answer;

        var created = ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");

        Assert.Null(created);
        Assert.Equal(1, ctx.Choice.Asked);
        Assert.False(ctx.Files.Exists("Assets/Box 1.prefab"));
        Assert.Equal(1, ctx.Undo.UndoCount);
        Assert.Same(link, ctx.Entity("Box").PrefabLink);
        // Variant は、まだ作れないので、断った理由を知らせる。
        Assert.Equal(answer == PrefabCreateKind.Variant ? 1 : 0, ctx.Warnings.Count);
    }

    [Fact]
    public void CreateFromEntity_OnAnInstance_MakesANewOriginal_AndUndoGoesBackToTheOldInstance()
    {
        using var ctx = PrefabTestContext.WithEntity("Box");
        ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");
        var old = ctx.Entity("Box").PrefabLink!;

        ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");

        Assert.Equal(1, ctx.Choice.Asked);
        Assert.Equal(ctx.Files.Guid("Assets/Box 1.prefab").ToString(), ctx.Entity("Box").PrefabLink!.Instance.SourcePrefab);
        ctx.Undo.Undo();
        Assert.Equal(old, ctx.Entity("Box").PrefabLink);
    }

    [Fact]
    public void CreateFromEntity_RefusesAnEntityInsideAnInstance()
    {
        using var ctx = new PrefabTestContext();
        ctx.Add("Box");
        ctx.Add("Lid", "Box");
        ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");

        var created = ctx.Creator.CreateFromEntity(ctx.Entity("Lid"), "Assets");

        Assert.Null(created);
        Assert.False(ctx.Files.Exists("Assets/Lid.prefab"));
        Assert.Single(ctx.Warnings);
        Assert.Equal(0, ctx.Choice.Asked);
    }

    [Fact]
    public void CreateFromEntities_MakesOnePrefabPerTopEntity_InOneUndo()
    {
        using var ctx = new PrefabTestContext();
        var a = ctx.Add("A");
        var child = ctx.Add("Child", "A");
        var b = ctx.Add("B");

        var created = ctx.Creator.CreateFromEntities([b, child, a], "Assets");

        Assert.Equal(["Assets/A.prefab", "Assets/B.prefab"], created.Select(asset => asset.Path));
        Assert.False(ctx.Files.Exists("Assets/Child.prefab"));
        Assert.Equal(1, ctx.Undo.UndoCount);
        ctx.Undo.Undo();
        Assert.All(ctx.Scene.Entities(), entity => Assert.Null(entity.PrefabLink));
        Assert.Equal([a, child, b], ctx.Scene.Entities().Select(entity => entity.Id));
    }
}
