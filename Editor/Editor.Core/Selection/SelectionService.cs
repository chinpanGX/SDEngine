using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Selection;

/// <summary>
/// 選ばれている <see cref="EntityId"/> の並びと、主の選択（FR-INS-01 の最小の形）。
/// Hierarchy、Scene View、Inspector が共有する。足し外し、範囲の選択、消えたエンティティの整理は FR-EDT-10 が足す。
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
}