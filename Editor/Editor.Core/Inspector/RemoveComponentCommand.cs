using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントを外し、Undo で、外したときと同じ値のまま、元の並びの位置に戻す（FR-INS-02）。
/// 外したコンポーネントの入れ物（<see cref="ComponentData"/>）をそのまま持ち、Undo で同じものを戻す。
/// ランタイムへは、データの変更の通知から FR-EDT-03 の仕組みが送る。
/// </summary>
public sealed class RemoveComponentCommand : IUndoableCommand
{
    private readonly SceneDocument _scene;
    private readonly EntityId _entity;
    private readonly string _typeName;
    private ComponentData? _removed;
    private int _index;

    public RemoveComponentCommand(SceneDocument scene, EntityId entity, string typeName)
    {
        _scene = scene;
        _entity = entity;
        _typeName = typeName;
    }

    public string Name => "Remove " + _typeName;

    /// <exception cref="KeyNotFoundException">エンティティか、そのコンポーネントが無い。</exception>
    public void Do()
    {
        var entity = _scene.Find(_entity)
            ?? throw new KeyNotFoundException($"エンティティが無い: {_entity}");
        _index = entity.ComponentIndexOf(_typeName);
        _removed = entity.FindComponent(_typeName)
            ?? throw new KeyNotFoundException($"持っていないコンポーネント: {_typeName}");
        _scene.RemoveComponent(_entity, _typeName);
    }

    public void Undo()
    {
        if (_removed is null)
        {
            throw new InvalidOperationException("Do の前に Undo はできない");
        }
        _scene.AddComponent(_entity, _removed, _index);
    }
}
