using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using SDEngine.Editor.Tests.SceneView;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>UI の項目の作成: コンポーネントの組、親の決め方、Canvas を一緒に作るときの Undo。</summary>
public sealed class EntityCreatorTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private sealed record Rig(
        CreateMenuViewModel Menu, SceneDocument Document, IReadOnlyDictionary<string, EntityId> Ids, UndoStack Stack, SelectionService Selection)
    {
        public EntityId Create(string key, EntityId? parent = null) => Menu.Create(EntityTemplates.Get(key), parent);
    }

    private static Rig Make(string tree = "", PlacementService? placement = null)
    {
        var (document, ids) = TestScenes.Tree(tree);
        var stack = new UndoStack();
        var selection = new SelectionService();
        return new Rig(new CreateMenuViewModel(document, selection, stack, Schema, placement), document, ids, stack, selection);
    }

    private static int CanvasCount(SceneDocument document) => document.Entities().Count(entity => entity.FindComponent("Canvas") is not null);

    // ID、親、コンポーネントの値を、エンティティの並びの順に並べたもの。
    private static List<string> Snapshot(IEnumerable<EntityData> entities)
    {
        return [.. entities.Select(entity => $"{entity.Id} < {entity.Parent}: " + string.Join(
            "; ", entity.Components.Select(c => $"{c.TypeName} {string.Join(",", Schema.FindComponent(c.TypeName)!.Fields.Select(f => f.Name + "=" + c.Get(f.Name)?.ToJsonString()))}")))];
    }

    [Fact]
    public void UiTemplatesHaveTheDecidedComponents()
    {
        var canvas = EntityTemplates.Get("Canvas").Build(Schema);
        var image = EntityTemplates.Get("Image").Build(Schema);
        var text = EntityTemplates.Get("Text").Build(Schema);

        Assert.Equal(["EntityInfo", "Transform", "RectTransform", "Canvas", "CanvasScaler"], canvas.Select(c => c.TypeName));
        Assert.Equal(["EntityInfo", "Transform", "RectTransform", "Image"], image.Select(c => c.TypeName));
        Assert.Equal(["EntityInfo", "Transform", "RectTransform", "Text"], text.Select(c => c.TypeName));
        Assert.Equal(new Vector2(100, 100), new RectTransformView(image[2]).Values.SizeDelta);
        Assert.Equal(new Vector2(160, 30), new RectTransformView(text[2]).Values.SizeDelta);
        Assert.Equal("New Text", text[3].Get("text")!.GetValue<string>());
    }

    [Fact]
    public void ImageWithoutCanvasCreatesBoth()
    {
        var rig = Make();
        var id = rig.Create("Image");

        Assert.Equal(2, rig.Document.EntityCount);
        var canvas = Assert.Single(rig.Document.Roots);
        Assert.NotNull(rig.Document.Find(canvas)!.FindComponent("Canvas"));
        Assert.NotNull(rig.Document.Find(canvas)!.FindComponent("CanvasScaler"));
        Assert.Equal([id], rig.Document.Children(canvas));
        Assert.NotNull(rig.Document.Find(id)!.FindComponent("Image"));
        Assert.Equal([id], rig.Selection.Selected);
        Assert.Equal(1, rig.Stack.UndoCount);
    }

    [Fact]
    public void UndoRemovesBothAndRedoRestoresTheGuids()
    {
        var rig = Make();
        rig.Create("Image");
        var before = Snapshot(rig.Document.Entities());

        rig.Stack.Undo();
        Assert.Equal(0, rig.Document.EntityCount);

        rig.Stack.Redo();
        Assert.Equal(before, Snapshot(rig.Document.Entities()));
    }

    [Fact]
    public void ExistingCanvasIsReused()
    {
        var rig = Make("Hud[Canvas]");
        var id = rig.Create("Text");

        Assert.Equal(1, CanvasCount(rig.Document));
        Assert.Equal(rig.Ids["Hud"], rig.Document.Parent(id));
    }

    [Fact]
    public void SelectedDescendantOfCanvasBecomesTheParent()
    {
        var rig = Make("Hud[Canvas](Panel(Icon))");
        rig.Selection.Set([rig.Ids["Icon"]], rig.Ids["Icon"]);

        Assert.Equal(rig.Ids["Icon"], rig.Document.Parent(rig.Create("Image")));
    }

    [Fact]
    public void SelectedCanvasBecomesTheParent()
    {
        var rig = Make("CanvasA[Canvas],CanvasB[Canvas]");
        rig.Selection.Set([rig.Ids["CanvasB"]], rig.Ids["CanvasB"]);

        Assert.Equal(rig.Ids["CanvasB"], rig.Document.Parent(rig.Create("Image")));
    }

    [Fact]
    public void SelectionOutsideCanvasUsesTheFirstInHierarchyOrder()
    {
        var rig = Make("A(CanvasA[Canvas]),CanvasB[Canvas]");
        rig.Selection.Set([rig.Ids["A"]], rig.Ids["A"]);

        Assert.Equal(rig.Ids["CanvasA"], rig.Document.Parent(rig.Create("Image")));
    }

    [Fact]
    public void ContextParentWinsOverSelection()
    {
        var rig = Make("CanvasA[Canvas],CanvasB[Canvas]");
        rig.Selection.Set([rig.Ids["CanvasA"]], rig.Ids["CanvasA"]);

        Assert.Equal(rig.Ids["CanvasB"], rig.Document.Parent(rig.Create("Image", rig.Ids["CanvasB"])));
    }

    [Fact]
    public void MissingSelectionIsIgnored()
    {
        var rig = Make("Hud[Canvas]");
        var missing = EntityId.NewId();
        rig.Selection.Set([missing], missing);

        Assert.Equal(rig.Ids["Hud"], rig.Document.Parent(rig.Create("Image")));
    }

    [Fact]
    public void EntityNamedCanvasIsNotACanvas()
    {
        var rig = Make("Canvas");
        var parent = rig.Document.Parent(rig.Create("Image"));

        Assert.NotEqual(rig.Ids["Canvas"], parent);
        Assert.NotNull(rig.Document.Find(parent!.Value)!.FindComponent("Canvas"));
    }

    [Fact]
    public void MultipleSelectionUsesThePrimary()
    {
        var rig = Make("CanvasA[Canvas],CanvasB[Canvas]");
        rig.Selection.Set([rig.Ids["CanvasA"], rig.Ids["CanvasB"]], rig.Ids["CanvasB"]);

        Assert.Equal(rig.Ids["CanvasB"], rig.Document.Parent(rig.Create("Image")));
    }

    [Fact]
    public void UiItemsIgnoreThePivot()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var camera = new ViewCameraState();
        camera.Attach(new RuntimeEventRouter(channel));
        channel.RaiseMessage(ViewCameraStateTests.Event(new Vector3(7, 8, 9), ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));
        var rig = Make(placement: new PlacementService(camera));

        foreach (var key in new[] { "Canvas", "Image", "Text" })
        {
            var transform = new TransformView(rig.Document.Find(rig.Create(key))!.FindComponent("Transform")!);
            Assert.Equal(Vector3.Zero, transform.LocalPosition);
        }
    }

    [Fact]
    public void CreatedUiSurvivesSaveAndLoad()
    {
        var rig = Make();
        rig.Create("Canvas");
        rig.Create("Image");
        rig.Create("Text");

        var loaded = new SceneDocument();
        loaded.ReplaceAll(SceneYaml.Read(SceneYaml.Write(rig.Document, Schema), Schema));

        Assert.Equal(rig.Document.Entities().Select(e => (e.Id, e.Parent)), loaded.Entities().Select(e => (e.Id, e.Parent)));
        foreach (var expected in rig.Document.Entities())
        {
            var actual = loaded.Find(expected.Id)!;
            Assert.Equal(expected.Components.Select(c => c.TypeName).Order(), actual.Components.Select(c => c.TypeName).Order());
            foreach (var component in expected.Components)
            {
                foreach (var field in Schema.FindComponent(component.TypeName)!.Fields)
                {
                    var value = actual.FindComponent(component.TypeName)!.Get(field.Name);
                    Assert.True(JsonNode.DeepEquals(component.Get(field.Name), value), $"{component.TypeName}.{field.Name}: {value}");
                }
            }
        }
    }

    [Fact]
    public void UndoAfterCanvasWasDeletedKeepsTheOrder()
    {
        var rig = Make();
        rig.Create("Image");
        var before = Snapshot(rig.Document.Entities());
        rig.Stack.Execute(DeleteEntitiesCommand.Create(rig.Document, [rig.Document.Roots[0]]));
        Assert.Equal(0, rig.Document.EntityCount);

        rig.Stack.Undo();
        Assert.Equal(before, Snapshot(rig.Document.Entities()));
        rig.Stack.Undo();
        Assert.Equal(0, rig.Document.EntityCount);
    }

    [Fact]
    public void NameIsUsedOnlyForTheUndoName()
    {
        var rig = Make();
        rig.Stack.Execute(EntityCreator.Build(rig.Document, Schema, EntityTemplates.Get("Image"), null, name: "Icon").Command);
        Assert.Equal("Create Icon", rig.Stack.NextUndoName);
        rig.Stack.Execute(EntityCreator.Build(rig.Document, Schema, EntityTemplates.Get("Cube"), null, name: "箱").Command);
        Assert.Equal("Create 箱", rig.Stack.NextUndoName);

        Assert.Equal(["Canvas", "Image", "Cube"], rig.Document.Entities().Select(PrefabTestContext.NameOf));
    }

    [Fact]
    public void AddedToPrefabInstance()
    {
        using var context = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(Schema, "Canvas"));
        var box = context.Entity("Box");
        context.Selection.Set([box.Id], box.Id);
        var before = SceneYaml.Write(context.Scene, Schema);
        var count = context.Scene.EntityCount;

        var id = new CreateMenuViewModel(context.Scene, context.Selection, context.Undo, Schema).Create(EntityTemplates.Get("Image"), null);

        Assert.Equal(count + 1, context.Scene.EntityCount);
        Assert.Equal(box.Id, context.Scene.Parent(id));
        Assert.True(PrefabOverrides.IsAddedChild(context.Scene.Find(id)!, context.Entity("Box")));
        AssertSingleAddedGameObjectIsTheImage(SceneYaml.Write(context.Scene, Schema));
        var reloaded = context.Reload();
        var image = Assert.Single(reloaded, entity => PrefabTestContext.NameOf(entity) == "Image");
        Assert.Equal("Box", PrefabTestContext.NameOf(reloaded.Single(entity => entity.Id == image.Parent)));

        context.Undo.Undo();
        Assert.Equal(before, SceneYaml.Write(context.Scene, Schema));
    }

    // m_AddedGameObjects の addedObject が指す文書が、Image の GameObject の Transform であること。
    private static void AssertSingleAddedGameObjectIsTheImage(string yaml)
    {
        var added = System.Text.RegularExpressions.Regex.Matches(yaml, @"addedObject: \{fileID: (-?\d+)\}");
        var transformId = Assert.Single(added).Groups[1].Value;
        var documents = yaml.Split("--- !u!");
        var transform = Assert.Single(documents, d => d.Split('\n')[0].EndsWith("&" + transformId, StringComparison.Ordinal));
        var owner = System.Text.RegularExpressions.Regex.Match(transform, @"m_GameObject: \{fileID: (-?\d+)\}").Groups[1].Value;
        var gameObject = Assert.Single(documents, d => d.Split('\n')[0].EndsWith("&" + owner, StringComparison.Ordinal));
        Assert.Contains("m_Name: \"Image\"", gameObject, StringComparison.Ordinal);
        Assert.Contains("Transform:", transform, StringComparison.Ordinal);
    }
}
