using System.Globalization;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Prefab の中に、ほかの Prefab のインスタンスを置く（入れ子）。</summary>
public sealed class NestedPrefabTests
{
    private const string Transform = "Transform";

    [Fact]
    public void EditingTheInnerPrefab_ChangesTheInstanceOfTheOuterPrefab()
    {
        using var ctx = PrefabTestContext.WithNestedPrefab("Shelf", "Box");
        var (shelfPath, boxPath) = Paths(ctx);
        Assert.Contains("PrefabInstance:", ctx.Files.Read(shelfPath), StringComparison.Ordinal);
        Assert.NotEqual(7.0, ScaleX(ctx.Entity("Box")));

        Assert.True(ctx.Stage.Open(boxPath));
        ctx.Edit("Box", Transform, "localScale.0", 7f);
        Assert.True(ctx.Stage.Close());

        // シーンにあるのは、外の Prefab のインスタンスだけ。中の Prefab の値が、そこまで届く。
        Assert.Equal(7.0, ScaleX(ctx.Entity("Box")));
        Assert.Equal(7.0, ScaleX(Named(ctx.ReadPrefab(shelfPath).Entities, "Box")));
        Assert.Equal(7.0, ScaleX(Named(ctx.Reload(), "Box")));
    }

    [Fact]
    public async Task PlacingAPrefabThatContainsTheOpenOne_IsRefused_AndTheFilesStayTheSame()
    {
        using var ctx = PrefabTestContext.WithNestedPrefab("Shelf", "Box");
        var (shelfPath, boxPath) = Paths(ctx);
        var before = (ctx.Files.Read(shelfPath), ctx.Files.Read(boxPath));
        var handler = DropHandler(ctx);

        // 中の Prefab（Box）を開いて、それを含む Shelf と、Box 自身を落とす。
        Assert.True(ctx.Stage.Open(boxPath));
        var root = ctx.Entity("Box").Id;
        foreach (var path in new[] { shelfPath, boxPath })
        {
            ctx.Warnings.Clear();
            Assert.False(handler.CanDrop(Drag(ctx, path), root));
            Assert.Null(await handler.DropAsync(Drag(ctx, path), root));
            Assert.Contains(ctx.Warnings, warning => warning.Contains("循環", StringComparison.Ordinal));
        }
        Assert.Single(ctx.Scene.Entities());
        Assert.True(ctx.Stage.Close());

        // 逆の向き（外の Prefab の中に、中の Prefab を足す）は、輪にならない。
        Assert.True(ctx.Stage.Open(shelfPath));
        Assert.True(handler.CanDrop(Drag(ctx, boxPath), ctx.Entity("Shelf").Id));
        Assert.True(ctx.Stage.Close());

        Assert.Equal(before, (ctx.Files.Read(shelfPath), ctx.Files.Read(boxPath)));
    }

    [Fact]
    public void PlacingInAWithoutSaving_ThenPlacingAInB_IsRefused_AndBStaysTheSame()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var aGuid = ctx.Instance("Box").SourcePrefab;
        var aPath = ctx.PathOfGuid(aGuid)!;
        ctx.Add("Crate");
        var b = ctx.Creator.CreateFromEntity(ctx.Entity("Crate"), "Assets")!.Value;
        ctx.Scene.DestroyEntity(ctx.Entity("Crate").Id);
        var prefabs = new PrefabInstantiator(
            ctx.Scene, ctx.Selection, ctx.Undo, ctx.Files.Database, PrefabTestContext.Schema, ctx.Warnings.Add);

        // A に B を置き、保存の操作をせずに閉じる。
        Assert.True(ctx.Stage.Open(aPath));
        Assert.NotNull(prefabs.Place(b.Guid.ToString(), ctx.Entity("Box").Id, null));
        Assert.True(ctx.Stage.Close());

        Assert.True(ctx.Stage.Open(b.Path));
        var before = ctx.Files.Read(b.Path);
        Assert.False(prefabs.CanPlace(aGuid));
        Assert.Null(prefabs.Place(aGuid, ctx.Entity("Crate").Id, null));
        Assert.True(ctx.Stage.Close());

