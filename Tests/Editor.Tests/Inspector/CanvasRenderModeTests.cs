using System.ComponentModel;
using System.Numerics;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

// Canvas の Render Mode で、Rect Transform、Transform、Canvas Scaler の編集できる欄が切り替わる。
public class CanvasRenderModeTests
{
    private const string Canvas = "Canvas";
    private const string Scaler = "CanvasScaler";
    private const string Transform = TransformView.TypeName;
    private const string World = "WorldSpace";
    private const string Overlay = "ScreenSpaceOverlay";
    private const string Notice = "World Space の Canvas では使いません";

    private static readonly Vector2 Screen = new(1920, 1080);

    private sealed record Rig(
        SceneDocument Scene, UndoStack Undo, EntityData Canvas, RectTransformEditorViewModel Rect,
        TransformEditorViewModel Transform, ComponentInspectorViewModel Scaler)
    {
        public IReadOnlyList<FieldRowViewModel> ScalerRows => [.. Scaler.Rows.OfType<FieldRowViewModel>()];

        public TransformView TransformValues => Scene.GetTransform(Canvas);

        public void SetMode(string mode)
        {
            Undo.Execute(SetFieldsCommand.Create(Scene, Canvas.Id, CanvasRenderModeTests.Canvas, ("renderMode", JsonValue.Create(mode))));
        }
    }

    private static ComponentData CanvasOf(string mode)
    {
        return RectTransformFixture.Component(Canvas, ("renderMode", JsonValue.Create(mode)));
    }

    private static JsonNode Vec(params float[] values)
    {
        return new JsonArray([.. values.Select(value => (JsonNode)JsonValue.Create((double)value))]);
    }

    private static Rig Open(SceneDocument scene, EntityData canvas, UndoStack? undo = null)
    {
        undo ??= new UndoStack();
        var context = new ComponentEditContext(scene, canvas.Id, undo, null, UiScreenSize: () => Screen);
        var data = scene.Find(canvas.Id)!;
        return new Rig(
            scene, undo, canvas, new RectTransformEditorViewModel(data.FindComponent(RectTransformView.TypeName)!, context),
            new TransformEditorViewModel(data.FindComponent(Transform)!, context),
            InspectorViewModelBuilder.Build(SampleScenes.LoadSchema(), data.FindComponent(Scaler)!, context));
    }

    private static Rig CreateRoot(string mode, ComponentData? rect = null)
    {
        var scene = new SceneDocument();
        var canvas = scene.AddUi(
            "Canvas", null, rect ?? RectTransformFixture.Rect(sizeDelta: new Vector2(400, 200)), CanvasOf(mode),
            RectTransformFixture.Component(Scaler));
        return Open(scene, canvas);
    }

    private static string[] Labels(TransformVectorRowViewModel row)
    {
        return [.. row.Components.Select(component => component.Label)];
    }

