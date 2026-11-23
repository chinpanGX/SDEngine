using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Selection;

/// <summary>
/// 選ばれている <see cref="EntityId"/> の並びと、主の選択（FR-INS-01 の最小の形）。
/// Hierarchy、Scene View、Inspector が共有する（FR-EDT-10）。消えたエンティティの整理は <see cref="SelectionPruner"/>、ランタイムへの送信は <see cref="SelectionSync"/>。
/// </summary>
public sealed class SelectionService
{
    private IReadOnlyList<EntityId> _selected = [];
    private EntityId? _primary;

    /// <summary>中身（並び、または主）が変わったときに 1 回。同じ中身の <see cref="Set"/> では出さない。</summary>
    public event EventHandler? Changed;

    /// <summary>選ばれているエンティティ。選んだ順で、重ならない。</summary>
    public IReadOnlyList<EntityId> Selected => _selected;

    /// <summary>主の選択。選ばれていなければ null。</summary>
    public EntityId? Primary => _primary;

    /// <summary>選択を置き換える。ids の重なりは、最初の位置だけを残して捨てる。</summary>
    /// <param name="primary">ids の 1 つ、または null。</param>
    /// <exception cref="ArgumentException">primary が ids に無い。</exception>
    public void Set(IReadOnlyList<EntityId> ids, EntityId? primary)
    {
        var distinct = ids.Distinct().ToList();
        if (primary is { } main && !distinct.Contains(main))
        {
            throw new ArgumentException($"主の選択が選択に無い: {main}", nameof(primary));
        }
        if (distinct.SequenceEqual(_selected) && primary == _primary)
        {
            return;
        }
        _selected = distinct;
        _primary = primary;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>選択に足して、主にする。すでに選ばれていれば、主だけを移す。</summary>
    public void Add(EntityId id)
    {
        if (_selected.Contains(id))
        {
            Set(_selected, id);
            return;
        }
        Set([.. _selected, id], id);
    }

    /// <summary>選ばれていれば外し、無ければ足して主にする。主を外したら、残りの最後を主にする。</summary>
    public void Toggle(EntityId id)
    {
        if (!_selected.Contains(id))
        {
            Add(id);
            return;
        }
        var rest = _selected.Where(selected => selected != id).ToList();
        var primary = _primary == id ? (rest.Count > 0 ? rest[^1] : (EntityId?)null) : _primary;
        Set(rest, primary);
    }

    /// <summary>選択を空にする。すでに空なら何もしない。</summary>
    public void Clear()
    {
        Set([], null);
    }
}