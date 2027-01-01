using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>打っている途中の欄は、値が届いても文字を書き換えない（<see cref="TextTyping"/>）。</summary>
public sealed class TextTypingTests
{
    private const string PositionX = "Inspector.Transform.localPosition.X";
    private const string PositionY = "Inspector.Transform.localPosition.Y";
    private const string FieldOfView = "Inspector.Camera.fieldOfView";
    private const string NameBox = "Inspector_Name";
    private const string TextBoxId = "Inspector.Text.text";

    private sealed record Rig(InspectorPanel Panel, SceneDocument Scene, EntityId Id, UndoStack Undo)
    {
        public TextBox Box(string automationId)
        {
            return Assert.Single(Descendants<TextBox>(Panel), box => AutomationProperties.GetAutomationId(box) == automationId);
        }

        public JsonNode? Stored(string type, string field)
        {
            return Scene.Find(Id)!.FindComponent(type)!.Get(field);
        }

        /// <summary>ランタイムから届いた値の代わりに、データを外から書き換える。欄への知らせは同じ道を通る。</summary>
        public void Arrive(string type, string field, JsonNode value)
        {
            Scene.SetFields(Id, type, [(field, value)]);
        }
    }

    private static void Host(Action<Rig> check)
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var scene = new SceneDocument();
        var entity = scene.CreateEntity(
            EntityId.NewId(), null, 0,
            [
                ComponentData.CreateDefault(schema, EntityInfoView.TypeName), ComponentData.CreateDefault(schema, "Transform"),
                ComponentData.CreateDefault(schema, "Camera"), ComponentData.CreateDefault(schema, "Text"),
            ]);
        var selection = new SelectionService();
        var undo = new UndoStack();
        using var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };
        ThemeInputPartsTests.Host(panel, _ => check(new Rig(panel, scene, entity.Id, undo)));
    }

    [Theory]
    [InlineData(PositionX)]
    [InlineData(FieldOfView)]
    public void TypedText_SurvivesAnArrivedValue(string automationId) => StaTest.Run(() => Host(rig =>
    {
        var box = rig.Box(automationId);
        box.Focus();
        box.Text = "78";

        Arrive(rig, automationId, 5f);

        Assert.Equal("78", box.Text);
        Assert.Equal(0, rig.Undo.UndoCount);

        rig.Box(PositionY).Focus();

        Assert.Equal("78", box.Text);
        Assert.Equal(78f, Shown(rig, automationId));
        Assert.Equal(1, rig.Undo.UndoCount);
    }));

    [Fact]
    public void InvalidText_ShowsTheArrivedValueAfterLeaving() => StaTest.Run(() => Host(rig =>
    {
        var box = rig.Box(PositionX);
        box.Focus();
        box.Text = "abc";

        Arrive(rig, PositionX, 5f);
        Assert.Equal("abc", box.Text);
        rig.Box(PositionY).Focus();

        Assert.Equal("5", box.Text);
        Assert.Equal(0, rig.Undo.UndoCount);
    }));

    [Theory]
    [InlineData(NameBox, false)]
    [InlineData(NameBox, true)]
    [InlineData(TextBoxId, false)]
    [InlineData(TextBoxId, true)]
    public void TypedName_SurvivesAnArrivedValue(string automationId, bool arrivesAtTheField) => StaTest.Run(() => Host(rig =>
    {
        var (type, field) = automationId == NameBox ? (EntityInfoView.TypeName, "name") : ("Text", "text");
        var box = rig.Box(automationId);
        box.Focus();
        box.Text = "abc";

        if (arrivesAtTheField)
        {
            rig.Arrive(type, field, JsonValue.Create("arrived"));
        }
        else
        {
            Arrive(rig, PositionX, 5f);
        }

        Assert.Equal("abc", box.Text);
        Assert.Equal(0, rig.Undo.UndoCount);

        rig.Box(PositionY).Focus();

        Assert.Equal("abc", box.Text);
        Assert.Equal("abc", rig.Stored(type, field)!.GetValue<string>());
        Assert.Equal(1, rig.Undo.UndoCount);
    }));

    [Fact]
    public void ArrivedValue_ChangesTheTextWhenNotTyping() => StaTest.Run(() => Host(rig =>
    {
        var box = rig.Box(PositionX);

        Arrive(rig, PositionX, 5f);

        Assert.Equal("5", box.Text);
    }));

    private static void Arrive(Rig rig, string automationId, float value)
    {
        if (automationId == FieldOfView)
        {
            rig.Arrive("Camera", "fieldOfView", JsonValue.Create(value));
        }
        else
        {
            rig.Arrive("Transform", "localPosition", new JsonArray(value, 0, 0));
        }
    }

    private static float Shown(Rig rig, string automationId)
    {
        // 数の入れ物の型（float か double）は、書いた道で変わる。文字にしてから読む。
        var node = automationId == FieldOfView ? rig.Stored("Camera", "fieldOfView")! : rig.Stored("Transform", "localPosition")![0]!;
        return float.Parse(node.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
    }

    private static IEnumerable<T> Descendants<T>(DependencyObject root) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var inner in Descendants<T>(child))
            {
                yield return inner;
            }
        }
    }
}
