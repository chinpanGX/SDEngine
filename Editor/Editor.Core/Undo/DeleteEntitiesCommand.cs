using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// 選んだエンティティを、子孫ごと消す。消す前に、子孫を含む全員のコンポーネント、親、兄弟の中の位置を写しておき、
/// Undo で同じ GUID のまま同じ場所に作り直す（削除しても GUID は再利用しない）。
/// 選んだものの中に親子が混ざっていたら、親の分だけで消す。複数を消しても 1 回の Undo で、ランタイムへは 1 つの <c>Batch</c> で送る（変更のまとまり）。
/// 写しは <see cref="Do"/> のたびに取り直す（Redo の前の状態は、Undo で戻した状態と同じ）。
/// </summary>
[EditorCommand("DeleteEntities")]
public sealed class DeleteEntitiesCommand : IUndoableCommand
{
    private readonly SceneDocument _document;
    private readonly IReadOnlyList<EntityId> _sources;
    private List<Removed>? _removed;

    private DeleteEntitiesCommand(SceneDocument document, IReadOnlyList<EntityId> sources)
    {
        _document = document;
        _sources = sources;
    }

    public string Name => "Delete";

    /// <param name="ids">消すエンティティ。無いもの、重なり、別の選んだものの子孫は捨てる。</param>
    /// <exception cref="ArgumentException">消せるエンティティが 1 つも無い。</exception>
    public static DeleteEntitiesCommand Create(SceneDocument document, IReadOnlyList<EntityId> ids)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(ids);
        var sources = HierarchyOrder.TopLevel(document, ids);
        return sources.Count == 0
            ? throw new ArgumentException("消せるエンティティが無い", nameof(ids))
            : new DeleteEntitiesCommand(document, sources);
    }

    /// <exception cref="KeyNotFoundException">エンティティが無い。</exception>
    public void Do()
    {
        var removed = new List<Removed>();
        foreach (var source in _sources)
        {
            _ = _document.Find(source) ?? throw new KeyNotFoundException($"エンティティが無い: {source}");
            Capture(source, removed);
        }
        using var group = _document.BeginChangeGroup();
        foreach (var source in _sources)
        {
            _document.DestroyEntity(source);
        }
        _removed = removed;
    }

    public void Undo()
    {
        if (_removed is null)
        {
            throw new InvalidOperationException("Do の前に Undo はできない");
        }
        // 親が先、兄弟は元の位置の小さい順に作ると、どの位置も元と同じになる（根の写しは、同じ親の中で位置の順に並んでいる）。
        using var group = _document.BeginChangeGroup();
        foreach (var entity in _removed)
        {
            _document.CreateEntity(entity.Id, entity.Parent, entity.Index, entity.Components.Select(component => component.Clone()));
        }
    }

    // 木を、親が先、兄弟は並びの順に写す。
    private void Capture(EntityId root, List<Removed> output)
    {
        var pending = new Stack<EntityId>();
        pending.Push(root);
        while (pending.Count > 0)
        {
            var entity = _document.Find(pending.Pop())!;
            var siblings = entity.Parent is { } parent ? _document.Find(parent)!.Children : _document.Roots;
            output.Add(new Removed(
                entity.Id, entity.Parent, siblings.ToList().IndexOf(entity.Id), [.. entity.Components.Select(component => component.Clone())]));
            foreach (var child in entity.Children.Reverse())
            {
                pending.Push(child);
            }
        }
    }

    private sealed record Removed(EntityId Id, EntityId? Parent, int Index, List<ComponentData> Components);
}
