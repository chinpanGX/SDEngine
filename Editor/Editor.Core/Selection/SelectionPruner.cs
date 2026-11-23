using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Selection;

/// <summary>
/// <see cref="SceneDocument"/> からエンティティが消えたとき（削除、Undo による作成の取り消し、全体の読み直し）、選択からも外す（FR-EDT-10）。
/// 主の選択が外れたら、残りの最後のものを主にする。UI スレッドで使う。
/// </summary>
public sealed class SelectionPruner : IDisposable
{
    private readonly SceneDocument _document;
    private readonly SelectionService _selection;

    public SelectionPruner(SceneDocument document, SelectionService selection)
    {
        _document = document;
        _selection = selection;
        _document.Changed += OnChanged;
    }

    public void Dispose()
    {
        _document.Changed -= OnChanged;
    }

    private void OnChanged(object? sender, SceneChangedEventArgs e)
    {
        if (!e.Changes.Any(change => change is EntityDestroyed or DocumentReplaced))
        {
            return;
        }
        var remaining = _selection.Selected.Where(_document.Contains).ToList();
        if (remaining.Count == _selection.Selected.Count)
        {
            return;
        }
        var primary = _selection.Primary is { } main && remaining.Contains(main)
            ? main
            : (remaining.Count > 0 ? remaining[^1] : (EntityId?)null);
        _selection.Set(remaining, primary);
    }
}