using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントを、型情報の既定値で足す。Undo で外す。
/// Prefab のインスタンスの中のエンティティなら、足したことを上書きに入れる（保存で、中身ごと書く）。
/// ランタイムへは、データの変更の通知を受ける仕組みが AddComponent / RemoveComponent を送る。
/// </summary>
[EditorCommand("AddComponent")]
public sealed class AddComponentCommand : IUndoableCommand
{
    private readonly SceneDocument _scene;
    private readonly EntityId _entity;
    private readonly SchemaDocument _schema;
    private readonly string _typeName;
    private ComponentData? _added;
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
        _added ??= ComponentData.CreateDefault(_schema, _typeName);
        _overridesBefore = PrefabOverrides.Track(
            _scene.Find(_entity),
            entity => PrefabOverrides.RecordComponentAdded(entity, _typeName),
            () => _scene.AddComponent(_entity, _added));
    }

    public void Undo()
    {
        _overridesBefore?.Restore();
        _scene.RemoveComponent(_entity, _typeName);
    }
}
