using System.ComponentModel;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy パネルに出す <see cref="HierarchyViewModel"/> を、編集用と再生用で替える。
/// 再生中は実行中の木を出し、止めたら編集中のシーンに戻す。選択と開いた行は、同じエンティティがあれば引き継ぐ。
/// Prefab Mode のあいだは、編集用（開いた Prefab の中身）を出す。UI スレッドで使う。
/// </summary>
public sealed class PlayHierarchyView : ObservableObject, IDisposable
{
    private readonly HierarchyViewModel _edited;
    private readonly HierarchyViewModel _play;
    private readonly PlayHierarchyStore _store;
    private readonly SceneDocument _document;
    private readonly SelectionService _selection;
    private readonly PrefabStage? _stage;
    private readonly Dictionary<EntityId, bool> _playExpansion = [];
    private HierarchyViewModel _current;
    private List<EntityId> _selectionBeforePlay = [];
    // 再生用に 1 回でも替えたか（開閉を写し、選択を控えたか）。停止の処理で偽に戻す。
    private bool _started;
    // Prefab Mode をシーンまで閉じたあと、シーンの木（reset）が届くのを待っている。閉じた直後の再生用の木は、まだ Prefab の中身のため。
    private bool _waitingForScene;
    // Prefab Mode のあいだに止まった。停止の処理は、シーンまで閉じたときにする。
    private bool _stopPending;
    private bool _wasStageOpen;
    // 止めたときに、再生前の選択に戻すか。
    private bool _restoresSelection;
    // 真のあいだは、止めても _restoresSelection を決め直さない（Prefab Mode を閉じたときに保った値を使う）。
    private bool _keepsRestoreFlag;

    /// <param name="edited">編集用。ModelDrop、PrefabStage、PrefabExists を入れ終えたものを渡す（再生用に同じものを渡すため）。</param>
    public PlayHierarchyView(
        HierarchyViewModel edited, PlayHierarchyStore store, SceneDocument document, SelectionService selection, UndoStack undo)
    {
        ArgumentNullException.ThrowIfNull(edited);
        ArgumentNullException.ThrowIfNull(store);
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(selection);
        _edited = edited;
        _store = store;
        _document = document;
        _selection = selection;
        _stage = edited.PrefabStage;
        _play = new HierarchyViewModel(store.Document, selection, undo, store, document, _playExpansion)
        {
            ModelDrop = edited.ModelDrop,
            PrefabStage = edited.PrefabStage,
            PrefabExists = edited.PrefabExists,
        };
        _current = edited;
        _wasStageOpen = _stage?.IsOpen == true;
        _store.ShownChanged += OnShownChanged;
        _store.ResetApplied += OnResetApplied;
        _selection.Changed += OnSelectionChanged;
        if (_stage is not null)
        {
            _stage.PropertyChanged += OnStagePropertyChanged;
        }
    }

    /// <summary>いま画面に出すもの。</summary>
    public HierarchyViewModel Current => _current;

    public void Dispose()
    {
        _store.ShownChanged -= OnShownChanged;
        _store.ResetApplied -= OnResetApplied;
        _selection.Changed -= OnSelectionChanged;
        if (_stage is not null)
        {
            _stage.PropertyChanged -= OnStagePropertyChanged;
        }
        _play.Dispose();
    }

    private bool IsStageOpen => _stage?.IsOpen == true;

    private void OnShownChanged()
    {
        if (_store.IsShown)
        {
            UpdateCurrent();
            return;
        }
        _waitingForScene = false;
        UpdateCurrent();
        if (IsStageOpen)
        {
            // いまの行は Prefab の中身。選択と開閉は、シーンに戻ってから直す。
            _stopPending = true;
            return;
        }
        UpdateKeepsSelection();
        FinishStop();
    }

    private void OnResetApplied()
    {
        if (!_waitingForScene)
        {
            return;
        }
        _waitingForScene = false;
        UpdateKeepsSelection();
        UpdateCurrent();
    }

    private void OnStagePropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName != nameof(PrefabStage.IsOpen) || IsStageOpen == _wasStageOpen)
        {
            return;
        }
        _wasStageOpen = IsStageOpen;
        if (IsStageOpen)
        {
            UpdateKeepsSelection();
            UpdateCurrent();
            return;
        }
        // PrefabStage は、閉じるときに開く前の選択へ戻す。戻った選択が空なら、開く直前に決めた値を、次に選択が変わるまで保つ。
        _keepsRestoreFlag = _selection.Selected.Count == 0;
        if (!_keepsRestoreFlag)
        {
            DecideRestore();
        }
        if (_stopPending)
        {
            _stopPending = false;
            FinishStop();
        }
        _waitingForScene = _store.IsShown;
        UpdateKeepsSelection();
        UpdateCurrent();
    }

    private void OnSelectionChanged(object? sender, EventArgs e)
    {
        // Prefab Mode の開閉では、PrefabStage が自分で選択を空にする。利用者の操作ではないので、見ない。
        if (IsStageOpen || _wasStageOpen)
        {
            return;
        }
        _keepsRestoreFlag = false;
        DecideRestore();
    }

    // 利用者が自分で選択を空にしたときと、編集中のシーンのものを選んだときは、戻さない。
    private void DecideRestore()
    {
        _restoresSelection = _store.LostSelection
            || (_selection.Selected.Count > 0 && !_selection.Selected.Any(_document.Contains));
    }

    // 木の入れ替わり（Prefab の中身、シーンの作り直し）で、閉じたときに戻った選択を外さない。
    private void UpdateKeepsSelection()
    {
        _store.KeepsSelection = IsStageOpen || _waitingForScene;
    }

    private void UpdateCurrent()
    {
        var next = _store.IsShown && !IsStageOpen && !_waitingForScene ? _play : _edited;
        if (ReferenceEquals(next, _current))
        {
            return;
        }
        // 画面は、替わったあとの行しか見ないので、入力中の名前はここで確定する。
        _current.CommitEditing();
        next.SearchText = _current.SearchText;
        if (ReferenceEquals(next, _play) && !_started)
        {
            _started = true;
            _play.ApplyExpansion(ExpansionOf(_edited, _document.Entities().Select(entity => entity.Id)));
            _selectionBeforePlay = [.. _selection.Selected];
        }
        _current = next;
        OnPropertyChanged(nameof(Current));
    }

    private void FinishStop()
    {
        if (!_keepsRestoreFlag)
        {
            DecideRestore();
        }
        var wasStarted = _started;
        _started = false;
        if (wasStarted)
        {
            _edited.ApplyExpansion(_playExpansion.Where(pair => _document.Contains(pair.Key)).ToDictionary());
        }
        var remaining = _selection.Selected.Where(_document.Contains).ToList();
        if (remaining.Count == 0 && wasStarted && _restoresSelection)
        {
            remaining = [.. _selectionBeforePlay.Where(_document.Contains)];
        }
        _selectionBeforePlay = [];
        if (!remaining.SequenceEqual(_selection.Selected))
        {
            var primary = _selection.Primary is { } main && remaining.Contains(main)
                ? main
                : (remaining.Count > 0 ? remaining[^1] : (EntityId?)null);
            _selection.Set(remaining, primary);
        }
    }

    private static Dictionary<EntityId, bool> ExpansionOf(HierarchyViewModel hierarchy, IEnumerable<EntityId> ids)
    {
        var expansion = new Dictionary<EntityId, bool>();
        foreach (var id in ids)
        {
            if (hierarchy.FindRow(id) is { } row)
            {
                expansion[id] = row.IsExpanded;
            }
        }
        return expansion;
    }
}