    private static int Count(INotifyPropertyChanged source, string property, Action action)
    {
        var count = 0;
        void Handler(object? sender, PropertyChangedEventArgs e)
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

    private static void AssertWorldFields(Rig rig)
    {
        Assert.Equal(["X", "Y", "Z"], Labels(rig.Transform.Position));
        Assert.True(rig.Transform.Rotation.IsEnabled);
        Assert.True(rig.Transform.Scale.IsEnabled);
        Assert.Equal(["Width"], Labels(rig.Rect.Horizontal));
        Assert.Equal(["Height"], Labels(rig.Rect.Vertical));
        Assert.True(rig.Rect.Horizontal.IsEnabled);
        Assert.True(rig.Rect.Vertical.IsEnabled);
        Assert.All(rig.Rect.Horizontal.Components.Concat(rig.Rect.Vertical.Components), component => Assert.True(component.IsEnabled));
        Assert.True(rig.Rect.Pivot.IsEnabled);
        Assert.False(rig.Rect.Preset.IsEnabled);
        Assert.False(rig.Rect.AnchorMin.IsEnabled);
        Assert.False(rig.Rect.AnchorMax.IsEnabled);
        Assert.NotEmpty(rig.ScalerRows);
        Assert.All(rig.ScalerRows, row => Assert.False(row.IsEnabled));
        Assert.Equal(Notice, rig.Scaler.Notice);
    }

    private static void AssertOverlayFields(Rig rig)
    {
        Assert.Equal(["Z"], Labels(rig.Transform.Position));
        Assert.Equal(["Pos X", "Width"], Labels(rig.Rect.Horizontal));
        Assert.Equal(["Pos Y", "Height"], Labels(rig.Rect.Vertical));
        Assert.False(rig.Rect.Preset.IsEnabled);
        Assert.All(rig.Rect.Rows.OfType<TransformVectorRowViewModel>(), row => Assert.False(row.IsEnabled));
        Assert.True(rig.Scaler.Field<FieldRowViewModel>("uiScaleMode").IsEnabled);
        Assert.Equal("", rig.Scaler.Notice);
    }

    [Fact]
    public void SwitchingToWorldSpaceEnablesTheDecidedFields()
    {
        var rig = CreateRoot(Overlay);
        AssertOverlayFields(rig);
        var scalerCounts = new Dictionary<string, int>();
        void Handler(object? sender, PropertyChangedEventArgs e)
        {
            if (e.PropertyName == nameof(FieldRowViewModel.IsEnabled))
            {
                var name = ((FieldRowViewModel)sender!).Name;
                scalerCounts[name] = scalerCounts.GetValueOrDefault(name) + 1;
            }
        }
        foreach (var row in rig.ScalerRows)
        {
            row.PropertyChanged += Handler;
        }
        var (horizontal, pivot, position, components) = (0, 0, 0, 0);

        horizontal = Count(rig.Rect.Horizontal, nameof(TransformVectorRowViewModel.IsEnabled), () =>
            pivot = Count(rig.Rect.Pivot, nameof(TransformVectorRowViewModel.IsEnabled), () =>
                components = Count(rig.Rect.Horizontal, nameof(TransformVectorRowViewModel.Components), () =>
                    position = Count(rig.Transform.Position, nameof(TransformVectorRowViewModel.Components), () => rig.SetMode(World)))));

        AssertWorldFields(rig);
        Assert.Equal(1, horizontal);
        Assert.Equal(1, pivot);
        Assert.Equal(1, components);
        Assert.Equal(1, position);
        Assert.Equal(rig.ScalerRows.Count, scalerCounts.Count);
        Assert.All(scalerCounts.Values, count => Assert.Equal(1, count));
    }

    [Fact]
    public void SwitchingBackRestoresTheFields()
    {
        var rig = CreateRoot(Overlay);
        rig.SetMode(World);

        rig.SetMode(Overlay);

        AssertOverlayFields(rig);
    }

    [Fact]
    public void SwitchingIsOneUndo()
    {
        var rig = CreateRoot(Overlay);
        var rect = rig.Scene.RectValues(rig.Canvas.Id);
        var (position, scale) = (rig.TransformValues.LocalPosition, rig.TransformValues.LocalScale);

        rig.SetMode(World);

        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.Equal(rect, rig.Scene.RectValues(rig.Canvas.Id));
        Assert.Equal(position, rig.TransformValues.LocalPosition);
        Assert.Equal(scale, rig.TransformValues.LocalScale);

        rig.Undo.Undo();
        Assert.Equal(Overlay, rig.Scene.GetField<string>(rig.Canvas, Canvas, "renderMode"));
        AssertOverlayFields(rig);

        rig.Undo.Redo();
        Assert.Equal(World, rig.Scene.GetField<string>(rig.Canvas, Canvas, "renderMode"));
        AssertWorldFields(rig);
    }

    [Fact]
    public void WorldSpaceSizeIsWritten()
    {
        var rig = CreateRoot(World);
        var start = rig.Scene.RectValues(rig.Canvas.Id);

        rig.Rect.Horizontal.Components.Single(component => component.Label == "Width").Commit(400.5f);
        rig.Transform.Position.X.Commit(2);

        var values = rig.Scene.RectValues(rig.Canvas.Id);
        Assert.Equal(new Vector2(400.5f, 200), values.SizeDelta);
        Assert.Equal(2, rig.TransformValues.LocalPosition.X);
        Assert.Equal(start.AnchoredPosition, values.AnchoredPosition);
        Assert.Equal(2, rig.Undo.UndoCount);
    }

    [Fact]
    public void WorldSpaceRootWithStretchedAnchorsShowsSize()
    {
        var rig = CreateRoot(World, RectTransformFixture.Rect(anchorMin: Vector2.Zero, anchorMax: Vector2.One, sizeDelta: new Vector2(400, 200)));
        var start = rig.Scene.RectValues(rig.Canvas.Id);

        Assert.Equal(["Width"], Labels(rig.Rect.Horizontal));
        Assert.Equal(["Height"], Labels(rig.Rect.Vertical));
        Assert.Equal(400, rig.Rect.Horizontal.Components[0].Value);
        Assert.Equal(200, rig.Rect.Vertical.Components[0].Value);

        rig.Rect.Horizontal.Components[0].Commit(500);

        Assert.Equal(start with { SizeDelta = new Vector2(500, 200) }, rig.Scene.RectValues(rig.Canvas.Id));

        rig.SetMode(Overlay);
        Assert.Equal(["Left", "Right"], Labels(rig.Rect.Horizontal));
        Assert.Equal(["Top", "Bottom"], Labels(rig.Rect.Vertical));
    }

    [Fact]
    public void WorldSpacePivotKeepsTheRect()
    {
        var scene = new SceneDocument();
        var canvas = scene.AddUi(
            "Canvas", null, RectTransformFixture.Rect(sizeDelta: new Vector2(400, 200)), CanvasOf(World), RectTransformFixture.Component(Scaler));
        // Y に 60 度。
        scene.SetFields(canvas.Id, Transform, [
            ("localPosition", Vec(0, 0, 4)), ("localRotation", Vec(0, 0.5f, 0, 0.8660254f)), ("localScale", Vec(0.02f, 0.02f, 0.02f)),
        ]);
        var rig = Open(scene, canvas);
        var start = scene.RectValues(canvas.Id);

        rig.Rect.Pivot.Components[0].Commit(0);

        var values = scene.RectValues(canvas.Id);
        Assert.Equal(new Vector2(0, 0.5f), values.Pivot);
        Assert.Equal(start.AnchoredPosition, values.AnchoredPosition);
        var position = rig.TransformValues.LocalPosition;
        Assert.Equal(-2, position.X, 0.001f);
        Assert.Equal(0, position.Y, 0.001f);
        Assert.Equal(7.4641f, position.Z, 0.001f);
        Assert.Equal(1, rig.Undo.UndoCount);

        rig.Undo.Undo();
        Assert.Equal(start, scene.RectValues(canvas.Id));
        Assert.Equal(new Vector3(0, 0, 4), rig.TransformValues.LocalPosition);
    }

    // 欄は LostFocus で確定する。World Space かが変わらない変更で値を知らせると、入力の途中の文字が消える。
    [Fact]
    public void UnrelatedChangesDoNotNotifyValues()
    {
        var scene = new SceneDocument();
        var root = scene.AddUi("Root", null, RectTransformFixture.Rect(), CanvasOf(Overlay));
        var child = scene.AddUi("Child", root.Id, RectTransformFixture.Rect(sizeDelta: new Vector2(100, 50)), CanvasOf(Overlay), RectTransformFixture.Component(Scaler));
        var other = scene.AddUi("Other", null, RectTransformFixture.Rect());
        var rig = Open(scene, child);
        var values = 0;
        foreach (var component in rig.Rect.Rows.OfType<TransformVectorRowViewModel>().SelectMany(row => row.Components))
        {
            component.PropertyChanged += (_, e) => values += e.PropertyName == nameof(VectorComponentViewModel.Value) ? 1 : 0;
        }

        rig.Undo.Execute(SetFieldsCommand.Create(scene, child.Id, Canvas, ("sortingOrder", JsonValue.Create(3))));
        rig.Undo.Execute(new ReparentCommand(scene, other.Id, root.Id, 0));

        Assert.Equal(0, values);
    }

    // Position の上書きの道筋は、Z だけのとき localPosition.z、3 つの成分のとき localPosition。
    [Fact]
    public void SwitchingNotifiesThePositionOverride()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect(), CanvasOf(Overlay));
        ctx.Edit("Box", Transform, "localPosition.0", 3f);
        var box = ctx.Entity("Box");
        using var transform = new TransformEditorViewModel(
            box.FindComponent(Transform)!, new ComponentEditContext(ctx.Scene, box.Id, ctx.Undo, null));
        Assert.False(transform.Position.IsPrefabOverridden);

