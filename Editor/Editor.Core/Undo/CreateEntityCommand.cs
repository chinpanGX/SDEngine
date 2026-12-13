using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// エンティティを 1 つ作る。GUID は呼ぶ側（エディタ）が発番して渡し、Undo のあとの Redo でも同じ GUID と、
/// 最初に渡したコンポーネントの値で作り直す。親の末尾の子（親が無ければ最上位の末尾）に入れる。
/// 作ったあとの編集は、Undo の履歴の上で先に Undo されるので、Redo の値には影響しない。
/// ランタイムへは、データの変更の通知から送信の仕組みが送る。
/// </summary>
[EditorCommand("CreateEntity")]
public sealed class CreateEntityCommand : IUndoableCommand
{
    private readonly SceneDocument _document;
    private readonly EntityId? _parent;
    private readonly string _name;
    private readonly List<ComponentData> _components;

    /// <param name="name">Undo の名前（Edit メニュー）に出す、作ったものの名前。</param>
    /// <param name="components">作るコンポーネント。この中の値を控えとして持つ（呼ぶ側が後で書き換えても影響しない）。</param>
    public CreateEntityCommand(SceneDocument document, EntityId id, EntityId? parent, string name, IReadOnlyList<ComponentData> components)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(name);
        ArgumentNullException.ThrowIfNull(components);
        _document = document;
        Id = id;
        _parent = parent;
        _name = name;
        _components = [.. components.Select(component => component.Clone())];
    }

    public EntityId Id { get; }

    public string Name => "Create " + _name;

    /// <exception cref="ArgumentException">同じ ID のエンティティがある。</exception>
    /// <exception cref="KeyNotFoundException">親が無い。</exception>
    public void Do()
    {
        _ = _document.CreateEntity(Id, _parent, int.MaxValue, _components.Select(component => component.Clone()));
    }

    public void Undo()
    {
        _document.DestroyEntity(Id);
    }
}
