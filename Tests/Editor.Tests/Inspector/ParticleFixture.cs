using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>Particle System を持つエンティティを選んで、本番と同じ <see cref="InspectorViewModel"/> から手書きの Inspector を取る。</summary>
internal sealed class ParticleFixture : IDisposable
{
    public const string TypeName = ParticleSystemEditor.TypeName;
    public static readonly SchemaDocument Schema = SampleScenes.LoadSchema();

    private readonly InspectorViewModel _inspector;
    private readonly EntityId _entity;

    /// <param name="edit">Inspector を開く前に、部品の値を変える。</param>
    /// <param name="omit">部品に値を持たせない項目（型情報に足されたばかりの項目と同じ状態）。</param>
    public ParticleFixture(Action<ComponentData>? edit = null, string? omit = null)
    {
        var data = new ComponentData(TypeName);
        foreach (var (name, value) in ComponentData.CreateDefault(Schema, TypeName).Values.Where(pair => pair.Key != omit))
        {
            data.Set(name, value?.DeepClone());
        }
        edit?.Invoke(data);
        _entity = Scene.CreateEntity("Particles").Id;
        Scene.AddComponent(_entity, data);
        var selection = new SelectionService();
        _inspector = new InspectorViewModel(Scene, selection, Undo, Schema);
        selection.Set([_entity], _entity);
        Editor = EditorOf(_inspector);
    }

    public SceneDocument Scene { get; } = new();

    public UndoStack Undo { get; } = new();

    public ParticleSystemEditor Editor { get; }

    public ComponentData Data => Scene.Find(_entity)!.FindComponent(TypeName)!;

    public static ParticleSystemEditor EditorOf(InspectorViewModel inspector)
    {
        return (ParticleSystemEditor)inspector.Components.Single(component => component.TypeName == TypeName).CustomEditor!;
    }

    /// <summary>部品の項目の、今の値の文字。等しさの比較に使う。</summary>
    public string Json(string field) => Data.Get(field)!.ToJsonString();

    public MinMaxCurveRowViewModel Curve(string name) => Editor.Row<MinMaxCurveRowViewModel>(name);

    public MinMaxGradientRowViewModel Color(string name) => Editor.Row<MinMaxGradientRowViewModel>(name);

    /// <summary>シーンのファイルに書いて読み戻した部品。</summary>
    public ComponentData Reload()
    {
        var serializer = new SceneSerializer(Schema);
        var loaded = new SceneDocument();
        loaded.ReplaceAll(serializer.Deserialize(serializer.Serialize(Scene), out _));
        return loaded.Entities().Single().FindComponent(TypeName)!;
    }

    public void Dispose() => _inspector.Dispose();

    /// <summary>構造体の項目の、中の値を変える。</summary>
    public static void Set(ComponentData data, string field, params (string Name, JsonNode? Value)[] values)
    {
        var whole = data.Get(field)!.DeepClone().AsObject();
        foreach (var (name, value) in values)
        {
            whole[name] = value;
        }
        data.Set(field, whole);
    }

    public static JsonNode CurveOf(double from, double to)
    {
        return new AnimationCurveData([new CurveKey(0, from, 0, 0), new CurveKey(1, to, 0, 0)], CurveWrapMode.Clamp, CurveWrapMode.Clamp).ToJson();
    }

    public static JsonNode GradientOf(double from, double to)
    {
        return new GradientData([new(0, from, from, from), new(1, to, to, to)], [new(0, 1), new(1, 1)]).ToJson();
    }

    public static float Number(JsonNode? node) => (float)double.Parse(node!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
}