        var toWorld = Count(transform.Position, nameof(InspectorRowViewModel.IsPrefabOverridden), () => ctx.Edit("Box", Canvas, "renderMode", World));

        Assert.True(toWorld > 0);
        Assert.True(transform.Position.IsPrefabOverridden);

        var toOverlay = Count(transform.Position, nameof(InspectorRowViewModel.IsPrefabOverridden), () => ctx.Edit("Box", Canvas, "renderMode", Overlay));

        Assert.True(toOverlay > 0);
        Assert.False(transform.Position.IsPrefabOverridden);
    }

    [Fact]
    public void NestedCanvasKeepsItsFields()
    {
        var scene = new SceneDocument();
        var root = scene.AddUi("Root", null, RectTransformFixture.Rect(), CanvasOf(Overlay));
        var nested = scene.AddUi("Nested", root.Id, RectTransformFixture.Rect(), CanvasOf(Overlay), RectTransformFixture.Component(Scaler));
        var rig = Open(scene, nested);

        rig.SetMode(World);

        Assert.Equal(["Z"], Labels(rig.Transform.Position));
        Assert.Equal(["Pos X", "Width"], Labels(rig.Rect.Horizontal));
        Assert.Equal(["Pos Y", "Height"], Labels(rig.Rect.Vertical));
        Assert.True(rig.Rect.Preset.IsEnabled);
        Assert.All(rig.Rect.Rows.OfType<TransformVectorRowViewModel>(), row => Assert.True(row.IsEnabled));
        Assert.All(rig.ScalerRows, row => Assert.True(row.IsEnabled));
        Assert.Equal("", rig.Scaler.Notice);
    }

    [Fact]
    public void ScalerIsNotifiedWhenTheCanvasChanges()
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var parent = scene.AddUi("P", null);
        var other = scene.AddUi("Other", null, RectTransformFixture.Rect(), CanvasOf(Overlay));
        var canvas = scene.AddUi("Canvas", parent.Id, RectTransformFixture.Rect(), CanvasOf(Overlay), RectTransformFixture.Component(Scaler));
        var context = new ComponentEditContext(scene, canvas.Id, undo, null);
        using var scaler = InspectorViewModelBuilder.Build(
            SampleScenes.LoadSchema(), scene.Find(canvas.Id)!.FindComponent(Scaler)!, context);
        FieldRowViewModel[] rows = [.. scaler.Rows.OfType<FieldRowViewModel>()];
        Assert.NotEmpty(rows);
        var (enabled, values) = (0, 0);
        foreach (var row in rows)
        {
            row.PropertyChanged += (_, e) =>
            {
                enabled += e.PropertyName == nameof(FieldRowViewModel.IsEnabled) ? 1 : 0;
                values += e.PropertyName == "Value" ? 1 : 0;
            };
        }

        void Step(Action action, bool? expected)
        {
            enabled = 0;
            var notice = Count(scaler, nameof(ComponentInspectorViewModel.Notice), action);
            Assert.Equal(expected is null ? 0 : 1, notice);
            Assert.Equal(expected is null ? 0 : rows.Length, enabled);
            if (expected is { } isEnabled)
            {
                Assert.All(rows, row => Assert.Equal(isEnabled, row.IsEnabled));
            }
        }

        Step(() => scene.SetFields(canvas.Id, Canvas, [("renderMode", JsonValue.Create(World))]), false);
        Step(() => scene.AddComponent(parent.Id, CanvasOf(Overlay)), true);
        Step(() => scene.RemoveComponent(parent.Id, Canvas), false);
        Step(() => undo.Execute(new ReparentCommand(scene, canvas.Id, other.Id, 0)), true);
        Step(undo.Undo, false);
        Step(() => scene.SetFields(canvas.Id, Canvas, [("sortingOrder", JsonValue.Create(5))]), null);
        Assert.Equal(0, values);
    }

    [Fact]
    public void ScalerHeaderStaysEditableInWorldSpace()
    {
        var rig = CreateRoot(World);
        rig.Scene.SetField(rig.Canvas, Scaler, "matchWidthOrHeight", 0.25f);

        rig.Scaler.Field<FloatFieldViewModel>("matchWidthOrHeight").Commit(0.5f);

        Assert.Equal(0.25f, rig.Scene.GetField<float>(rig.Canvas, Scaler, "matchWidthOrHeight"));
        Assert.Equal(0, rig.Undo.UndoCount);

        rig.Scaler.IsEnabled = false;
        Assert.False(rig.Scene.GetField<bool>(rig.Canvas, Scaler, "enabled"));

        rig.Scaler.ResetCommand.Execute(null);
        var defaults = ComponentData.CreateDefault(SampleScenes.LoadSchema(), Scaler);
        Assert.Equal(
            defaults.Get("matchWidthOrHeight")!.GetValue<float>(), rig.Scene.GetField<float>(rig.Canvas, Scaler, "matchWidthOrHeight"));
        Assert.True(rig.Scene.GetField<bool>(rig.Canvas, Scaler, "enabled"));
    }

    [Fact]
    public void ScalerNoticeIsShownOnlyInWorldSpace()
    {
        Assert.Equal(Notice, CreateRoot(World).Scaler.Notice);
        Assert.Equal("", CreateRoot(Overlay).Scaler.Notice);
    }

    private static (SceneDocument Scene, EntityData Canvas) WorldCanvasScene()
    {
        var scene = new SceneDocument();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(sizeDelta: new Vector2(400, 200)), CanvasOf(World));
        scene.SetFields(canvas.Id, Transform, [
            ("localPosition", Vec(1, 2, 4)), ("localRotation", Vec(0, 0.5f, 0, 0.8660254f)), ("localScale", Vec(0.02f, 0.02f, 0.02f)),
        ]);
        return (scene, canvas);
    }

    [Fact]
    public void WorldSpaceCanvasRoundTrips()
    {
        var schema = SampleScenes.LoadSchema();
        var (scene, canvas) = WorldCanvasScene();

        var first = SceneYaml.Write(scene, schema);
        var reloaded = new SceneDocument();
        reloaded.ReplaceAll(SceneYaml.Read(first, schema));
        var second = SceneYaml.Write(reloaded, schema);

        Assert.Contains("m_RenderMode: 2", first);
        Assert.Equal(first, second);
        Assert.Equal(World, reloaded.GetField<string>(canvas, Canvas, "renderMode"));
        Assert.Equal(scene.RectValues(canvas.Id), reloaded.RectValues(canvas.Id));
        Assert.Equal(scene.GetTransform(canvas).LocalPosition, reloaded.GetTransform(canvas).LocalPosition);
        Assert.Equal(scene.GetTransform(canvas).LocalRotation, reloaded.GetTransform(canvas).LocalRotation);
        Assert.Equal(scene.GetTransform(canvas).LocalScale, reloaded.GetTransform(canvas).LocalScale);
    }

    [Fact]
    public void OldSceneReadsAsOverlay()
    {
        var schema = SampleScenes.LoadSchema();
        var (scene, canvas) = WorldCanvasScene();
        scene.AddComponent(canvas.Id, RectTransformFixture.Component(Scaler));
        var old = Regex.Replace(SceneYaml.Write(scene, schema), @"^\s*m_RenderMode:.*\r?\n", "", RegexOptions.Multiline);
        Assert.DoesNotContain("m_RenderMode", old);

        var reloaded = new SceneDocument();
        reloaded.ReplaceAll(SceneYaml.Read(old, schema));

        Assert.Equal(Overlay, reloaded.GetField<string>(canvas, Canvas, "renderMode"));
        Assert.False(UiParentSize.IsWorldSpaceRoot(reloaded, canvas.Id));
        AssertOverlayFields(Open(reloaded, reloaded.Find(canvas.Id)!));
    }
}
