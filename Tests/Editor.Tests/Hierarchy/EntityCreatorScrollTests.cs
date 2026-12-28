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
using SDEngine.Editor.Tests.SceneView;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Scrollbar と Scroll View の作成: 親子の組、作った子への参照、1 回の Undo、保存。</summary>
public sealed class EntityCreatorScrollTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();
    private static readonly string[] Items = ["Scrollbar", "ScrollView"];
    private static readonly Vector2 Zero = Vector2.Zero;
    private static readonly Vector2 One = Vector2.One;
    private static readonly Vector2 Half = new(0.5f, 0.5f);
    private static readonly string[] Plain = ["EntityInfo", "Transform", "RectTransform"];

    private sealed record Rig(CreateMenuViewModel Menu, SceneDocument Document, UndoStack Stack, SelectionService Selection)
    {
        public EntityId Create(string key) => Menu.Create(EntityTemplates.Get(key), null);
    }

    private static Rig Make(PlacementService? placement = null)
    {
        var (document, _) = TestScenes.Tree("");
        var stack = new UndoStack();
        var selection = new SelectionService();
        return new Rig(new CreateMenuViewModel(document, selection, stack, Schema, placement), document, stack, selection);
    }

    // 項目か、その下の決めた子 1 つ。Path は項目からの名前の道筋（"" は項目自身）。Extra は Rect Transform のあとに並ぶ型。
    private sealed record Expected(
        string Path, Vector2 AnchorMin, Vector2 AnchorMax, Vector2 Pivot, Vector2 Size, string[] Extra, string? Direction = null, float Alpha = 1f);

    private static Expected[] Bar(string path, string direction, Vector2 anchorMin, Vector2 anchorMax, Vector2 pivot, Vector2 size)
    {
        var prefix = path.Length == 0 ? "" : path + "/";
        return
        [
            new(path, anchorMin, anchorMax, pivot, size, ["Image", "Scrollbar"], direction),
            new(prefix + "Sliding Area", Zero, One, Half, new(-20, -20), []),
            new(prefix + "Sliding Area/Handle", Zero, One, Half, new(20, 20), ["Image"]),
        ];
    }

    private static readonly Dictionary<string, (string Name, Expected[] Entities)> Trees = new()
    {
        ["Scrollbar"] = ("Scrollbar", Bar("", "LeftToRight", Half, Half, Half, new(160, 20))),
        ["ScrollView"] = ("Scroll View",
        [
            new("", Half, Half, Half, new(200, 200), ["Image", "ScrollRect"], Alpha: 0.392f),
            new("Viewport", Zero, One, new(0, 1), new(-20, -20), ["RectMask2D"]),
            new("Viewport/Content", new(0, 1), One, new(0, 1), new(0, 300), []),
            .. Bar("Scrollbar Horizontal", "LeftToRight", Zero, new(1, 0), Zero, new(-20, 20)),
            .. Bar("Scrollbar Vertical", "BottomToTop", new(1, 0), One, One, new(20, -20)),
        ]),
    };

    // 参照を持つエンティティ、型、欄、指す先（どれも項目からの道筋）。
    private static readonly (string Item, string From, string Type, string Field, string Target)[] References =
    [
        ("Scrollbar", "", "Scrollbar", "targetGraphic", "Sliding Area/Handle"),
        ("Scrollbar", "", "Scrollbar", "handleRect", "Sliding Area/Handle"),
        ("ScrollView", "", "ScrollRect", "content", "Viewport/Content"),
        ("ScrollView", "", "ScrollRect", "viewport", "Viewport"),
        ("ScrollView", "", "ScrollRect", "horizontalScrollbar", "Scrollbar Horizontal"),
        ("ScrollView", "", "ScrollRect", "verticalScrollbar", "Scrollbar Vertical"),
        ("ScrollView", "Scrollbar Horizontal", "Scrollbar", "targetGraphic", "Scrollbar Horizontal/Sliding Area/Handle"),
        ("ScrollView", "Scrollbar Horizontal", "Scrollbar", "handleRect", "Scrollbar Horizontal/Sliding Area/Handle"),
        ("ScrollView", "Scrollbar Vertical", "Scrollbar", "targetGraphic", "Scrollbar Vertical/Sliding Area/Handle"),
        ("ScrollView", "Scrollbar Vertical", "Scrollbar", "handleRect", "Scrollbar Vertical/Sliding Area/Handle"),
    ];

    private static string NameOf(SceneDocument document, EntityId id) => document.EntityInfo(id).Name;

    // 道筋の先のエンティティ。同じ名前の子が 2 つあれば落ちる。
    private static EntityId Descend(SceneDocument document, EntityId root, string path)
    {
        return path.Length == 0
            ? root
            : path.Split('/').Aggregate(root, (current, name) => document.Children(current).Single(child => NameOf(document, child) == name));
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

    private static EntityId? ReferenceOf(SceneDocument document, EntityId entity, string type, string field)
    {
        var text = document.Find(entity)!.FindComponent(type)!.Get(field)?["entity"]?.GetValue<string>();
        return text is not null && EntityId.TryParse(text, out var id) ? id : null;
    }

    private static void AssertReferences(SceneDocument document, EntityId item, string key)
    {
        foreach (var (_, from, type, field, target) in References.Where(reference => reference.Item == key))
        {
            Assert.Equal(Descend(document, item, target), ReferenceOf(document, Descend(document, item, from), type, field));
        }
    }

    // ID、親、コンポーネントの値を、エンティティの並びの順に並べたもの。
    private static List<string> Snapshot(IEnumerable<EntityData> entities)
    {
        return [.. entities.Select(entity => $"{entity.Id} < {entity.Parent}: " + string.Join(
            "; ", entity.Components.Select(c => $"{c.TypeName} {string.Join(",", Schema.FindComponent(c.TypeName)!.Fields.Select(f => f.Name + "=" + c.Get(f.Name)?.ToJsonString()))}")))];
    }

    [Fact]
    public void ScrollItemsHaveTheDecidedTree()
    {
        foreach (var key in Items)
        {
            var rig = Make();
            var id = rig.Create(key);
            var document = rig.Document;
            var (name, entities) = Trees[key];

            var canvas = Assert.Single(document.Entities(), entity => entity.FindComponent("Canvas") is not null).Id;
            Assert.Equal(canvas, document.Parent(id));
            Assert.Equal(key == "Scrollbar" ? 3 : 9, document.EntityCount - 1);
            Assert.Equal(entities.Length, document.EntityCount - 1);
            Assert.Equal(name, NameOf(document, id));

            foreach (var expected in entities)
            {
                var entity = document.Find(Descend(document, id, expected.Path))!;
                var rect = entity.FindComponent("RectTransform")!;
                Assert.Equal(expected.AnchorMin, Vec(rect, RectTransformView.AnchorMinField));
                Assert.Equal(expected.AnchorMax, Vec(rect, RectTransformView.AnchorMaxField));
                Assert.Equal(expected.Pivot, Vec(rect, RectTransformView.PivotField));
                Assert.Equal(Zero, Vec(rect, RectTransformView.AnchoredPositionField));
                Assert.Equal(expected.Size, Vec(rect, RectTransformView.SizeDeltaField));
                Assert.Equal([.. Plain, .. expected.Extra], entity.Components.Select(c => c.TypeName));
                if (expected.Direction is { } direction)
                {
                    Assert.Equal(direction, entity.FindComponent("Scrollbar")!.Get("direction")!.GetValue<string>());
                }
                if (entity.FindComponent("Image") is { } image)
                {
                    Assert.True(JsonNode.DeepEquals(BuiltinAssets.RoundedRect.ToJson(), image.Get("sprite")), $"sprite: {image.Get("sprite")}");
                    Assert.Equal("Sliced", image.Get("type")!.GetValue<string>());
                    foreach (var border in new[] { "borderLeft", "borderBottom", "borderRight", "borderTop" })
                    {
                        Assert.Equal(10f, Number(image.Get(border)));
                    }
                    var color = image.Get("color")!.AsArray();
                    Assert.Equal(4, color.Count);
                    float[] wanted = [1f, 1f, 1f, expected.Alpha];
                    for (var channel = 0; channel < 4; ++channel)
                    {
                        Assert.InRange(Number(color[channel]), wanted[channel] - 0.000001f, wanted[channel] + 0.000001f);
                    }
                }
            }
        }
    }

    [Fact]
    public void ScrollItemsIgnoreThePivot()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var camera = new ViewCameraState();
        camera.Attach(new RuntimeEventRouter(channel));
        channel.RaiseMessage(ViewCameraStateTests.Event(new Vector3(7, 8, 9), ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));
        var rig = Make(new PlacementService(camera));

        foreach (var key in Items)
        {
            rig.Selection.Set([], null);
            rig.Create(key);
        }

        Assert.Equal(1 + 3 + 9, rig.Document.EntityCount);
        foreach (var entity in rig.Document.Entities())
        {
            Assert.Equal(Vector3.Zero, new TransformView(entity.FindComponent("Transform")!).LocalPosition);
        }
    }

    [Fact]
    public void ReferencesPointAtTheCreatedChildren()
    {
        foreach (var key in Items)
        {
            var rig = Make();
            var id = rig.Create(key);

            AssertReferences(rig.Document, id, key);
        }
    }

    [Fact]
    public void UndoRemovesAllAndRedoRestoresTheGuids()
    {
        foreach (var key in Items)
        {
            var rig = Make();
            var id = rig.Create(key);
            var before = Snapshot(rig.Document.Entities());
            Assert.Equal(1, rig.Stack.UndoCount);

            rig.Stack.Undo();
            Assert.Equal(0, rig.Document.EntityCount);

            rig.Stack.Redo();
            Assert.Equal(before, Snapshot(rig.Document.Entities()));
            AssertReferences(rig.Document, id, key);
        }
    }

    [Fact]
    public void CreatedScrollViewSurvivesSaveAndLoad()
    {
        var rig = Make();
        var id = rig.Create("ScrollView");

        var loaded = new SceneDocument();
        loaded.ReplaceAll(SceneYaml.Read(SceneYaml.Write(rig.Document, Schema), Schema));

        Assert.Equal(1 + 9, loaded.EntityCount);
        Assert.Equal(rig.Document.Entities().Select(e => (e.Id, e.Parent)), loaded.Entities().Select(e => (e.Id, e.Parent)));
        foreach (var expected in rig.Document.Entities())
        {
            var actual = loaded.Find(expected.Id)!;
            Assert.Equal(expected.Components.Select(c => c.TypeName).Order(), actual.Components.Select(c => c.TypeName).Order());
            foreach (var component in expected.Components)
            {
                foreach (var field in Schema.FindComponent(component.TypeName)!.Fields)
                {
                    Assert.Equal(AsFloats(component.Get(field.Name)), AsFloats(actual.FindComponent(component.TypeName)!.Get(field.Name)));
                }
            }
        }
        AssertReferences(loaded, id, "ScrollView");
    }
}
