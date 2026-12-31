using Xunit;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>Audio Source の、位置の項目の Inspector と、シーンのファイルの往復。</summary>
public sealed class AudioSourceInspectorTests
{
    private const string TypeName = "AudioSource";
    private const string CurveField = "volumeRolloffCurve";
    private static readonly SchemaDocument Schema = SampleScenes.LoadSchema();

    /// <summary>Audio Source を持つエンティティを選んで、本番と同じ <see cref="InspectorViewModel"/> から行を取る。</summary>
    private sealed class Fixture : IDisposable
    {
        private readonly InspectorViewModel _inspector;
        private readonly EntityId _entity;

        public Fixture()
        {
            _entity = Scene.CreateEntity("Audio").Id;
            Scene.AddComponent(_entity, ComponentData.CreateDefault(Schema, TypeName));
            var selection = new SelectionService();
            _inspector = new InspectorViewModel(Scene, selection, Undo, Schema);
            selection.Set([_entity], _entity);
        }

        public SceneDocument Scene { get; } = new();

        public UndoStack Undo { get; } = new();

        public ComponentData Data => Scene.Find(_entity)!.FindComponent(TypeName)!;

        // 値を変えると Inspector が行を作り直すことがあるので、毎回引き直す。
        public ComponentInspectorViewModel Component => _inspector.Components.Single(component => component.TypeName == TypeName);

        public CurveEditorViewModel Curve => Component.Field<CurveEditorViewModel>(CurveField);

        public string CurveJson => Data.Get(CurveField)!.ToJsonString();

        public void SetRolloff(string mode) => Component.Field("volumeRolloff").SetValue(mode);

        public void Dispose() => _inspector.Dispose();
    }

    [Fact]
    public void CustomCurve_EditRoundTripsExactly()
    {
        using var fixture = new Fixture();
        fixture.SetRolloff("Custom");
        var original = fixture.CurveJson;

        // float で表せない値を入れる。
        var added = fixture.Curve.AddKey(0.3, 0.7);
        Assert.Equal(1, added);
        fixture.Curve.BeginDrag(added);
        fixture.Curve.DragTo(0.123456789, 0.456789123);
        fixture.Curve.EndDrag();
        fixture.Curve.SetTangent(added, 1.1, -2.3);
        var edited = fixture.CurveJson;
        Assert.NotEqual(original, edited);
        Assert.Equal(3, fixture.Curve.Curve.Keys.Count);

        var serializer = new SceneSerializer(Schema);
        var first = serializer.Serialize(fixture.Scene);
        var loaded = new SceneDocument();
        loaded.ReplaceAll(serializer.Deserialize(first, out var migrated));
        Assert.False(migrated);
        var second = serializer.Serialize(loaded);
        Assert.Equal(first, second);
        // 点の時間、値、傾きが、ファイルを通っても変わらない。
        var after = loaded.Entities().Single().FindComponent(TypeName)!;
        Assert.Equal(edited, after.Get(CurveField)!.ToJsonString());
        Assert.Equal("Custom", after.Get("volumeRolloff")!.GetValue<string>());

        for (var i = 0; i < 3; i++)
        {
            fixture.Undo.Undo();
        }
        Assert.Equal(original, fixture.CurveJson);
        Assert.Equal("Custom", fixture.Data.Get("volumeRolloff")!.GetValue<string>());
    }

    [Fact]
    public void CustomCurve_RowIsShownOnlyForCustom()
    {
        using var fixture = new Fixture();
        Assert.False(fixture.Curve.IsVisible);
        fixture.SetRolloff("Linear");
        Assert.False(fixture.Curve.IsVisible);
        fixture.SetRolloff("Custom");
        Assert.True(fixture.Curve.IsVisible);
        fixture.SetRolloff("Logarithmic");
        Assert.False(fixture.Curve.IsVisible);
    }

    [Fact]
    public void SpatialFields_AreNotWrittenWhenDefault()
    {
        var original = RepoFile.Read("Samples/Demo/Assets/Scenes/Audio.scene");
        var serializer = new SceneSerializer(Schema);
        var scene = new SceneDocument();
        scene.ReplaceAll(serializer.Deserialize(original, out var migrated));
        Assert.False(migrated);
        Assert.Equal(original, serializer.Serialize(scene));
    }
}
