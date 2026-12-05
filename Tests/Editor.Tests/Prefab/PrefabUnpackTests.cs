using System.Globalization;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>インスタンスを普通のエンティティに戻す（Unpack、Unpack Completely）。</summary>
public sealed class PrefabUnpackTests
{
    [Fact]
    public void Unpack_KeepsNestedInstances_AndValues_UndoRestores()
    {
        using var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box", child: "Plank");
        ctx.Edit("Shelf", "Transform", "localPosition.0", 3f);
        var id = ctx.Entity("Shelf").Id;
        var outer = ctx.Instance("Shelf");
        var inner = ctx.Instance("Box");

        Assert.True(ctx.Unpacker.Unpack(ctx.Entity("Shelf")));

        Assert.Null(ctx.Entity("Shelf").PrefabLink);
        Assert.Null(ctx.Entity("Plank").PrefabLink);
        Assert.Same(inner, ctx.Instance("Box"));
        Assert.Equal(id, ctx.Entity("Shelf").Id);
        Assert.Equal(3, X(ctx.Entity("Shelf")));
        // 書いて読み戻しても、外は普通のエンティティで、中はインスタンスのまま。
        var reloaded = ctx.Reload();
        Assert.Null(reloaded.Single(entity => PrefabTestContext.NameOf(entity) == "Shelf").PrefabLink);
        Assert.NotNull(reloaded.Single(entity => PrefabTestContext.NameOf(entity) == "Box").PrefabLink);
        Assert.Equal(3, X(reloaded.Single(entity => PrefabTestContext.NameOf(entity) == "Shelf")));

        ctx.Undo.Undo();

        Assert.Same(outer, ctx.Instance("Shelf"));
        Assert.Same(outer, ctx.Instance("Plank"));
        Assert.Single(outer.Modifications);
        Assert.Equal(3, X(ctx.Entity("Shelf")));
    }

    [Fact]
    public void UnpackCompletely_LeavesNoInstances()
    {
        using var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box", child: "Plank");

        Assert.True(ctx.Unpacker.UnpackCompletely(ctx.Entity("Shelf")));

        Assert.All(ctx.Scene.Entities(), entity => Assert.Null(entity.PrefabLink));

        ctx.Undo.Undo();

        Assert.NotNull(ctx.Entity("Shelf").PrefabLink);
        Assert.NotNull(ctx.Entity("Box").PrefabLink);
    }

    [Fact]
    public void Unpack_OfAPlainEntity_DoesNothing()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");

        var count = ctx.Undo.UndoCount;

        Assert.False(ctx.Unpacker.Unpack(ctx.Entity("Ground")));

        Assert.Equal(count, ctx.Undo.UndoCount);
    }

    [Fact]
    public void UnpackCommand_FromAMemberInside_UpdatesTheRows_AndTurnsItselfOff()
    {
        using var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box", child: "Plank");
        var commands = new HierarchyCommands(ctx.Scene, ctx.Selection, ctx.Undo, ctx.Hierarchy);
        var plank = ctx.Entity("Plank").Id;
        ctx.Selection.Set([plank], plank);
        ctx.Scene.MarkSaved();
        var asked = 0;
        commands.Unpack.CanExecuteChanged += (_, _) => asked++;
        Assert.True(commands.Unpack.CanExecute(null));

        commands.Unpack.Execute(null);

        Assert.Equal(PrefabState.None, ctx.Row("Shelf").PrefabState);
        Assert.Equal(PrefabState.None, ctx.Row("Plank").PrefabState);
        Assert.Equal(PrefabState.Root, ctx.Row("Box").PrefabState);
        Assert.True(ctx.Scene.IsDirty);
        Assert.True(asked > 0);
        Assert.False(commands.Unpack.CanExecute(null));
        Assert.False(commands.UnpackCompletely.CanExecute(null));

        ctx.Undo.Undo();

        Assert.Equal(PrefabState.Root, ctx.Row("Shelf").PrefabState);
        Assert.Equal(PrefabState.Inside, ctx.Row("Plank").PrefabState);
    }

    [Fact]
    public void Unpack_RebuildsTheInspector_WithoutThePrefabHeader()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var inspector = ctx.InspectorFor("Box");
        Assert.NotNull(inspector.PrefabHeader);

        Assert.True(ctx.Unpacker.Unpack(ctx.Entity("Box")));

        Assert.Null(inspector.PrefabHeader);
    }

    private static double X(EntityData entity)
    {
        return double.Parse(entity.FindComponent("Transform")!.Get("localPosition")![0]!.ToJsonString(), CultureInfo.InvariantCulture);
    }
}
