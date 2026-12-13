using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>Hierarchy で、落とす行に対する位置。</summary>
public enum DropPosition
{
    /// <summary>行の上。落とす行の前の兄弟になる。</summary>
    Above,

    /// <summary>行の中。落とす行の最後の子になる。</summary>
    Inside,

    /// <summary>行の下。落とす行の次の兄弟になる。</summary>
    Below,

    /// <summary>何も無い所。根の最後になる（落とす行は使わない）。</summary>
    Root,
}

/// <summary>
/// Hierarchy の中のドラッグ＆ドロップ。エンティティの親と、兄弟の中の位置を変える。
/// 自分自身と自分の子孫の中（と、その隣）へは落とせない。複数を落とすときは、選んだ順ではなく Hierarchy の上からの並び順を保ち、
/// 1 回の Undo にする（<see cref="CompositeCommand"/>）。選んだものの中に、別の選んだものの子孫があるときは、親と一緒に動くので、数えない。
/// 親子とローカルの Transform の変更は、1 つの変更のまとまりとして通知する（ランタイムへは 1 つの <c>Batch</c>）。
/// </summary>
public sealed class HierarchyDrop
{
    private readonly SceneDocument _document;
    private readonly UndoStack _undo;

    public HierarchyDrop(SceneDocument document, UndoStack undo)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(undo);
        _document = document;
        _undo = undo;
    }

    /// <summary>落とせるか。<paramref name="position"/> が <see cref="DropPosition.Root"/> のとき、<paramref name="target"/> は使わない。</summary>
    public bool CanDrop(IReadOnlyList<EntityId> sources, EntityId? target, DropPosition position)
    {
        ArgumentNullException.ThrowIfNull(sources);
        var movers = TopLevelSources(sources);
        if (movers.Count == 0)
        {
            return false;
        }
        if (position == DropPosition.Root)
        {
            return true;
        }
        if (target is not { } targetId || !_document.Contains(targetId))
        {
            return false;
        }
        return movers.All(mover => !IsSelfOrDescendant(targetId, mover));
    }

    /// <summary>
    /// 落とす。何も変わらないとき（落とせない、位置も親も同じ）は、Undo に積まず false を返す。
    /// </summary>
    public bool Drop(IReadOnlyList<EntityId> sources, EntityId? target, DropPosition position)
    {
        if (!CanDrop(sources, target, position))
        {
            return false;
        }
        var movers = TopLevelSources(sources);
        var anchor = position == DropPosition.Root ? null : target;
        EntityId? newParent = position switch
        {
            DropPosition.Inside => anchor,
            DropPosition.Root => null,
            _ => _document.Find(anchor!.Value)!.Parent,
        };

        // 落とし先の兄弟の並びを写して、1 つずつ入れた結果の位置を決める（実際の変更も、この順に行う）。
        var siblings = new List<EntityId>(newParent is { } parentId ? _document.Find(parentId)!.Children : _document.Roots);
        var commands = new List<IUndoableCommand>();
        var previous = anchor;
        foreach (var mover in movers)
        {
            var current = siblings.IndexOf(mover);
            siblings.Remove(mover);
            var index = position switch
            {
                DropPosition.Above => siblings.IndexOf(anchor!.Value),
                DropPosition.Below => siblings.IndexOf(previous!.Value) + 1,
                _ => siblings.Count,
            };
            siblings.Insert(index, mover);
            previous = mover;
            if (current != index)
            {
                commands.Add(new ReparentCommand(_document, mover, newParent, index));
            }
        }
        if (commands.Count == 0)
        {
            return false;
        }

        _undo.Execute(new GroupedCommand(_document, new CompositeCommand("Reparent", commands)));
        return true;
    }

    /// <summary>
    /// 重なりを除いて（別の選んだものの子孫は、親と一緒に動く）、Hierarchy の上からの並び順にしたもの。
    /// 存在しない ID は捨てる。
    /// </summary>
    private List<EntityId> TopLevelSources(IReadOnlyList<EntityId> sources)
    {
        var existing = sources.Where(_document.Contains).Distinct().ToList();
        var set = existing.ToHashSet();
        var top = existing.Where(id => !HasAncestorIn(id, set)).ToList();
        if (top.Count <= 1)
        {
            return top;
        }

        var order = new Dictionary<EntityId, int>();
        foreach (var entity in _document.Entities())
        {
            order[entity.Id] = order.Count;
        }
        return [.. top.OrderBy(id => order[id])];
    }

    private bool HasAncestorIn(EntityId id, HashSet<EntityId> set)
    {
        for (var ancestor = _document.Find(id)!.Parent; ancestor is { } current; ancestor = _document.Find(current)!.Parent)
        {
            if (set.Contains(current))
            {
                return true;
            }
        }
        return false;
    }

    private bool IsSelfOrDescendant(EntityId id, EntityId ancestor)
    {
        for (EntityId? current = id; current is { } currentId; current = _document.Find(currentId)!.Parent)
        {
            if (currentId == ancestor)
            {
                return true;
            }
        }
        return false;
    }

    /// <summary>
    /// Do と Undo の全体を 1 つの変更のまとまりにする（Redo も同じ）。ランタイムへの送信が、全部で 1 つの <c>Batch</c> になる。
    /// </summary>
    [EditorCommand("Hierarchy.Drop")]
    private sealed class GroupedCommand(SceneDocument document, IUndoableCommand inner) : IUndoableCommand
    {
        public string Name => inner.Name;

        public void Do()
        {
            using var group = document.BeginChangeGroup();
            inner.Do();
        }

        public void Undo()
        {
            using var group = document.BeginChangeGroup();
            inner.Undo();
        }
    }
}
