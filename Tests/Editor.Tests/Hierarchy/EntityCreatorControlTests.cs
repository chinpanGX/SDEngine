using System.Globalization;
using System.Numerics;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using SDEngine.Editor.Tests.SceneView;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>操作の部品（Button、Toggle、Slider）の作成: 親子の組、作った子への参照、1 回の Undo、保存。</summary>
public sealed class EntityCreatorControlTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();
    private static readonly string[] Controls = ["Button", "Toggle", "Slider"];
    private static readonly Vector2 Zero = Vector2.Zero;
    private static readonly Vector2 One = Vector2.One;
    private static readonly Vector2 Half = new(0.5f, 0.5f);

    // 文字と印の色（リニア）。
    private const float Dark = 0.031896f;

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

    // 項目の下の、決めた子 1 つ。Path は項目からの名前の道筋。Gray が null なら Image を持たない。
    private sealed record Expected(
        string Path, Vector2 AnchorMin, Vector2 AnchorMax, Vector2 Position, Vector2 Size, float? Gray = null, string? Text = null);

    private static readonly Dictionary<string, (Vector2 Size, string[] Types, Expected[] Children)> Trees = new()
    {
        ["Button"] = (new(160, 30), ["EntityInfo", "Transform", "RectTransform", "Image", "Button"],
        [
            new("Text", Zero, One, Zero, Zero, Text: "Button"),
        ]),
        ["Toggle"] = (new(160, 20), ["EntityInfo", "Transform", "RectTransform", "Toggle"],
        [
            new("Background", new(0, 1), new(0, 1), new(10, -10), new(20, 20), Gray: 1f),
            new("Background/Checkmark", Half, Half, Zero, new(12, 12), Gray: Dark),
            new("Label", Zero, One, new(9, -0.5f), new(-28, -3), Text: "Toggle"),
        ]),
        ["Slider"] = (new(160, 20), ["EntityInfo", "Transform", "RectTransform", "Slider"],
        [
            new("Background", new(0, 0.25f), new(1, 0.75f), Zero, Zero, Gray: 0.2f),
            new("Fill Area", new(0, 0.25f), new(1, 0.75f), new(-5, 0), new(-20, 0)),
            new("Fill Area/Fill", Zero, One, Zero, new(10, 0), Gray: 1f),
            new("Handle Slide Area", Zero, One, Zero, new(-20, 0)),
            new("Handle Slide Area/Handle", Zero, One, Zero, new(20, 0), Gray: 1f),
        ]),
    };

    // 参照の欄と、指す先（項目からの道筋。"" は項目自身）。
    private static readonly (string Control, string Field, string Target)[] References =
    [
        ("Button", "targetGraphic", ""),
        ("Toggle", "targetGraphic", "Background"),
        ("Toggle", "graphic", "Background/Checkmark"),
        ("Slider", "targetGraphic", "Handle Slide Area/Handle"),
        ("Slider", "fillRect", "Fill Area/Fill"),
        ("Slider", "handleRect", "Handle Slide Area/Handle"),
    ];

    private static string NameOf(SceneDocument document, EntityId id) => document.EntityInfo(id).Name;

    // 道筋の先のエンティティ。同じ名前の子が 2 つあれば落ちる。
    private static EntityId Descend(SceneDocument document, EntityId root, string path)
    {
        return path.Length == 0
            ? root
            : path.Split('/').Aggregate(root, (current, name) => document.Children(current).Single(child => NameOf(document, child) == name));
    }

    private static int DescendantCount(SceneDocument document, EntityId id)
    {
        return document.Children(id).Sum(child => 1 + DescendantCount(document, child));
    }

    private static float Number(JsonNode? node) => float.Parse(node!.ToJsonString(), CultureInfo.InvariantCulture);

    // 値の JSON。小数は float に丸める（型情報の既定値は float を 9 桁で書き、読み直した値は同じ float を double の桁で書く）。
    private static string AsFloats(JsonNode? node)
    {
        return Regex.Replace(
            node?.ToJsonString() ?? "null", @"-?\d+\.\d+([eE][-+]?\d+)?",
            match => ((float)double.Parse(match.Value, CultureInfo.InvariantCulture)).ToString("R", CultureInfo.InvariantCulture));
    }

    private static Vector2 Vec(ComponentData rect, string field)
    {
        var values = rect.Get(field)!.AsArray();
        return new Vector2(Number(values[0]), Number(values[1]));
    }

    private static void AssertGray(float expected, JsonNode? color)
    {
        var values = color!.AsArray();
        Assert.Equal(4, values.Count);
        foreach (var channel in values.Take(3))
        {
            Assert.InRange(Number(channel), expected - 0.000001f, expected + 0.000001f);
        }
        Assert.Equal(1f, Number(values[3]));
    }

    private static EntityId? ReferenceOf(SceneDocument document, EntityId control, string type, string field)
    {
        var text = document.Find(control)!.FindComponent(type)!.Get(field)?["entity"]?.GetValue<string>();
        return text is not null && EntityId.TryParse(text, out var id) ? id : null;
    }

    // ID、親、コンポーネントの値を、エンティティの並びの順に並べたもの。
    private static List<string> Snapshot(IEnumerable<EntityData> entities)
    {
        return [.. entities.Select(entity => $"{entity.Id} < {entity.Parent}: " + string.Join(
            "; ", entity.Components.Select(c => $"{c.TypeName} {string.Join(",", Schema.FindComponent(c.TypeName)!.Fields.Select(f => f.Name + "=" + c.Get(f.Name)?.ToJsonString()))}")))];
    }

    [Fact]
    public void ControlsHaveTheDecidedTree()
    {
        foreach (var key in Controls)
        {
            var rig = Make();
            var id = rig.Create(key);
            var document = rig.Document;
            var (size, types, children) = Trees[key];

            var canvas = Assert.Single(document.Entities(), entity => entity.FindComponent("Canvas") is not null).Id;
            Assert.Equal(canvas, document.Parent(id));
            Assert.Equal(children.Length + 2, document.EntityCount);
            Assert.Equal(children.Length, DescendantCount(document, id));
            Assert.Equal(key, NameOf(document, id));
            Assert.Equal(types, document.Find(id)!.Components.Select(c => c.TypeName));
            Assert.Equal(size, Vec(document.Find(id)!.FindComponent("RectTransform")!, RectTransformView.SizeDeltaField));

            foreach (var expected in children)
            {
                var entity = document.Find(Descend(document, id, expected.Path))!;
                var rect = entity.FindComponent("RectTransform")!;
                Assert.Equal(expected.AnchorMin, Vec(rect, RectTransformView.AnchorMinField));
                Assert.Equal(expected.AnchorMax, Vec(rect, RectTransformView.AnchorMaxField));
                Assert.Equal(expected.Position, Vec(rect, RectTransformView.AnchoredPositionField));
                Assert.Equal(expected.Size, Vec(rect, RectTransformView.SizeDeltaField));
                string[] extra = expected.Gray is not null ? ["Image"] : expected.Text is not null ? ["Text"] : [];
                Assert.Equal(["EntityInfo", "Transform", "RectTransform", .. extra], entity.Components.Select(c => c.TypeName));
                if (expected.Gray is { } gray)
                {
                    AssertGray(gray, entity.FindComponent("Image")!.Get("color"));
                }
                if (expected.Text is { } content)
                {
                    var text = entity.FindComponent("Text")!;
                    Assert.Equal(content, text.Get("text")!.GetValue<string>());
                    AssertGray(Dark, text.Get("color"));
                    // Button の文字は中央、Toggle の Label は既定のまま。
                    Assert.Equal(key == "Button" ? "Center" : "Left", text.Get("horizontalAlignment")!.GetValue<string>());
                    Assert.Equal(key == "Button" ? "Middle" : "Top", text.Get("verticalAlignment")!.GetValue<string>());
                }
            }

            var images = document.Entities().Select(entity => entity.FindComponent("Image")).OfType<ComponentData>().ToList();
            Assert.Equal(children.Count(child => child.Gray is not null) + (key == "Button" ? 1 : 0), images.Count);
            foreach (var image in images)
            {
                Assert.True(JsonNode.DeepEquals(BuiltinAssets.RoundedRect.ToJson(), image.Get("sprite")), $"sprite: {image.Get("sprite")}");
                Assert.Equal("Sliced", image.Get("type")!.GetValue<string>());
                foreach (var border in new[] { "borderLeft", "borderBottom", "borderRight", "borderTop" })
                {
                    Assert.Equal(10f, Number(image.Get(border)));
                }
            }
            if (key == "Button")
            {
                AssertGray(1f, document.Find(id)!.FindComponent("Image")!.Get("color"));
            }
            if (key == "Toggle")
            {
                Assert.True(document.Find(id)!.FindComponent("Toggle")!.Get("isOn")!.GetValue<bool>());
            }
        }
    }

    [Fact]
    public void ReferencesPointAtTheCreatedChildren()
    {
        foreach (var (control, field, target) in References)
        {
            var rig = Make();
            var id = rig.Create(control);

            Assert.Equal(Descend(rig.Document, id, target), ReferenceOf(rig.Document, id, control, field));
        }
    }

    [Fact]
    public void TwoSlidersDoNotShareReferences()
    {
        var rig = Make();
        var first = rig.Create("Slider");
        rig.Selection.Set([], null);
        var second = rig.Create("Slider");

        Assert.Equal(rig.Document.Parent(first), rig.Document.Parent(second));
        foreach (var (_, field, target) in References.Where(reference => reference.Control == "Slider"))
        {
            Assert.Equal(Descend(rig.Document, second, target), ReferenceOf(rig.Document, second, "Slider", field));
            Assert.NotEqual(ReferenceOf(rig.Document, first, "Slider", field), ReferenceOf(rig.Document, second, "Slider", field));
        }
    }

    [Fact]
    public void UndoRemovesAllAndRedoRestoresTheGuids()
    {
        foreach (var key in Controls)
        {
            var rig = Make();
            rig.Create(key);
            var before = Snapshot(rig.Document.Entities());
            Assert.Equal(1, rig.Stack.UndoCount);

            rig.Stack.Undo();
            Assert.Equal(0, rig.Document.EntityCount);

            rig.Stack.Redo();
            Assert.Equal(before, Snapshot(rig.Document.Entities()));
        }
    }

    [Fact]
    public void CreatedControlsSurviveSaveAndLoad()
    {
        var rig = Make();
        foreach (var key in Controls)
        {
            rig.Selection.Set([], null);
            rig.Create(key);
        }

        var loaded = new SceneDocument();
        loaded.ReplaceAll(SceneYaml.Read(SceneYaml.Write(rig.Document, Schema), Schema));

        Assert.Equal(1 + 2 + 4 + 6, loaded.EntityCount);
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
                    Assert.Equal(AsFloats(component.Get(field.Name)), AsFloats(value));
                }
            }
        }
        foreach (var (control, field, target) in References)
        {
            var id = loaded.Entities().Single(entity => loaded.EntityInfo(entity.Id).Name == control).Id;
            Assert.Equal(Descend(loaded, id, target), ReferenceOf(loaded, id, control, field));
        }
    }

    [Fact]
    public void ControlsUseTheSelectedCanvas()
    {
        foreach (var key in Controls)
        {
            var rig = Make("Hud[Canvas],Menu[Canvas](Panel(Icon))");
            rig.Selection.Set([rig.Ids["Icon"]], rig.Ids["Icon"]);

            var id = rig.Create(key);

            Assert.Equal(rig.Ids["Icon"], rig.Document.Parent(id));
            Assert.Equal(2, rig.Document.Entities().Count(entity => entity.FindComponent("Canvas") is not null));
            Assert.Equal(Trees[key].Children.Length, DescendantCount(rig.Document, id));
        }
    }

    [Fact]
    public void ControlsIgnoreThePivot()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var camera = new ViewCameraState();
        camera.Attach(new RuntimeEventRouter(channel));
        channel.RaiseMessage(ViewCameraStateTests.Event(new Vector3(7, 8, 9), ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));
        var rig = Make(placement: new PlacementService(camera));

        foreach (var key in Controls)
        {
            rig.Create(key);
        }

        Assert.Equal(1 + 2 + 4 + 6, rig.Document.EntityCount);
        foreach (var entity in rig.Document.Entities())
        {
            Assert.Equal(Vector3.Zero, new TransformView(entity.FindComponent("Transform")!).LocalPosition);
        }
    }

    [Fact]
    public void ControlsInPrefabGoUnderTheRoot()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var path = context.PathOfGuid(context.Instance("Box").SourcePrefab)!;
        Assert.True(context.Stage.Open(path));
        var menu = new CreateMenuViewModel(context.Scene, context.Selection, context.Undo, PrefabTestContext.Schema) { PrefabStage = context.Stage };

        menu.Create(EntityTemplates.Get("Button"), null);

        string[] expected = ["Box", "Box/Canvas", "Box/Canvas/Button", "Box/Canvas/Button/Text"];
        Assert.Equal(expected, Paths(context.Scene.Entities()));
        Assert.Equal(expected, Paths(context.ReadPrefab(path).Entities));
        Assert.Empty(context.Warnings);
    }

    // 全エンティティの、根からの名前の道筋。
    private static string[] Paths(IEnumerable<EntityData> entities)
    {
        var byId = entities.ToDictionary(entity => entity.Id);
        string PathOf(EntityData entity) =>
            entity.Parent is { } parent ? PathOf(byId[parent]) + "/" + PrefabTestContext.NameOf(entity) : PrefabTestContext.NameOf(entity);
        return [.. entities.Select(PathOf)];
    }
}
