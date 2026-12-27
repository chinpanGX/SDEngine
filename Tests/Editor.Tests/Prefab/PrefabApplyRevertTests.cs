using System.Globalization;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>上書きを元の Prefab に書く（Apply）、捨てる（Revert）、上書きの一覧。</summary>
public sealed class PrefabApplyRevertTests
{
    private const string Lamp = "TestLamp";
    private const string Transform = "Transform";

    [Fact]
    public void ApplyProperty_WritesThePrefab_ClearsTheOverride_AndChangesTheOtherInstance()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var first = ctx.Entity("Box").Id;
        var guid = ctx.Instance("Box").SourcePrefab;
        var path = ctx.PathOfGuid(guid)!;
        var second = ctx.Place(guid, null);
        var fileBefore = ctx.Files.Read(path);
        var original = X(ctx.Scene.Find(second)!);
        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, first, Transform, ("localPosition.0", 30f)));

        Assert.True(ctx.ApplyRevert.ApplyProperty(first, Transform, "localPosition"));

        Assert.Equal(30, X(ctx.ReadPrefab(path).Root));
        Assert.Empty(ctx.Scene.Find(first)!.PrefabLink!.Instance.Modifications);
        Assert.Equal(30, X(ctx.Scene.Find(first)!));
        Assert.Equal(30, X(ctx.Scene.Find(second)!));
        Assert.Empty(ctx.Warnings);

        ctx.Undo.Undo();
        Assert.Equal(fileBefore, ctx.Files.Read(path));
        Assert.Single(ctx.Scene.Find(first)!.PrefabLink!.Instance.Modifications);
        Assert.Equal(30, X(ctx.Scene.Find(first)!));
        Assert.Equal(original, X(ctx.Scene.Find(second)!));

        ctx.Undo.Redo();
        Assert.Equal(30, X(ctx.ReadPrefab(path).Root));
        Assert.Equal(30, X(ctx.Scene.Find(second)!));
    }

    [Fact]
    public void ApplyProperty_KeepsTheOverrideOfTheOtherInstance()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var first = ctx.Entity("Box").Id;
        var second = ctx.Place(ctx.Instance("Box").SourcePrefab, null);
        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, first, Transform, ("localPosition.0", 30f)));
        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, second, Transform, ("localPosition.0", 40f)));

        Assert.True(ctx.ApplyRevert.ApplyProperty(first, Transform, "localPosition"));

        Assert.Equal(40, X(ctx.Scene.Find(second)!));
        Assert.Single(ctx.Scene.Find(second)!.PrefabLink!.Instance.Modifications);
    }

    [Fact]
    public void ApplyProperty_ToAnotherPrefab_IsRefused()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;
        ctx.Edit("Box", Transform, "localPosition.0", 30f);

        Assert.False(ctx.ApplyRevert.ApplyProperty(id, Transform, "localPosition", new string('0', 32)));

        Assert.Single(ctx.Instance("Box").Modifications);
        Assert.Single(ctx.Warnings);
    }

    [Fact]
    public void RevertComponent_ClearsOnlyThatComponent()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Lamp));
        var id = ctx.Entity("Box").Id;
        var original = X(ctx.Entity("Box"));
        var fileBefore = ctx.Files.Read(ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!);
        ctx.Edit("Box", Transform, "localPosition.0", 30f);
        ctx.Edit("Box", Lamp, "intensity", 2.5f);

        Assert.True(ctx.ApplyRevert.RevertComponent(id, Transform));

        Assert.False(PrefabOverrides.IsOverridden(ctx.Entity("Box"), Transform, "localPosition"));
        Assert.True(PrefabOverrides.IsOverridden(ctx.Entity("Box"), Lamp, "intensity"));
        Assert.Equal(original, X(ctx.Entity("Box")));
        Assert.Equal(2.5, Number(ctx.Entity("Box").FindComponent(Lamp)!.Get("intensity")));
        Assert.Equal(fileBefore, ctx.Files.Read(ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!));

        ctx.Undo.Undo();
        Assert.True(PrefabOverrides.IsOverridden(ctx.Entity("Box"), Transform, "localPosition"));
        Assert.Equal(30, X(ctx.Entity("Box")));
    }

    [Fact]
    public void ApplyAll_WritesEveryOverrideToThePrefab()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var first = ctx.Entity("Box").Id;
        var guid = ctx.Instance("Box").SourcePrefab;
        var path = ctx.PathOfGuid(guid)!;
        var instance = ctx.Instance("Box");
        var second = ctx.Place(guid, null);
        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, first, Transform, ("localPosition.0", 30f)));
        ctx.Undo.Execute(new AddComponentCommand(ctx.Scene, first, PrefabTestContext.Schema, Lamp));
        ctx.Undo.Execute(SetFieldsCommand.Create(ctx.Scene, first, Lamp, ("intensity", 2.5f)));

        Assert.True(ctx.ApplyRevert.ApplyAll(first));

        var prefab = ctx.ReadPrefab(path);
        Assert.Equal(30, X(prefab.Root));
        Assert.Equal(2.5, Number(prefab.Root.FindComponent(Lamp)!.Get("intensity")));
        Assert.Empty(instance.Modifications);
        Assert.Empty(instance.AddedComponents);
        Assert.Equal(2.5, Number(ctx.Scene.Find(first)!.FindComponent(Lamp)!.Get("intensity")));
        Assert.Equal(2.5, Number(ctx.Scene.Find(second)!.FindComponent(Lamp)!.Get("intensity")));
        Assert.Equal(30, X(ctx.Scene.Find(second)!));

        ctx.Undo.Undo();
        Assert.Null(ctx.ReadPrefab(path).Root.FindComponent(Lamp));
        Assert.Null(ctx.Scene.Find(second)!.FindComponent(Lamp));
        Assert.Single(instance.AddedComponents);
        Assert.NotNull(ctx.Scene.Find(first)!.FindComponent(Lamp));
    }

    [Fact]
    public void ApplyAll_MovesAnAddedChildIntoThePrefab()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;
        var path = ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
        ctx.Add("Extra", "Box");

        Assert.True(ctx.ApplyRevert.ApplyAll(id));

        Assert.Equal(["Box", "Extra"], ctx.ReadPrefab(path).Entities.Select(PrefabTestContext.NameOf));
        Assert.Same(ctx.Instance("Box"), ctx.Entity("Extra").PrefabLink?.Instance);
        Assert.Equal(id, ctx.Entity("Extra").Parent);

        ctx.Undo.Undo();
        Assert.Single(ctx.ReadPrefab(path).Entities);
        Assert.Null(ctx.Entity("Extra").PrefabLink);
        Assert.Equal(id, ctx.Entity("Extra").Parent);
    }

    [Fact]
    public void RevertAll_DropsEveryOverride_AndLeavesThePrefabFile()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;
        var path = ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
        var fileBefore = ctx.Files.Read(path);
        var original = X(ctx.Entity("Box"));
        ctx.Edit("Box", Transform, "localPosition.0", 30f);
        ctx.Undo.Execute(new AddComponentCommand(ctx.Scene, id, PrefabTestContext.Schema, Lamp));
        ctx.Add("Extra", "Box");

        Assert.True(ctx.ApplyRevert.RevertAll(id));

        Assert.Empty(ctx.Instance("Box").Modifications);
        Assert.Empty(ctx.Instance("Box").AddedComponents);
        Assert.Equal(original, X(ctx.Entity("Box")));
        Assert.Null(ctx.Entity("Box").FindComponent(Lamp));
        Assert.DoesNotContain(ctx.Scene.Entities(), entity => PrefabTestContext.NameOf(entity) == "Extra");
        Assert.Equal(fileBefore, ctx.Files.Read(path));

        ctx.Undo.Undo();
        Assert.Equal(30, X(ctx.Entity("Box")));
        Assert.NotNull(ctx.Entity("Box").FindComponent(Lamp));
        Assert.Equal(id, ctx.Entity("Extra").Parent);
    }

    [Fact]
    public void Revert_WithoutOverrides_DoesNothing()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");

        var count = ctx.Undo.UndoCount;

        Assert.False(ctx.ApplyRevert.RevertAll(ctx.Entity("Box").Id));
        Assert.False(ctx.ApplyRevert.ApplyAll(ctx.Entity("Ground").Id));
        Assert.Equal(count, ctx.Undo.UndoCount);
    }

    [Fact]
    public void OverridesList_ShowsTheChangedComponent_WithBothValues()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Lamp));
        ctx.Edit("Box", Lamp, "intensity", 2.5f);
        ctx.Add("Extra", "Box");
        var header = ctx.InspectorFor("Box", ctx.ApplyRevert).PrefabHeader!;

        Assert.True(header.OverridesCommand.CanExecute(null));
        header.OverridesCommand.Execute(null);

        Assert.True(header.IsOverridesOpen);
        var list = header.Overrides!;
        var item = Assert.Single(list.Items, entry => entry.AutomationId == "Overrides_Item_TestLamp");
        var value = Assert.Single(item.Values);
        Assert.Equal("intensity", value.Name);
        Assert.Equal("2.5", value.Current);
        Assert.NotEqual(value.Current, value.Original);
        Assert.Contains(list.Items, entry => entry.Label.Contains("Extra", StringComparison.Ordinal));

        // 項目の Revert のあと、開いたままの一覧から、その項目が消える。
        item.RevertCommand.Execute(null);
        Assert.DoesNotContain(header.Overrides!.Items, entry => entry.AutomationId == "Overrides_Item_TestLamp");

        header.Overrides!.RevertAllCommand.Execute(null);
        Assert.Empty(header.Overrides!.Items);
    }

    [Fact]
    public void ContextMenuCommands_RevertTheComponent_AndTheProperty()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Lamp));
        ctx.Edit("Box", Lamp, "intensity", 2.5f);
        ctx.Edit("Box", Transform, "localPosition.0", 30f);
        var inspector = ctx.InspectorFor("Box", ctx.ApplyRevert);

        var row = inspector.Components.Single(c => c.TypeName == Lamp).Rows.OfType<FieldRowViewModel>().Single(r => r.Name == "intensity");
        row.RevertOverrideCommand.Execute(null);
        Assert.False(PrefabOverrides.IsOverridden(ctx.Entity("Box"), Lamp, "intensity"));

        var position = inspector.Components.Single(c => c.TypeName == Transform).Rows.OfType<TransformVectorRowViewModel>().First();
        position.RevertOverrideCommand.Execute(null);
        Assert.False(PrefabOverrides.IsOverridden(ctx.Entity("Box"), Transform, "localPosition"));

        ctx.Edit("Box", Lamp, "intensity", 3.5f);
        var component = ctx.InspectorFor("Box", ctx.ApplyRevert).Components.Single(c => c.TypeName == Lamp);
        Assert.True(component.ApplyToPrefabCommand.CanExecute(null));
        component.ApplyToPrefabCommand.Execute(null);
        Assert.Empty(ctx.Instance("Box").Modifications);
        Assert.Equal(3.5, Number(ctx.ReadPrefab(ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!).Root.FindComponent(Lamp)!.Get("intensity")));
    }

    [Fact]
    public void ApplyProperties_WritesOnlyTheGivenElements_InOneUndo()
    {
        const string rect = RectTransformView.TypeName;
        using var ctx = PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect());
        var id = ctx.Entity("Box").Id;
        var path = ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
        var fileBefore = ctx.Files.Read(path);
        ctx.Undo.Execute(SetFieldsCommand.Create(
            ctx.Scene, id, rect, ("anchoredPosition", RectTransformFixture.Vec(5, 7)), ("sizeDelta", RectTransformFixture.Vec(150, 80))));
        var overridesBefore = ctx.Instance("Box").Modifications.Select(modification => modification.PropertyPath).Order().ToArray();
        Assert.Equal(["m_AnchoredPosition.x", "m_AnchoredPosition.y", "m_SizeDelta.x", "m_SizeDelta.y"], overridesBefore);
        var count = ctx.Undo.UndoCount;

        Assert.True(ctx.ApplyRevert.ApplyProperties(id, rect, ["anchoredPosition.x", "sizeDelta.x"]));

        var source = new RectTransformView(ctx.ReadPrefab(path).Root.FindComponent(rect)!).Values;
        Assert.Equal(new System.Numerics.Vector2(5, 0), source.AnchoredPosition);
        Assert.Equal(new System.Numerics.Vector2(150, 100), source.SizeDelta);
        Assert.Equal(
            ["m_AnchoredPosition.y", "m_SizeDelta.y"],
            ctx.Instance("Box").Modifications.Select(modification => modification.PropertyPath).Order());
        Assert.Equal(new System.Numerics.Vector2(5, 7), ctx.Scene.RectValues(id).AnchoredPosition);
        Assert.Equal(count + 1, ctx.Undo.UndoCount);
        Assert.Empty(ctx.Warnings);

        ctx.Undo.Undo();

        Assert.Equal(fileBefore, ctx.Files.Read(path));
        Assert.Equal(overridesBefore, ctx.Instance("Box").Modifications.Select(modification => modification.PropertyPath).Order());
    }

    [Fact]
    public void RevertProperties_DropsOnlyTheGivenElements_InOneUndo()
    {
        const string rect = RectTransformView.TypeName;
        using var ctx = PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect());
        var id = ctx.Entity("Box").Id;
        ctx.Undo.Execute(SetFieldsCommand.Create(
            ctx.Scene, id, rect, ("anchoredPosition", RectTransformFixture.Vec(5, 7)), ("sizeDelta", RectTransformFixture.Vec(150, 80))));
        var count = ctx.Undo.UndoCount;

        Assert.True(ctx.ApplyRevert.RevertProperties(id, rect, ["anchoredPosition.x", "sizeDelta.x"]));

        Assert.Equal(new System.Numerics.Vector2(0, 7), ctx.Scene.RectValues(id).AnchoredPosition);
        Assert.Equal(new System.Numerics.Vector2(100, 80), ctx.Scene.RectValues(id).SizeDelta);
        Assert.Equal(count + 1, ctx.Undo.UndoCount);
        Assert.False(ctx.ApplyRevert.RevertProperties(id, rect, ["anchoredPosition.x", "sizeDelta.x"]));
        Assert.Equal(count + 1, ctx.Undo.UndoCount);
    }

    private static double X(EntityData entity)
    {
        return Number(entity.FindComponent(Transform)!.Get("localPosition")![0]);
    }

    private static double Number(JsonNode? node)
    {
        return double.Parse(node!.ToJsonString(), CultureInfo.InvariantCulture);
    }
}
