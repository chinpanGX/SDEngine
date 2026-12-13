using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// 1 つのエンティティの親と、兄弟の中の位置を変える。
/// Unity と同じく、ワールドの位置・回転・拡大を保つよう、新しい親から見たローカルの Transform を計算し直して、
/// Transform の <c>localPosition</c>、<c>localRotation</c>、<c>localScale</c> に入れる。回転と不均一な拡大が重なって保てないときは、
/// 行列の分解（<see cref="Matrix4x4.Decompose"/>）で出る近い値にする。親が変わらないとき（兄弟の並べ替え）は、Transform に触らない。
/// Transform を持たないエンティティと親は、単位の Transform として扱う。
/// 親子の変更とローカルの Transform の変更は、1 つの変更のまとまり（<see cref="SceneDocument.BeginChangeGroup"/>）にする
/// （ランタイムへは 1 つの <c>Batch</c> で送る）。前の親、位置、ローカルの Transform を控えて、Undo で戻す。
/// </summary>
[EditorCommand("Reparent")]
public sealed class ReparentCommand : IUndoableCommand
{
    private static readonly string[] TransformFields = ["localPosition", "localRotation", "localScale"];

    private readonly SceneDocument _document;
    private readonly EntityId _id;
    private readonly EntityId? _newParent;
    private readonly int _newIndex;

    private EntityId? _oldParent;
    private int _oldIndex;
    private List<(string Path, JsonNode? Value)>? _oldFields;

    /// <param name="newIndex">移したあとの兄弟の中の位置（<see cref="SceneDocument.Reparent"/> と同じ。数より大きいときは末尾）。</param>
    public ReparentCommand(SceneDocument document, EntityId id, EntityId? newParent, int newIndex)
    {
        ArgumentNullException.ThrowIfNull(document);
        _document = document;
        _id = id;
        _newParent = newParent;
        _newIndex = newIndex;
    }

    public string Name => "Reparent";

    /// <exception cref="KeyNotFoundException">エンティティか親が無い。</exception>
    /// <exception cref="InvalidOperationException">親子が輪になる。</exception>
    public void Do()
    {
        var entity = _document.Find(_id) ?? throw new KeyNotFoundException($"エンティティが無い: {_id}");
        _oldParent = entity.Parent;
        _oldIndex = SiblingsOf(_oldParent).ToList().IndexOf(_id);

        List<(string Path, JsonNode? Value)>? newFields = null;
        _oldFields = null;
        if (_oldParent != _newParent && entity.FindComponent(TransformView.TypeName) is { } transform)
        {
            _oldFields = [.. TransformFields
                .Where(transform.Values.ContainsKey)
                .Select(name => (name, transform.Get(name)?.DeepClone()))];
            newFields = ComputeLocalFields(entity, transform);
        }

        using var group = _document.BeginChangeGroup();
        _document.Reparent(_id, _newParent, _newIndex);
        if (newFields is { Count: > 0 })
        {
            _document.SetFields(_id, TransformView.TypeName, newFields);
        }
    }

    public void Undo()
    {
        using var group = _document.BeginChangeGroup();
        _document.Reparent(_id, _oldParent, _oldIndex);
        if (_oldFields is { Count: > 0 })
        {
            _document.SetFields(_id, TransformView.TypeName, _oldFields);
        }
    }

    /// <summary>ワールドを保つ、新しい親から見たローカルの値。計算できないとき（親の拡大が 0 など）は null（ローカルの値を変えない）。</summary>
    private List<(string Path, JsonNode? Value)>? ComputeLocalFields(EntityData entity, ComponentData transform)
    {
        var world = LocalMatrix(entity) * WorldMatrix(entity.Parent);
        if (!Matrix4x4.Invert(WorldMatrix(_newParent), out var inverseParent))
        {
            return null;
        }
        if (!Matrix4x4.Decompose(world * inverseParent, out var scale, out var rotation, out var position))
        {
            return null;
        }

        var values = new Dictionary<string, JsonNode?>
        {
            ["localPosition"] = JsonVectors.Write(position.X, position.Y, position.Z),
            ["localRotation"] = JsonVectors.Write(rotation.X, rotation.Y, rotation.Z, rotation.W),
            ["localScale"] = JsonVectors.Write(scale.X, scale.Y, scale.Z),
        };
        return [.. TransformFields.Where(transform.Values.ContainsKey).Select(name => (name, values[name]))];
    }

    private IReadOnlyList<EntityId> SiblingsOf(EntityId? parent)
    {
        return parent is { } parentId ? _document.Find(parentId)!.Children : _document.Roots;
    }

    /// <summary>エンティティから根までのローカルの行列の積（子が先。行ベクトルの規約）。id が null なら単位行列。</summary>
    private Matrix4x4 WorldMatrix(EntityId? id)
    {
        var world = Matrix4x4.Identity;
        for (var current = id; current is { } currentId; current = _document.Find(currentId)?.Parent)
        {
            if (_document.Find(currentId) is { } data)
            {
                world *= LocalMatrix(data);
            }
        }
        return world;
    }

    // 回転は正規化して行列にする（ランタイムの ComposeLocalMatrix と同じ。Placement からも使う）。
    internal static Matrix4x4 LocalMatrix(EntityData entity)
    {
        if (entity.FindComponent(TransformView.TypeName) is not { } component)
        {
            return Matrix4x4.Identity;
        }
        var view = new TransformView(component);
        var rotation = view.LocalRotation;
        rotation = rotation.LengthSquared() > 0 ? Quaternion.Normalize(rotation) : Quaternion.Identity;
        return Matrix4x4.CreateScale(view.LocalScale)
            * Matrix4x4.CreateFromQuaternion(rotation)
            * Matrix4x4.CreateTranslation(view.LocalPosition);
    }
}
