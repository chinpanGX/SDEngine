using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントを、型情報の既定値で足す。Undo で外す。
/// Particle System を足すときは、Particle System Renderer が無ければ一緒に足す（無いと、粒が描かれないため）。
/// Undo は、このコマンドが足したものだけを外す。
/// Prefab のインスタンスの中のエンティティなら、足したことを上書きに入れる（保存で、中身ごと書く）。
/// ランタイムへは、データの変更の通知を受ける仕組みが AddComponent / RemoveComponent を送る。
/// </summary>
[EditorCommand("AddComponent")]
public sealed class AddComponentCommand : IUndoableCommand
{
    // 一緒に足す型の組は、この 1 つだけ。
    private const string ParticleSystem = "ParticleSystem";
    private const string ParticleSystemRenderer = "ParticleSystemRenderer";

    private readonly SceneDocument _scene;
    private readonly EntityId _entity;
    private readonly SchemaDocument _schema;
    private readonly string _typeName;
    private IReadOnlyList<ComponentData>? _added;
    private PrefabOverrides.Snapshot? _overridesBefore;

    public AddComponentCommand(SceneDocument scene, EntityId entity, SchemaDocument schema, string typeName)
    {
        _scene = scene;
        _entity = entity;
        _schema = schema;
        _typeName = typeName;
    }

    public string Name => "Add " + DisplayNames.Nicify(_typeName);

    /// <exception cref="KeyNotFoundException">エンティティか、型情報の型が無い。</exception>
    /// <exception cref="ArgumentException">すでに持っているコンポーネント。</exception>
    public void Do()
    {
        // やり直し（Redo）は、最初に作った入れ物をそのまま足す。
        var added = _added ??= CreateComponents();
        // 上書きの写しを 1 つにするため、全部を 1 回の Track で足す。
        _overridesBefore = PrefabOverrides.Track(
            _scene.Find(_entity),
            entity =>
            {
                foreach (var component in added)
                {
                    PrefabOverrides.RecordComponentAdded(entity, component.TypeName);
                }
            },
            () =>
            {
                foreach (var component in added)
                {
                    _scene.AddComponent(_entity, component);
                }
            });
    }

    public void Undo()
    {
        _overridesBefore?.Restore();
        foreach (var component in (_added ?? []).Reverse())
        {
            _scene.RemoveComponent(_entity, component.TypeName);
        }
    }

    private List<ComponentData> CreateComponents()
    {
        List<ComponentData> components = [ComponentData.CreateDefault(_schema, _typeName)];
        if (_typeName == ParticleSystem && _scene.Find(_entity)?.FindComponent(ParticleSystemRenderer) is null)
        {
            components.Add(ComponentData.CreateDefault(_schema, ParticleSystemRenderer));
        }

        return components;
    }
}
