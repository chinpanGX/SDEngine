using System.ComponentModel;
using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Rect Transform の Inspector のうち、並べる部品が決める値: 欄を止める、ランタイムの値を出す、書かない、親の大きさ。
public partial class RectTransformEditorViewModelTests
{
    private const string VerticalGroup = "VerticalLayoutGroup";
    private const string Fitter = "ContentSizeFitter";
    private const string Preferred = "PreferredSize";

    private sealed record DrivenHarness(
        SceneDocument Scene, UndoStack Undo, EntityData Parent, EntityData Child, UiDrivenRectStore Store,
        RectTransformEditorViewModel Editor)
    {
        public RectTransformValues Values => Scene.RectValues(Child.Id);

        public VectorComponentViewModel PosX => Field(Editor.Horizontal, "Pos X");

        public VectorComponentViewModel PosY => Field(Editor.Vertical, "Pos Y");

        public VectorComponentViewModel Width => Field(Editor.Horizontal, "Width");

        public VectorComponentViewModel Height => Field(Editor.Vertical, "Height");

        public void Send(Vector2 position, Vector2 size, Vector2? parent = null, EntityId? entity = null)
        {
            SendRect(Store, entity ?? Child.Id, position, size, parent ?? new Vector2(400, 200));
        }

        public void Set(EntityId entity, string type, string field, JsonNode? value)
        {
            Undo.Execute(SetFieldsCommand.Create(Scene, entity, type, [(field, value)]));
        }
    }

    private static void SendRect(UiDrivenRectStore store, EntityId entity, Vector2 position, Vector2 size, Vector2 parent)
    {
        store.Apply(new UiDrivenRect
        {
            Entity = entity.ToString(), AnchoredPosition = RectTransformFixture.Vec(position.X, position.Y),
            SizeDelta = RectTransformFixture.Vec(size.X, size.Y), ParentSize = RectTransformFixture.Vec(parent.X, parent.Y),
        });
    }

    private static ComponentData Group(bool width = false, bool height = false)
    {
        return RectTransformFixture.Component(
            VerticalGroup, ("childControlWidth", JsonValue.Create(width)), ("childControlHeight", JsonValue.Create(height)));
    }

    private static ComponentData Fit(string horizontal = "Unconstrained", string vertical = "Unconstrained")
    {
        return RectTransformFixture.Component(
            Fitter, ("horizontalFit", JsonValue.Create(horizontal)), ("verticalFit", JsonValue.Create(vertical)));
    }

    private static RectTransformEditorViewModel DrivenEditorOf(SceneDocument scene, EntityData entity, UndoStack undo, UiDrivenRectStore store)
    {
        var context = new ComponentEditContext(scene, entity.Id, undo, null, UiScreenSize: () => Screen, UiDrivenRects: store);
        return new RectTransformEditorViewModel(scene.Find(entity.Id)!.FindComponent(Rect)!, context);
    }

