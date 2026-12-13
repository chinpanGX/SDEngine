using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// 1 つのエンティティの 1 つのコンポーネントの、複数のフィールドを、前の値から新しい値へ変える。
/// Inspector、ギズモ、リネームが使う。
/// フィールドの指定は <c>SceneDocument.SetFields</c> と同じ（フィールド名か、入れ子の値の道。"localPosition.0"）。
/// Prefab のインスタンスの中のエンティティなら、変えたフィールドを上書きに入れ、Undo で上書きも戻す。
/// 値は複製で持つ（呼んだ側が後で値を変えても、Undo の値は変わらない）。前の値は、<see cref="Do"/> の直前の値を複製して控える。
/// </summary>
[EditorCommand("SetFields")]
public sealed class SetFieldsCommand : IMergeableCommand
{
    private readonly SceneDocument _document;
    private readonly EntityId _entity;
    private readonly string _typeName;
    private List<(string Path, JsonNode? Value)> _newValues;
    private List<(string Path, JsonNode? Value)>? _oldValues;
    private PrefabOverrides.Snapshot? _overridesBefore;

    private SetFieldsCommand(SceneDocument document, EntityId entity, string typeName, List<(string Path, JsonNode? Value)> newValues)
    {
        _document = document;
        _entity = entity;
        _typeName = typeName;
        _newValues = newValues;
    }

    public string Name => "Set " + string.Join(", ", _newValues.Select(entry => entry.Path));

    public static SetFieldsCommand Create(
        SceneDocument document, EntityId entity, string typeName, params (string Path, JsonNode? Value)[] fields)
    {
        return new SetFieldsCommand(document, entity, typeName, [.. fields.Select(entry => (entry.Path, entry.Value?.DeepClone()))]);
    }

    /// <exception cref="KeyNotFoundException">エンティティ、コンポーネント、フィールドが無い（どのフィールドも変えない）。</exception>
    public void Do()
    {
        var entity = _document.Find(_entity);
        var component = entity?.FindComponent(_typeName)
            ?? throw new KeyNotFoundException($"エンティティかコンポーネントが無い: {_entity} {_typeName}");
        var old = new List<(string Path, JsonNode? Value)>();
        foreach (var (path, _) in _newValues)
        {
            if (!EditCommandBuilder.TryReadPath(component, path, out var value))
            {
                throw new KeyNotFoundException($"{_typeName} に無いフィールド: {path}");
            }
            old.Add((path, value?.DeepClone()));
        }
        _overridesBefore = PrefabOverrides.Track(
            entity,
            target =>
            {
                for (var index = 0; index < _newValues.Count; index++)
                {
                    PrefabOverrides.Record(target, _typeName, _newValues[index].Path, old[index].Value, _newValues[index].Value);
                }
            },
            () => _document.SetFields(_entity, _typeName, _newValues));
        _oldValues = old;
    }

    public void Undo()
    {
        if (_oldValues is null)
        {
            throw new InvalidOperationException("Do の前に Undo はできない");
        }
        _overridesBefore?.Restore();
        _document.SetFields(_entity, _typeName, _oldValues);
    }

    /// <summary>
    /// 同じ対象の同じフィールドの、続けての変更なら、このコマンドに取り込む（前の値はこのコマンドのまま、新しい値は
    /// <paramref name="next"/> のもの）。取り込めたとき真。<paramref name="next"/> は、このコマンドの <see cref="Do"/> のあとに実行済みであること。
    /// </summary>
    internal bool TryMerge(SetFieldsCommand next)
    {
        if (!ReferenceEquals(_document, next._document) || _entity != next._entity || _typeName != next._typeName
            || _newValues.Count != next._newValues.Count
            || !_newValues.Select(entry => entry.Path).SequenceEqual(next._newValues.Select(entry => entry.Path)))
        {
            return false;
        }
        _newValues = next._newValues;
        return true;
    }

    bool IMergeableCommand.TryMerge(IUndoableCommand next)
    {
        return next is SetFieldsCommand other && TryMerge(other);
    }
}