        Assert.Equal(before, ctx.Files.Read(b.Path));
    }

    [Fact]
    public void ApplyingAnOverrideOfTheInnerEntity_WritesItIntoTheOuterPrefab()
    {
        using var ctx = PrefabTestContext.WithNestedPrefab("Shelf", "Box");
        var (shelfPath, boxPath) = Paths(ctx);
        var boxText = ctx.Files.Read(boxPath);
        ctx.Edit("Box", Transform, "localScale.0", 7f);

        Assert.True(ctx.ApplyRevert.ApplyProperty(ctx.Entity("Box").Id, Transform, "localScale"));

        // 外の Prefab が、中のインスタンスの上書きとして持つ。中の Prefab のファイルは変わらない。
        Assert.Equal(7.0, ScaleX(Named(ctx.ReadPrefab(shelfPath).Entities, "Box")));
        Assert.Equal(boxText, ctx.Files.Read(boxPath));
        Assert.Empty(ctx.Instance("Shelf").Modifications);
        Assert.Equal(7.0, ScaleX(ctx.Entity("Box")));
    }

    [Fact]
    public void CreatingAPrefabFromEntitiesThatHoldAnInstance_KeepsTheInstanceNested()
    {
        // Shelf のインスタンスの根の下に、別の Prefab（Box）のインスタンスがある。Box には上書きが 1 つある。
        using var ctx = PrefabTestContext.WithNestedInstance("Shelf", "Box");
        var boxGuid = ctx.Instance("Box").SourcePrefab;
        ctx.Edit("Box", Transform, "localScale.0", 7f);

        var created = ctx.Creator.CreateFromEntity(ctx.Entity("Shelf"), "Assets")!.Value;

        // 根のインスタンスは外れ、下のインスタンスは上書きごと、新しい Prefab の中の入れ子として残る。
        var entities = ctx.ReadPrefab(created.Path).Entities;
        Assert.Null(Named(entities, "Shelf").PrefabLink);
        Assert.Equal(boxGuid, Named(entities, "Box").PrefabLink!.Instance.SourcePrefab);
        Assert.Equal(7.0, ScaleX(Named(entities, "Box")));
        // シーンは、新しい Prefab のインスタンス 1 つになる。値は変わらない。
        Assert.Equal(created.Guid.ToString(), ctx.Instance("Box").SourcePrefab);
        Assert.Same(ctx.Instance("Shelf"), ctx.Instance("Box"));
        Assert.Empty(ctx.Instance("Box").Modifications);
        Assert.Equal(7.0, ScaleX(ctx.Entity("Box")));
        Assert.Equal(7.0, ScaleX(Named(ctx.Reload(), "Box")));

        ctx.Undo.Undo();
        Assert.Equal(boxGuid, ctx.Instance("Box").SourcePrefab);
    }

    // 外の Prefab は、シーンのインスタンスから引く。中の Prefab は、外の Prefab の中のインスタンスから引く。
    private static (string Outer, string Inner) Paths(PrefabTestContext ctx)
    {
        var outer = ctx.PathOfGuid(ctx.Instance("Shelf").SourcePrefab)!;
        var inner = Named(ctx.ReadPrefab(outer).Entities, "Box").PrefabLink!.Instance.SourcePrefab;
        return (outer, ctx.PathOfGuid(inner)!);
    }

    private static AssetDragData Drag(PrefabTestContext ctx, string path)
    {
        Assert.True(ctx.Files.Database.TryGetGuid(path, out var guid));
        return new AssetDragData(guid, AssetDragData.MainAssetFileId, "Prefab");
    }

    private static HierarchyDropHandler DropHandler(PrefabTestContext ctx)
    {
        var prefabs = new PrefabInstantiator(
            ctx.Scene, ctx.Selection, ctx.Undo, ctx.Files.Database, PrefabTestContext.Schema, ctx.Warnings.Add);
        return new HierarchyDropHandler(
            ctx.Scene, new RuntimeQueryService(new FakeRuntimeChannel(connected: true)),
            new ModelEntityBuilder(ctx.Scene, ctx.Selection, ctx.Undo, PrefabTestContext.Schema, _ => [], ctx.Warnings.Add),
            ctx.PathOfGuid, () => true, () => true, ctx.Warnings.Add, prefabs);
    }

    private static double ScaleX(EntityData entity)
    {
        return double.Parse(
            entity.FindComponent(Transform)!.Get("localScale")![0]!.ToJsonString(), CultureInfo.InvariantCulture);
    }

    private static EntityData Named(IEnumerable<EntityData> entities, string name)
    {
        return entities.Single(entity => PrefabTestContext.NameOf(entity) == name);
    }
}