    // 根の Canvas の子に親、その子に、選んでいる子を置く。
    private static DrivenHarness CreateDriven(ComponentData[] parentParts, ComponentData? rect = null, params ComponentData[] childParts)
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var store = new UiDrivenRectStore();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var parent = scene.AddUi("Parent", canvas.Id, [RectTransformFixture.Rect(), .. parentParts]);
        var child = scene.AddUi("Child", parent.Id, [rect ?? RectTransformFixture.Rect(), .. childParts]);
        return new DrivenHarness(scene, undo, parent, child, store, DrivenEditorOf(scene, child, undo, store));
    }

    // Canvas > Content（縦の Layout Group、Control Child Size は両方真）> Item（既定値）> Text（親いっぱい、左右 20 ずつ空ける）> C（既定値）。
    private static (SceneDocument Scene, UndoStack Undo, UiDrivenRectStore Store, EntityData Content, EntityData Text, EntityData Inner) Nested()
    {
        var scene = new SceneDocument();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var content = scene.AddUi("Content", canvas.Id, RectTransformFixture.Rect(), Group(width: true, height: true));
        var item = scene.AddUi("Item", content.Id, RectTransformFixture.Rect());
        var text = scene.AddUi("Text", item.Id, RectTransformFixture.Rect(
            anchorMin: Vector2.Zero, anchorMax: Vector2.One, sizeDelta: new Vector2(-40, 0)));
        var inner = scene.AddUi("C", text.Id, RectTransformFixture.Rect());
        return (scene, new UndoStack(), new UiDrivenRectStore(), content, text, inner);
    }

    private static int CountValueChanges(IEnumerable<VectorComponentViewModel> fields, Action action)
    {
        var count = 0;
        void Handler(object? sender, PropertyChangedEventArgs e)
        {
            if (e.PropertyName == nameof(VectorComponentViewModel.Value))
            {
                count++;
            }
        }
        var sources = fields.ToList();
        sources.ForEach(field => field.PropertyChanged += Handler);
        action();
        sources.ForEach(field => field.PropertyChanged -= Handler);
        return count;
    }

    private static void AssertPositionAndWidthStopped(DrivenHarness h, bool stopped)
    {
        Assert.Equal(!stopped, h.PosX.IsEnabled);
        Assert.Equal(!stopped, h.PosY.IsEnabled);
        Assert.Equal(!stopped, h.Width.IsEnabled);
        Assert.True(h.Height.IsEnabled);
    }

    [Fact]
    public void OnlyDrivenFieldsAreDisabled()
    {
        var h = CreateDriven([Group(width: true)]);

        AssertPositionAndWidthStopped(h, stopped: true);
        Assert.True(h.Editor.Horizontal.IsEnabled);
        Assert.True(h.Editor.Vertical.IsEnabled);
        Assert.True(h.Editor.Pivot.IsEnabled);
        Assert.True(h.Editor.Pivot.X.IsEnabled);
        Assert.True(h.Editor.Pivot.Y.IsEnabled);
        Assert.False(h.Editor.Preset.IsEnabled);
        Assert.False(h.Editor.AnchorMin.IsEnabled);
        Assert.False(h.Editor.AnchorMax.IsEnabled);
    }

    [Fact]
    public void IgnoreLayoutEnablesTheFields()
    {
        var h = CreateDriven(
            [Group(width: true)], RectTransformFixture.Rect(anchoredPosition: new Vector2(7, 9)), RectTransformFixture.Component("LayoutElement"));
        h.Send(new Vector2(35, -40), new Vector2(100, 100));
        Assert.Equal(35, h.PosX.Value);

        h.Set(h.Child.Id, "LayoutElement", "ignoreLayout", JsonValue.Create(true));

        AssertPositionAndWidthStopped(h, stopped: false);
        Assert.True(h.Editor.Preset.IsEnabled);
        Assert.True(h.Editor.AnchorMin.IsEnabled);
        Assert.Equal(new Vector2(7, 9), new Vector2(h.PosX.Value, h.PosY.Value));
        Assert.Equal(Half, new Vector2(h.Editor.AnchorMin.X.Value, h.Editor.AnchorMin.Y.Value));
        Assert.Equal(Half, new Vector2(h.Editor.AnchorMax.X.Value, h.Editor.AnchorMax.Y.Value));

        h.Undo.Undo();

        AssertPositionAndWidthStopped(h, stopped: true);
        Assert.Equal(new Vector2(35, -40), new Vector2(h.PosX.Value, h.PosY.Value));
    }

    [Fact]
    public void DrivenFieldsShowTheRuntimeValues()
    {
        var h = CreateDriven(
            [Group(width: true)], RectTransformFixture.Rect(anchoredPosition: new Vector2(7, 9), sizeDelta: new Vector2(50, 20)));
        var saved = h.Values;

        h.Send(new Vector2(195, -40), new Vector2(370, 20));

        Assert.Equal(195, h.PosX.Value);
        Assert.Equal(-40, h.PosY.Value);
        Assert.Equal(370, h.Width.Value);
        Assert.Equal(20, h.Height.Value);
        Assert.Equal(new Vector2(0, 1), new Vector2(h.Editor.AnchorMin.X.Value, h.Editor.AnchorMin.Y.Value));
        Assert.Equal(new Vector2(0, 1), new Vector2(h.Editor.AnchorMax.X.Value, h.Editor.AnchorMax.Y.Value));
        Assert.Equal(saved, h.Values);
        Assert.Equal(0, h.Undo.UndoCount);
    }

    [Fact]
    public void StretchedFitterShowsTheRuntimeOffsets()
    {
        var h = CreateDriven(
            [], RectTransformFixture.Rect(anchorMin: new Vector2(0, 0.5f), anchorMax: new Vector2(1, 0.5f), sizeDelta: Vector2.Zero),
            Fit(horizontal: Preferred));

        h.Send(Vector2.Zero, new Vector2(-80, 0));

        var left = Field(h.Editor.Horizontal, "Left");
        var right = Field(h.Editor.Horizontal, "Right");
        Assert.Equal(40, left.Value);
        Assert.Equal(40, right.Value);
        Assert.False(left.IsEnabled);
        Assert.False(right.IsEnabled);
        Assert.True(h.PosY.IsEnabled);
    }

    [Fact]
    public void SavedValuesAreShownBeforeTheFirstMessage()
    {
        var h = CreateDriven([Group()], RectTransformFixture.Rect(anchoredPosition: new Vector2(7, 9)));

        Assert.False(h.PosX.IsEnabled);
        Assert.Equal(new Vector2(7, 9), new Vector2(h.PosX.Value, h.PosY.Value));

        h.Send(new Vector2(99, 98), new Vector2(97, 96), entity: h.Parent.Id);

        Assert.False(h.PosX.IsEnabled);
        Assert.Equal(new Vector2(7, 9), new Vector2(h.PosX.Value, h.PosY.Value));
        Assert.Equal(100, h.Width.Value);
    }

    [Fact]
    public void RuntimeValuesNotifyOnlyTheDisabledFields()
    {
        var h = CreateDriven([Group(width: true)]);
        void Send() => h.Send(new Vector2(195, -40), new Vector2(370, 20));

        Assert.Equal(1, CountValueChanges([h.PosX], Send));
        Assert.Equal(1, CountValueChanges([h.PosY], Send));
        Assert.Equal(1, CountValueChanges([h.Width], Send));
        Assert.Equal(0, CountValueChanges([h.Height, h.Editor.Pivot.X, h.Editor.Pivot.Y], Send));
    }

    [Fact]
    public void PivotEditUsesTheRuntimeSize()
    {
        var h = CreateDriven([], RectTransformFixture.Rect(sizeDelta: new Vector2(100, 20)), Fit(vertical: Preferred));
        h.Send(Vector2.Zero, new Vector2(100, 100));

        h.Editor.Pivot.Y.Commit(0);

        Assert.Equal(new Vector2(0.5f, 0), h.Values.Pivot);
        AssertNear(new Vector2(0, -50), h.Values.AnchoredPosition);
        Assert.Equal(new Vector2(100, 20), h.Values.SizeDelta);
    }

    [Fact]
    public void StretchedAnchorsStillShowPositionAndSize()
    {
        var h = CreateDriven([Group()], RectTransformFixture.Rect(anchorMin: Vector2.Zero, anchorMax: Vector2.One));

        Assert.Equal(["Pos X", "Width"], h.Editor.Horizontal.Components.Select(component => component.Label));
        Assert.Equal(["Pos Y", "Height"], h.Editor.Vertical.Components.Select(component => component.Label));
    }

    [Fact]
    public void DrivenFieldsAreNotWritten()
    {
        var h = CreateDriven([Group(width: true)]);
        h.Send(new Vector2(195, -40), new Vector2(370, 20));
        var saved = h.Values;

        h.PosX.Commit(50);
        h.PosY.Commit(5);
        h.Width.Commit(300);

        Assert.Equal(saved, h.Values);
        Assert.Equal(0, h.Undo.UndoCount);

        // 決められない欄は書ける。このときも、ランタイムの値はデータに入らない。
        h.Height.Commit(33);

        Assert.Equal(saved with { SizeDelta = new Vector2(100, 33) }, h.Values);
        Assert.Equal(1, h.Undo.UndoCount);
    }

    [Fact]
    public void DrivenTextNamesTheComponents()
    {
        var h = CreateDriven([Group()], null, Fit(vertical: Preferred));
        var rows = h.Editor.Rows.ToArray();

        Assert.Same(h.Editor.Driven, rows[^1]);
        Assert.True(h.Editor.Driven.IsVisible);
        Assert.Equal("Driven by Vertical Layout Group, Content Size Fitter", h.Editor.Driven.Text);
        Assert.Equal("Inspector.RectTransform.Driven", h.Editor.Driven.AutomationId);

        h.Scene.SetFields(h.Parent.Id, VerticalGroup, [("enabled", JsonValue.Create(false))]);
        h.Scene.SetFields(h.Child.Id, Fitter, [("enabled", JsonValue.Create(false))]);

        Assert.False(h.Editor.Driven.IsVisible);
        Assert.Equal("", h.Editor.Driven.Text);
        Assert.Equal(rows, h.Editor.Rows);
    }

    [Fact]
    public void AnyChangeThatAffectsTheResultIsReevaluated()
    {
        var h = CreateDriven([Group(width: true)]);
        var other = h.Scene.AddUi("Other", h.Scene.Parent(h.Parent.Id), RectTransformFixture.Rect());

        h.Set(h.Parent.Id, VerticalGroup, "childControlWidth", JsonValue.Create(false));
        Assert.True(h.Width.IsEnabled);
        Assert.False(h.PosX.IsEnabled);
        Assert.False(h.PosY.IsEnabled);
        h.Undo.Undo();
        AssertPositionAndWidthStopped(h, stopped: true);

        h.Set(h.Parent.Id, VerticalGroup, "enabled", JsonValue.Create(false));
        AssertPositionAndWidthStopped(h, stopped: false);
        h.Undo.Undo();
        AssertPositionAndWidthStopped(h, stopped: true);

        // コンポーネントを消すコマンドは、ここでは使わない。同じ通知を、シーンに直接出す。
        var group = h.Scene.Find(h.Parent.Id)!.FindComponent(VerticalGroup)!;
        h.Scene.RemoveComponent(h.Parent.Id, VerticalGroup);
        AssertPositionAndWidthStopped(h, stopped: false);
        h.Scene.AddComponent(h.Parent.Id, group);
        AssertPositionAndWidthStopped(h, stopped: true);

        h.Undo.Execute(new ReparentCommand(h.Scene, h.Child.Id, other.Id, 0));
        AssertPositionAndWidthStopped(h, stopped: false);
        h.Undo.Undo();
        AssertPositionAndWidthStopped(h, stopped: true);

        h.Set(h.Child.Id, EntityInfoView.TypeName, "isActive", JsonValue.Create(false));
        AssertPositionAndWidthStopped(h, stopped: false);
        h.Undo.Undo();
        AssertPositionAndWidthStopped(h, stopped: true);
    }

    [Fact]
    public void UnrelatedChangesDoNotNotify()
    {
        var h = CreateDriven([Group(width: true)]);
        var fields = h.Editor.Horizontal.Components.Concat(h.Editor.Vertical.Components)
            .Concat([h.Editor.Pivot.X, h.Editor.Pivot.Y, h.Editor.AnchorMin.X, h.Editor.AnchorMax.Y]);

        var count = CountValueChanges(
            fields, () => h.Scene.SetFields(h.Parent.Id, EntityInfoView.TypeName, [("name", JsonValue.Create("Renamed"))]));

        Assert.Equal("Renamed", h.Scene.EntityInfo(h.Parent.Id).Name);
        Assert.Equal(0, count);
    }

    [Fact]
    public void PresetUsesTheRuntimeParentSize()
    {
        var (scene, undo, store, _, text, _) = Nested();
        using var editor = DrivenEditorOf(scene, text, undo, store);
        SendRect(store, text.Id, Vector2.Zero, new Vector2(-40, 0), new Vector2(560, 60));

        Assert.All(editor.Horizontal.Components.Concat(editor.Vertical.Components), field => Assert.True(field.IsEnabled));
        Assert.True(editor.Preset.IsEnabled);
        Assert.True(editor.AnchorMin.IsEnabled);
        Assert.False(editor.Driven.IsVisible);

        editor.SelectPreset(Preset("TopLeft"), false);

        var values = scene.RectValues(text.Id);
        Assert.Equal(new Vector2(0, 1), values.AnchorMin);
        Assert.Equal(new Vector2(0, 1), values.AnchorMax);
        AssertNear(new Vector2(280, -30), values.AnchoredPosition);
        AssertNear(new Vector2(520, 60), values.SizeDelta);
        Assert.Equal(1, undo.UndoCount);
    }

    [Fact]
    public void PresetFollowsADrivenGrandparent()
    {
        var (scene, undo, store, _, _, inner) = Nested();
        using var editor = DrivenEditorOf(scene, inner, undo, store);
        SendRect(store, inner.Id, Vector2.Zero, new Vector2(100, 100), new Vector2(520, 60));

        editor.SelectPreset(Preset("TopLeft"), false);

        AssertNear(new Vector2(260, -30), scene.RectValues(inner.Id).AnchoredPosition);
        AssertNear(new Vector2(100, 100), scene.RectValues(inner.Id).SizeDelta);
    }

    [Fact]
    public void SavedParentSizeIsUsedWhenItIsNotDriven()
    {
        foreach (var sendThenDisable in new[] { false, true })
        {
            var (scene, undo, store, content, text, _) = Nested();
            using var editor = DrivenEditorOf(scene, text, undo, store);
            if (sendThenDisable)
            {
                SendRect(store, text.Id, Vector2.Zero, new Vector2(-40, 0), new Vector2(560, 60));
                scene.SetFields(content.Id, VerticalGroup, [("enabled", JsonValue.Create(false))]);
            }

            editor.SelectPreset(Preset("TopLeft"), false);

            AssertNear(new Vector2(50, -50), scene.RectValues(text.Id).AnchoredPosition);
            AssertNear(new Vector2(60, 100), scene.RectValues(text.Id).SizeDelta);
        }
    }
}
