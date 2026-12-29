using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

// Rect Transform の Inspector: 行の切り替え、四角を保つ編集、Undo の単位、Prefab の上書き、根の Canvas、画面の大きさ。
public partial class RectTransformEditorViewModelTests
{
    private const string Rect = RectTransformView.TypeName;
    private const string Id = "Inspector.RectTransform";

    private static readonly Vector2 Screen = new(800, 600);
    private static readonly Vector2 Half = new(0.5f, 0.5f);

    private sealed record Harness(SceneDocument Scene, UndoStack Undo, EntityData Entity, RectTransformEditorViewModel Editor)
    {
        public RectTransformValues Values => Scene.RectValues(Entity.Id);
    }

    // Canvas Scaler の無い Canvas の子に、Rect Transform を置く。画面は 800×600。
    private static Harness Create(ComponentData? rect = null, PlayValueStore? playValues = null)
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var entity = scene.AddUi("Box", canvas.Id, rect ?? RectTransformFixture.Rect());
        return new Harness(scene, undo, entity, EditorOf(scene, entity, undo, playValues));
    }

    private static RectTransformEditorViewModel EditorOf(
        SceneDocument scene, EntityData entity, UndoStack undo, PlayValueStore? playValues = null)
    {
        var context = new ComponentEditContext(scene, entity.Id, undo, null, PlayValues: playValues, UiScreenSize: () => Screen);
        return new RectTransformEditorViewModel(scene.Find(entity.Id)!.FindComponent(Rect)!, context);
    }

    private static VectorComponentViewModel Field(TransformVectorRowViewModel row, string label)
    {
        return row.Components.Single(component => component.Label == label);
    }

    private static AnchorPreset Preset(string key)
    {
        return AnchorPresets.All.Single(preset => preset.Key == key);
    }

    private static T EditorIn<T>(InspectorViewModel inspector, string typeName) where T : class
    {
        return Assert.IsType<T>(inspector.Components.Single(component => component.TypeName == typeName).CustomEditor);
    }

    private static int CountChanges(System.ComponentModel.INotifyPropertyChanged source, string property, Action action)
    {
        var count = 0;
        void Handler(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
        {
            if (e.PropertyName == property)
            {
                count++;
            }
        }
        source.PropertyChanged += Handler;
        action();
        source.PropertyChanged -= Handler;
        return count;
    }

    private static void AssertNear(Vector2 expected, Vector2 actual)
    {
        Assert.Equal(expected.X, actual.X, 0.01f);
        Assert.Equal(expected.Y, actual.Y, 0.01f);
    }

    [Fact]
    public void PositionShowsOnlyZWithRectTransform()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.AddUi("Box", null, RectTransformFixture.Rect());
        using var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        var position = EditorIn<TransformEditorViewModel>(inspector, "Transform").Position;
        Assert.Equal(["Z"], position.Components.Select(component => component.Label));
        Assert.Equal("Inspector.Transform.localPosition.Z", Assert.Single(position.Components).AutomationId);

        scene.RemoveComponent(entity.Id, Rect);
        position = EditorIn<TransformEditorViewModel>(inspector, "Transform").Position;
        Assert.Equal(["X", "Y", "Z"], position.Components.Select(component => component.Label));

        scene.AddComponent(entity.Id, RectTransformFixture.Rect());
        position = EditorIn<TransformEditorViewModel>(inspector, "Transform").Position;
        Assert.Equal(["Z"], position.Components.Select(component => component.Label));
    }

    [Fact]
    public void RowsSwitchPerAxis()
    {
        var h = Create();
        var rows = h.Editor.Rows.ToArray();
        // 末尾は、値を決めている部品の名前の行（ラベルは無い）。
        Assert.Equal(
            ["Anchor Preset", "Horizontal", "Vertical", "Anchor Min", "Anchor Max", "Pivot", ""], rows.Select(row => row.Label));
        Assert.Equal(["Pos X", "Width"], h.Editor.Horizontal.Components.Select(component => component.Label));
        Assert.Equal($"{Id}.Horizontal", h.Editor.Horizontal.AutomationId);
        Assert.Equal($"{Id}.Vertical", h.Editor.Vertical.AutomationId);
        Assert.Equal($"{Id}.Preset", h.Editor.Preset.AutomationId);
        Assert.Equal([$"{Id}.anchorMin.X", $"{Id}.anchorMin.Y"], h.Editor.AnchorMin.Components.Select(component => component.AutomationId));
        Assert.Equal([$"{Id}.anchorMax.X", $"{Id}.anchorMax.Y"], h.Editor.AnchorMax.Components.Select(component => component.AutomationId));
        Assert.Equal([$"{Id}.pivot.X", $"{Id}.pivot.Y"], h.Editor.Pivot.Components.Select(component => component.AutomationId));
        Assert.Equal("Middle Center", h.Editor.Preset.PresetName);

        var vertical = 0;
        var horizontal = CountChanges(h.Editor.Horizontal, nameof(TransformVectorRowViewModel.Components), () =>
            vertical = CountChanges(h.Editor.Vertical, nameof(TransformVectorRowViewModel.Components), () =>
                h.Undo.Execute(SetFieldsCommand.Create(
                    h.Scene, h.Entity.Id, Rect, ("anchorMin", RectTransformFixture.Vec(0, 0.5f)),
                    ("anchorMax", RectTransformFixture.Vec(1, 0.5f))))));

        Assert.Equal(1, horizontal);
        Assert.Equal(0, vertical);
        Assert.Equal(["Left", "Right"], h.Editor.Horizontal.Components.Select(component => component.Label));
        Assert.Equal(
            [$"{Id}.Horizontal.Left", $"{Id}.Horizontal.Right"], h.Editor.Horizontal.Components.Select(component => component.AutomationId));
        Assert.Equal(["Pos Y", "Height"], h.Editor.Vertical.Components.Select(component => component.Label));
        Assert.Equal(
            [$"{Id}.Vertical.PosY", $"{Id}.Vertical.Height"], h.Editor.Vertical.Components.Select(component => component.AutomationId));
        Assert.Equal("Middle Stretch", h.Editor.Preset.PresetName);
        Assert.Equal(rows, h.Editor.Rows);

        h.Undo.Undo();

        Assert.Equal(
            [$"{Id}.Horizontal.PosX", $"{Id}.Horizontal.Width"], h.Editor.Horizontal.Components.Select(component => component.AutomationId));
        Assert.Equal(rows, h.Editor.Rows);

        h.Undo.Execute(SetFieldsCommand.Create(
            h.Scene, h.Entity.Id, Rect, ("anchorMin", RectTransformFixture.Vec(0.5f, 0)), ("anchorMax", RectTransformFixture.Vec(0.5f, 1))));
        Assert.Equal(
            [$"{Id}.Vertical.Top", $"{Id}.Vertical.Bottom"], h.Editor.Vertical.Components.Select(component => component.AutomationId));
        Assert.Equal("Stretch Center", h.Editor.Preset.PresetName);
        Assert.Equal("StretchCenter", h.Editor.Preset.Current?.Key);
        Assert.Equal("center / stretch", h.Editor.Preset.Summary);

        h.Undo.Execute(SetFieldsCommand.Create(h.Scene, h.Entity.Id, Rect, ("anchorMin", RectTransformFixture.Vec(0.5f, 0.25f))));
        Assert.Equal("Custom", h.Editor.Preset.PresetName);
        Assert.Null(h.Editor.Preset.Current);
        Assert.Equal("custom", h.Editor.Preset.Summary);
    }

    [Fact]
    public void SameModeKeepsTheComponents()
    {
        var h = Create();
        var components = h.Editor.Horizontal.Components;
        var shown = 0;

        var changes = CountChanges(h.Editor.Horizontal, nameof(TransformVectorRowViewModel.Components), () =>
            shown = CountChanges(Field(h.Editor.Horizontal, "Pos X"), nameof(VectorComponentViewModel.Value), () =>
                Field(h.Editor.Horizontal, "Pos X").Commit(5)));

        Assert.Equal(0, changes);
        Assert.True(shown > 0);
        Assert.Same(components, h.Editor.Horizontal.Components);
        Assert.Equal(5, h.Values.AnchoredPosition.X);
    }

    [Fact]
    public void EachOperationIsOneUndo()
    {
        var h = Create(RectTransformFixture.Rect(anchoredPosition: new Vector2(10, 20), sizeDelta: new Vector2(200, 100)));
        var start = h.Values;
        Action[] operations =
        [
            () => h.Editor.SelectPreset(Preset("TopLeft"), false),
            () => h.Editor.SelectPreset(Preset("BottomRight"), true),
            () => Field(h.Editor.Horizontal, "Width").Commit(150),
            () => h.Editor.SelectPreset(Preset("BottomStretch"), false),
            () => Field(h.Editor.Horizontal, "Left").Commit(40),
            () => Field(h.Editor.Pivot, "X").Commit(0),
        ];

        var expected = 0;
        foreach (var operation in operations)
        {
            var before = h.Values;
            operation();
            Assert.Equal(++expected, h.Undo.UndoCount);
            Assert.NotEqual(before, h.Values);
        }

        foreach (var unused in operations)
        {
            h.Undo.Undo();
        }
        Assert.Equal(start, h.Values);
    }

    [Fact]
    public void PresetsKeepTheRectOrAlignToTheParent()
    {
        var h = Create(RectTransformFixture.Rect(anchoredPosition: new Vector2(10, 20), sizeDelta: new Vector2(200, 100)));

        h.Editor.SelectPreset(Preset("TopLeft"), false);
        AssertNear(new Vector2(410, -280), h.Values.AnchoredPosition);
        AssertNear(new Vector2(200, 100), h.Values.SizeDelta);
        Assert.Equal(new Vector2(0, 1), h.Values.AnchorMin);

        h.Editor.SelectPreset(Preset("TopLeft"), true);
        AssertNear(new Vector2(100, -50), h.Values.AnchoredPosition);

        h.Editor.SelectPreset(Preset("StretchStretch"), true);
        Assert.Equal(Vector2.Zero, h.Values.AnchoredPosition);
        Assert.Equal(Vector2.Zero, h.Values.SizeDelta);
    }

    [Fact]
    public void OffsetsEditOnlyTheirAxis()
    {
        var h = Create(RectTransformFixture.Rect(anchoredPosition: new Vector2(10, 20), sizeDelta: new Vector2(200, 100)));
        h.Editor.SelectPreset(Preset("StretchStretch"), false);
        Assert.Equal(310, Field(h.Editor.Horizontal, "Left").Value, 0.01f);
        Assert.Equal(290, Field(h.Editor.Horizontal, "Right").Value, 0.01f);
        Assert.Equal(230, Field(h.Editor.Vertical, "Top").Value, 0.01f);
        Assert.Equal(270, Field(h.Editor.Vertical, "Bottom").Value, 0.01f);
        var vertical = (h.Values.AnchoredPosition.Y, h.Values.SizeDelta.Y);

        Field(h.Editor.Horizontal, "Right").Commit(280);

        Assert.Equal(15, h.Values.AnchoredPosition.X, 0.01f);
        Assert.Equal(-590, h.Values.SizeDelta.X, 0.01f);
        Assert.Equal(vertical, (h.Values.AnchoredPosition.Y, h.Values.SizeDelta.Y));

        Field(h.Editor.Vertical, "Top").Commit(220);
        Assert.Equal(25, h.Values.AnchoredPosition.Y, 0.01f);
        Assert.Equal(-490, h.Values.SizeDelta.Y, 0.01f);
    }

    [Fact]
    public void PivotUsesTheTransformOfTheEntity()
    {
        var h = Create(RectTransformFixture.Rect(anchoredPosition: new Vector2(10, 20), sizeDelta: new Vector2(200, 100)));
        var rotation = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, MathF.PI / 2);
        h.Scene.SetFields(h.Entity.Id, "Transform", [
            ("localRotation", new JsonArray((double)rotation.X, (double)rotation.Y, (double)rotation.Z, (double)rotation.W)),
            ("localScale", new JsonArray(2.0, 2.0, 2.0)),
        ]);

        Field(h.Editor.Pivot, "X").Commit(1);

        Assert.Equal(new Vector2(1, 0.5f), h.Values.Pivot);
        AssertNear(new Vector2(10, 220), h.Values.AnchoredPosition);
    }

    [Fact]
    public void NoChangeAddsNoUndo()
    {
        var h = Create();

        h.Editor.SelectPreset(Preset("MiddleCenter"), false);
        Field(h.Editor.Horizontal, "Pos X").Commit(0);

        Assert.Equal(0, h.Undo.UndoCount);
    }

    [Fact]
    public void AnchorMinStopsAtMax()
    {
        var h = Create(RectTransformFixture.Rect(anchorMin: new Vector2(0.2f, 0.5f)));
        var parent = UiParentSize.Compute(h.Scene, h.Entity.Id, Screen);
        Assert.Equal(Screen, parent);
        var start = h.Values;

        Field(h.Editor.AnchorMin, "X").Commit(0.8f);

        Assert.Equal(new Vector2(0.5f, 0.5f), h.Values.AnchorMin);
        Assert.Equal(Half, h.Values.AnchorMax);
        AssertNear(RectTransformMath.Min(start, parent), RectTransformMath.Min(h.Values, parent));
        AssertNear(RectTransformMath.Size(start, parent), RectTransformMath.Size(h.Values, parent));

        Field(h.Editor.AnchorMax, "Y").Commit(0.1f);
        Assert.Equal(Half, h.Values.AnchorMax);

        Field(h.Editor.AnchorMax, "Y").Commit(7);
        Assert.Equal(new Vector2(0.5f, 1), h.Values.AnchorMax);
        AssertNear(RectTransformMath.Min(start, parent), RectTransformMath.Min(h.Values, parent));
        AssertNear(RectTransformMath.Size(start, parent), RectTransformMath.Size(h.Values, parent));
    }

    [Fact]
    public void AnchorMinBelowZeroStopsAtZero()
    {
        var h = Create(RectTransformFixture.Rect(anchorMin: new Vector2(0.2f, 0.5f)));
        var parent = UiParentSize.Compute(h.Scene, h.Entity.Id, Screen);
        var start = h.Values;

        Field(h.Editor.AnchorMin, "X").Commit(-3);

        Assert.Equal(new Vector2(0, 0.5f), h.Values.AnchorMin);
        Assert.Equal(Half, h.Values.AnchorMax);
        Assert.Equal(1, h.Undo.UndoCount);
        AssertNear(RectTransformMath.Min(start, parent), RectTransformMath.Min(h.Values, parent));
        AssertNear(RectTransformMath.Size(start, parent), RectTransformMath.Size(h.Values, parent));
    }

    [Fact]
    public void PivotOutOfRangeStopsAtZeroAndOne()
    {
        var h = Create(RectTransformFixture.Rect(anchoredPosition: new Vector2(10, 20), sizeDelta: new Vector2(200, 100)));
        var parent = UiParentSize.Compute(h.Scene, h.Entity.Id, Screen);
        var start = h.Values;

        Field(h.Editor.Pivot, "X").Commit(-2);

        Assert.Equal(new Vector2(0, 0.5f), h.Values.Pivot);
        Assert.Equal(0, Field(h.Editor.Pivot, "X").Value);
        Assert.Equal(1, h.Undo.UndoCount);
        AssertNear(RectTransformMath.Min(start, parent), RectTransformMath.Min(h.Values, parent));
        AssertNear(RectTransformMath.Size(start, parent), RectTransformMath.Size(h.Values, parent));

        Field(h.Editor.Pivot, "Y").Commit(3);

        Assert.Equal(new Vector2(0, 1), h.Values.Pivot);
        Assert.Equal(1, Field(h.Editor.Pivot, "Y").Value);
        Assert.Equal(2, h.Undo.UndoCount);
        AssertNear(RectTransformMath.Min(start, parent), RectTransformMath.Min(h.Values, parent));
        AssertNear(RectTransformMath.Size(start, parent), RectTransformMath.Size(h.Values, parent));

        h.Undo.Undo();
        h.Undo.Undo();
        Assert.Equal(start, h.Values);
    }

    [Fact]
    public void InvalidNumberIsIgnored()
    {
        var h = Create();
        var start = h.Values;

        foreach (var value in new[] { float.NaN, float.PositiveInfinity, float.NegativeInfinity })
        {
            Field(h.Editor.Horizontal, "Pos X").Commit(value);
            Field(h.Editor.Horizontal, "Width").Commit(value);
            Field(h.Editor.AnchorMin, "X").Commit(value);
        }

        Assert.Equal(start, h.Values);
        Assert.Equal(0, h.Undo.UndoCount);
    }

    [Fact]
    public void PrefabOverrideOnlyForChangedFields()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect());
        var editor = EditorIn<RectTransformEditorViewModel>(ctx.InspectorFor("Box", ctx.ApplyRevert), Rect);
        Assert.False(editor.Horizontal.IsPrefabOverridden);

        Field(editor.Horizontal, "Width").Commit(150);

        Assert.Equal(["m_SizeDelta.x"], ctx.Instance("Box").Modifications.Select(modification => modification.PropertyPath));
        Assert.True(editor.Horizontal.IsPrefabOverridden);
        Assert.False(editor.Vertical.IsPrefabOverridden);
        Assert.False(editor.AnchorMin.IsPrefabOverridden);
    }

    [Fact]
    public void RevertingARowKeepsTheOtherAxis()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect());
        var inspector = ctx.InspectorFor("Box", ctx.ApplyRevert);
        var editor = EditorIn<RectTransformEditorViewModel>(inspector, Rect);
        Field(editor.Horizontal, "Pos X").Commit(5);
        Field(editor.Horizontal, "Width").Commit(150);
        Field(editor.Vertical, "Height").Commit(80);
        var count = ctx.Undo.UndoCount;
        var id = ctx.Entity("Box").Id;

        editor.Horizontal.RevertOverrideCommand.Execute(null);

        Assert.Equal(0, ctx.Scene.RectValues(id).AnchoredPosition.X);
        Assert.Equal(new Vector2(100, 80), ctx.Scene.RectValues(id).SizeDelta);
        Assert.Equal(count + 1, ctx.Undo.UndoCount);
        var rebuilt = EditorIn<RectTransformEditorViewModel>(inspector, Rect);
        Assert.NotSame(editor, rebuilt);
        Assert.False(rebuilt.Horizontal.IsPrefabOverridden);
        Assert.True(rebuilt.Vertical.IsPrefabOverridden);

        ctx.Undo.Undo();

        Assert.Equal(5, ctx.Scene.RectValues(id).AnchoredPosition.X);
        Assert.Equal(new Vector2(150, 80), ctx.Scene.RectValues(id).SizeDelta);
    }

    [Fact]
    public void PositionOverrideLooksOnlyAtZ()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect());
        var inspector = ctx.InspectorFor("Box", ctx.ApplyRevert);
        var original = new TransformView(ctx.Entity("Box").FindComponent("Transform")!).LocalPosition;

        ctx.Edit("Box", "Transform", "localPosition.0", original.X + 5f);
        Assert.False(EditorIn<TransformEditorViewModel>(inspector, "Transform").Position.IsPrefabOverridden);

        ctx.Edit("Box", "Transform", "localPosition.2", original.Z + 7f);
        var position = EditorIn<TransformEditorViewModel>(inspector, "Transform").Position;
        Assert.True(position.IsPrefabOverridden);
        var count = ctx.Undo.UndoCount;

        position.RevertOverrideCommand.Execute(null);

        var reverted = new TransformView(ctx.Entity("Box").FindComponent("Transform")!).LocalPosition;
        Assert.Equal(original with { X = original.X + 5f }, reverted);
        Assert.Contains(ctx.Instance("Box").Modifications, modification => modification.PropertyPath == "m_LocalPosition.x");
        Assert.DoesNotContain(ctx.Instance("Box").Modifications, modification => modification.PropertyPath == "m_LocalPosition.z");
        Assert.False(EditorIn<TransformEditorViewModel>(inspector, "Transform").Position.IsPrefabOverridden);
        Assert.Equal(count + 1, ctx.Undo.UndoCount);
    }

    [Fact]
    public void RootCanvasIsReadOnly()
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var editor = EditorOf(scene, canvas, undo);
        var start = scene.RectValues(canvas.Id);

        Assert.False(editor.Preset.IsEnabled);
        Assert.All(editor.Rows.OfType<TransformVectorRowViewModel>(), row => Assert.False(row.IsEnabled));
        Assert.Equal(5, editor.Rows.OfType<TransformVectorRowViewModel>().Count());

        Field(editor.Horizontal, "Pos X").Commit(5);
        editor.SelectPreset(Preset("TopLeft"), false);
        editor.Preset.Select(Preset("TopLeft"), true);

        Assert.Equal(start, scene.RectValues(canvas.Id));
        Assert.Equal(0, undo.UndoCount);
    }

    [Fact]
    public void RootCanvasIsReevaluatedWhenAncestorsChange()
    {
        var scene = new SceneDocument();
        var a = scene.AddUi("A", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var g = scene.AddUi("G", null);
        var b = scene.AddUi("B", g.Id, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var editor = EditorOf(scene, b, new UndoStack());
        Assert.False(editor.Horizontal.IsEnabled);
        Assert.False(editor.Preset.IsEnabled);

        void Step(Action action, bool expected)
        {
            var preset = 0;
            var row = CountChanges(editor.Horizontal, nameof(TransformVectorRowViewModel.IsEnabled), () =>
                preset = CountChanges(editor.Preset, nameof(AnchorPresetRowViewModel.IsEnabled), action));
            Assert.Equal(1, row);
            Assert.Equal(1, preset);
            Assert.Equal(expected, editor.Horizontal.IsEnabled);
            Assert.Equal(expected, editor.Pivot.IsEnabled);
            Assert.Equal(expected, editor.Preset.IsEnabled);
        }

        Step(() => scene.Reparent(b.Id, a.Id, 0), true);
        Step(() => scene.Reparent(b.Id, g.Id, 0), false);
        Step(() => scene.AddComponent(g.Id, RectTransformFixture.Component("Canvas")), true);
        Step(() => scene.RemoveComponent(g.Id, "Canvas"), false);
    }

    [Fact]
    public void UndoOfCreationWhileShown()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var id = EntityId.NewId();
        undo.Execute(new CreateEntityCommand(
            scene, id, null, "Box",
            [SampleScenes.Info(schema, "Box"), ComponentData.CreateDefault(schema, "Transform"), RectTransformFixture.Rect()]));
        using var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([id], id);
        Assert.NotEmpty(inspector.Components);

        undo.Undo();

        Assert.Null(scene.Find(id));
        Assert.Empty(inspector.Components);
    }

    [Fact]
    public void MultipleSelectionShowsNoEditor()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var first = scene.AddUi("First", null, RectTransformFixture.Rect());
        var second = scene.AddUi("Second", null, RectTransformFixture.Rect());
        using var inspector = new InspectorViewModel(scene, selection, undo, schema);

        selection.Set([first.Id, second.Id], first.Id);

        Assert.Empty(inspector.Components);
        Assert.Equal("2 個のオブジェクトを選択中。複数の同時編集には対応しない", inspector.MultiSelectionMessage);
    }

    [Fact]
    public void EditsWhilePlayingReachTheDocument()
    {
        var store = new PlayValueStore();
        var h = Create(RectTransformFixture.Rect(anchoredPosition: new Vector2(10, 20)), store);
        store.Apply(new PlayValues
        {
            Values =
            [
                new PlayValueEntry
                {
                    Entity = h.Entity.Id.ToString(), Component = Rect, Field = "anchoredPosition", Value = RectTransformFixture.Vec(50, 60),
                },
            ],
        });
        Assert.Equal(10, Field(h.Editor.Horizontal, "Pos X").Value);

        Field(h.Editor.Horizontal, "Pos X").Commit(30);

        Assert.Equal(new Vector2(30, 20), h.Values.AnchoredPosition);
        Assert.Equal(1, h.Undo.UndoCount);
    }

    private static (FakeRuntimeChannel Channel, SceneDocument Scene, EntityData Box, InspectorViewModel Inspector) WithGameView()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var gameView = new GameViewViewModel(channel);
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        var box = scene.AddUi("Box", canvas.Id, RectTransformFixture.Rect());
        var inspector = new InspectorViewModel(scene, selection, undo, schema, uiScreenSize: () => gameView.UiScreenSize);
        selection.Set([box.Id], box.Id);
        return (channel, scene, box, inspector);
    }

    private static void SendScreenSize(FakeRuntimeChannel channel, int width, int height)
    {
        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event, GameViewState.MessageType,
            new GameViewState { ViewId = 1, MainCameraName = "Main Camera", ScreenWidth = width, ScreenHeight = height }));
    }

    [Fact]
    public void ScreenSizeReachesTheEditorThroughTheInspector()
    {
        var (channel, scene, box, inspector) = WithGameView();
        using var owned = inspector;
        SendScreenSize(channel, 1000, 500);

        EditorIn<RectTransformEditorViewModel>(inspector, Rect).SelectPreset(Preset("TopLeft"), false);

        AssertNear(new Vector2(500, -250), scene.RectValues(box.Id).AnchoredPosition);
        AssertNear(new Vector2(100, 100), scene.RectValues(box.Id).SizeDelta);
    }

    [Fact]
    public void EditsWhileDisconnectedUseTheLastScreenSize()
    {
        var (channel, scene, box, inspector) = WithGameView();
        using var owned = inspector;
        SendScreenSize(channel, 1280, 720);
        channel.RaiseDisconnected();

        EditorIn<RectTransformEditorViewModel>(inspector, Rect).SelectPreset(Preset("TopLeft"), false);

        AssertNear(new Vector2(640, -360), scene.RectValues(box.Id).AnchoredPosition);
        AssertNear(new Vector2(100, 100), scene.RectValues(box.Id).SizeDelta);
    }
}
