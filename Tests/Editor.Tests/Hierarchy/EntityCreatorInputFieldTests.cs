using System.Globalization;
using System.Numerics;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Input Field の作成: 親子の組、作った子への参照、使う Canvas、1 回の Undo、保存。</summary>
public sealed class EntityCreatorInputFieldTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();
    private static readonly Vector2 Zero = Vector2.Zero;
    private static readonly Vector2 One = Vector2.One;
    private static readonly Vector2 Half = new(0.5f, 0.5f);

    // 参照の欄と、指す先の子の名前（"" は項目自身）。
    private static readonly (string Field, string Target)[] References =
        [("targetGraphic", ""), ("textComponent", "Text"), ("placeholder", "Placeholder")];

    private sealed record Rig(
        CreateMenuViewModel Menu, SceneDocument Document, IReadOnlyDictionary<string, EntityId> Ids, UndoStack Stack, SelectionService Selection)
    {
        public EntityId Create() => Menu.Create(EntityTemplates.Get("InputField"), null);
    }

    private static Rig Make(string tree = "")
    {
        var (document, ids) = TestScenes.Tree(tree);
        var stack = new UndoStack();
        var selection = new SelectionService();
        return new Rig(new CreateMenuViewModel(document, selection, stack, Schema), document, ids, stack, selection);
    }

    private static string NameOf(SceneDocument document, EntityId id) => document.EntityInfo(id).Name;

    private static EntityId Target(SceneDocument document, EntityId root, string name)
    {
        return name.Length == 0 ? root : document.Children(root).Single(child => NameOf(document, child) == name);
    }

    private static EntityId? ReferenceOf(SceneDocument document, EntityId id, string field)
    {
        var text = document.Find(id)!.FindComponent("InputField")!.Get(field)?["entity"]?.GetValue<string>();
        return text is not null && EntityId.TryParse(text, out var target) ? target : null;
    }

    private static float Number(JsonNode? node) => float.Parse(node!.ToJsonString(), CultureInfo.InvariantCulture);

    private static void AssertRect(EntityData entity, Vector2 anchorMin, Vector2 anchorMax, Vector2 position, Vector2 size)
    {
        var rect = entity.FindComponent("RectTransform")!;
        Vector2 Vec(string field) => new(Number(rect.Get(field)![0]), Number(rect.Get(field)![1]));
        Assert.Equal(anchorMin, Vec(RectTransformView.AnchorMinField));
        Assert.Equal(anchorMax, Vec(RectTransformView.AnchorMaxField));
        Assert.Equal(position, Vec(RectTransformView.AnchoredPositionField));
        Assert.Equal(size, Vec(RectTransformView.SizeDeltaField));
    }

    private static void AssertColor(float gray, float alpha, JsonNode? color)
    {
        Assert.Equal([gray, gray, gray, alpha], color!.AsArray().Select(Number));
    }

    // 値の JSON。小数は float に丸める（型情報の既定値と読み直した値では、同じ float でも桁数が違う）。
    private static string AsFloats(JsonNode? node)
    {
        return Regex.Replace(
            node?.ToJsonString() ?? "null", @"-?\d+\.\d+([eE][-+]?\d+)?",
            match => ((float)double.Parse(match.Value, CultureInfo.InvariantCulture)).ToString("R", CultureInfo.InvariantCulture));
    }

    // ID、親、コンポーネントの値を、エンティティの並びの順に並べたもの。
    private static List<string> Snapshot(SceneDocument document)
    {
        return [.. document.Entities().Select(entity => $"{entity.Id} < {entity.Parent}: " + string.Join(
            "; ", entity.Components.OrderBy(c => c.TypeName, StringComparer.Ordinal).Select(c =>
                $"{c.TypeName} {string.Join(",", Schema.FindComponent(c.TypeName)!.Fields.Select(f => f.Name + "=" + AsFloats(c.Get(f.Name))))}")))];
    }

    [Fact]
    public void InputFieldHasTheDecidedTree()
    {
        var rig = Make();
        var id = rig.Create();
        var document = rig.Document;

        var canvas = Assert.Single(document.Entities(), entity => entity.FindComponent("Canvas") is not null).Id;
        Assert.Equal(canvas, document.Parent(id));
        Assert.Equal(1 + 3, document.EntityCount);
        Assert.Equal("Input Field", NameOf(document, id));
        var root = document.Find(id)!;
        Assert.Equal(["EntityInfo", "Transform", "RectTransform", "Image", "InputField"], root.Components.Select(c => c.TypeName));
        AssertRect(root, Half, Half, Zero, new(160, 30));

        var image = root.FindComponent("Image")!;
        AssertColor(1f, 1f, image.Get("color"));
        Assert.True(JsonNode.DeepEquals(BuiltinAssets.RoundedRect.ToJson(), image.Get("sprite")), $"sprite: {image.Get("sprite")}");
        Assert.Equal("Sliced", image.Get("type")!.GetValue<string>());
        foreach (var border in new[] { "borderLeft", "borderBottom", "borderRight", "borderTop" })
        {
            Assert.Equal(10f, Number(image.Get(border)));
        }

        // 後の子が手前に描かれるので、並びの順も決めた形に含む。
        Assert.Equal(["Placeholder", "Text"], document.Children(id).Select(child => NameOf(document, child)));
        foreach (var (name, content, alpha) in new[] { ("Placeholder", "Enter text...", 0.5f), ("Text", "", 1f) })
        {
            var entity = document.Find(Target(document, id, name))!;
            Assert.Equal(["EntityInfo", "Transform", "RectTransform", "Text"], entity.Components.Select(c => c.TypeName));
            AssertRect(entity, Zero, One, Zero, new(-20, -6));
            var text = entity.FindComponent("Text")!;
            Assert.Equal(content, text.Get("text")!.GetValue<string>());
            AssertColor(0.031896f, alpha, text.Get("color"));
            Assert.Equal("Left", text.Get("horizontalAlignment")!.GetValue<string>());
            Assert.Equal("Middle", text.Get("verticalAlignment")!.GetValue<string>());
        }
    }

    [Fact]
    public void ReferencesPointAtTheCreatedChildren()
    {
        var rig = Make();
        var id = rig.Create();

        foreach (var (field, target) in References)
        {
            Assert.Equal(Target(rig.Document, id, target), ReferenceOf(rig.Document, id, field));
        }
    }

    [Fact]
    public void TwoInputFieldsDoNotShareReferences()
    {
        var rig = Make();
        var first = rig.Create();
        rig.Selection.Set([], null);
        var second = rig.Create();

        Assert.Equal(rig.Document.Parent(first), rig.Document.Parent(second));
        foreach (var (field, target) in References)
        {
            Assert.Equal(Target(rig.Document, first, target), ReferenceOf(rig.Document, first, field));
            Assert.Equal(Target(rig.Document, second, target), ReferenceOf(rig.Document, second, field));
        }
    }

    [Fact]
    public void ExistingCanvasIsUsed()
    {
        foreach (var (selected, parent) in new (string?, string)[] { ("Icon", "Icon"), (null, "Hud") })
        {
            var rig = Make("Hud[Canvas],Menu[Canvas](Panel(Icon))");
            if (selected is not null)
            {
                rig.Selection.Set([rig.Ids[selected]], rig.Ids[selected]);
            }

            var id = rig.Create();

            Assert.Equal(rig.Ids[parent], rig.Document.Parent(id));
            Assert.Equal(2, rig.Document.Entities().Count(entity => entity.FindComponent("Canvas") is not null));
        }
    }

    [Fact]
    public void UndoRemovesAllAndRedoRestoresTheGuids()
    {
        var rig = Make();
        rig.Create();
        var before = Snapshot(rig.Document);
        Assert.Equal(1, rig.Stack.UndoCount);

        rig.Stack.Undo();
        Assert.Equal(0, rig.Document.EntityCount);

        rig.Stack.Redo();
        Assert.Equal(before, Snapshot(rig.Document));
    }

    [Fact]
    public void CreatedInputFieldSurvivesSaveAndLoad()
    {
        var rig = Make();
        var id = rig.Create();

        var loaded = new SceneDocument();
        loaded.ReplaceAll(SceneYaml.Read(SceneYaml.Write(rig.Document, Schema), Schema));

        Assert.Equal(Snapshot(rig.Document), Snapshot(loaded));
        foreach (var (field, target) in References)
        {
            Assert.Equal(Target(loaded, id, target), ReferenceOf(loaded, id, field));
        }
    }
}
