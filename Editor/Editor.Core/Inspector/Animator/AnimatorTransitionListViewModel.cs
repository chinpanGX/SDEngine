using System.Collections.ObjectModel;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>1 つの持ち主から出る遷移の一覧。Any State と Entry では、これだけで Inspector になる。</summary>
public sealed class AnimatorTransitionListViewModel : AnimatorGraphInspectorViewModel
{
    private readonly TransitionOwner _owner;
    private readonly Action<TransitionOwner, long> _selectTransition;
    private AnimatorTransitionItem? _selectedItem;

    public AnimatorTransitionListViewModel(
        AnimatorControllerDocument document, UndoStack undo, TransitionOwner owner, Action<TransitionOwner, long> selectTransition)
        : base(document, undo)
    {
        _owner = owner;
        _selectTransition = selectTransition;
        Reload();
    }

    public ObservableCollection<AnimatorTransitionItem> Items { get; } = [];

    /// <summary>行を選ぶと、その遷移を図の選択にする。</summary>
    public AnimatorTransitionItem? SelectedItem
    {
        get => _selectedItem;
        set
        {
            if (SetProperty(ref _selectedItem, value) && value is not null)
            {
                _selectTransition(_owner, value.FileId);
            }
        }
    }

    protected override bool HasTarget =>
        _owner.IsAnyState || _owner.IsEntry || Document.Data.States.Any(state => state.FileId == _owner.FileId);

    /// <summary>「Idle → Walk」の形。</summary>
    internal static string TitleOf(AnimatorControllerData data, TransitionOwner owner, long? destination)
    {
        var target = destination is not { } state
            ? "Exit"
            : data.States.FirstOrDefault(other => other.FileId == state)?.Name ?? MissingMark;
        return $"{AnimatorControllerEdit.OwnerName(data, owner)} → {target}";
    }

    internal void Move(long fileId, int step)
    {
        Edit("Reorder Transitions", data =>
        {
            var index = AnimatorControllerEdit.TransitionIndex(data, _owner, fileId);
            return AnimatorControllerEdit.MoveTransition(data, _owner, index, index + step);
        });
    }

    internal void Remove(long fileId)
    {
        Edit("Delete Transition", data =>
            AnimatorControllerEdit.RemoveTransition(data, _owner, AnimatorControllerEdit.TransitionIndex(data, _owner, fileId)));
    }

    // 行は並びの位置ごとに使い続ける。作り直すと、行の中のボタンからフォーカスが外れるため。
    protected override void Refresh()
    {
        var data = Document.Data;
        var transitions = AnimatorControllerEdit.TransitionsOf(data, _owner);
        while (Items.Count > transitions.Count)
        {
            Items.RemoveAt(Items.Count - 1);
        }
        for (var i = 0; i < transitions.Count; i++)
        {
            var item = i < Items.Count ? Items[i] : new AnimatorTransitionItem(this, i);
            item.Read(transitions[i].FileId, TitleOf(data, _owner, transitions[i].Destination), transitions.Count);
            if (i == Items.Count)
            {
                Items.Add(item);
            }
        }
    }
}

/// <summary>一覧の行 1 つ。作るのは <see cref="AnimatorTransitionListViewModel"/> だけ。</summary>
public sealed class AnimatorTransitionItem : ObservableObject
{
    private long _fileId;
    private string _title = string.Empty;
    private bool _canMoveDown;

    internal AnimatorTransitionItem(AnimatorTransitionListViewModel list, int index)
    {
        Index = index;
        MoveUpCommand = new RelayCommand(() => list.Move(FileId, -1));
        MoveDownCommand = new RelayCommand(() => list.Move(FileId, 1));
        RemoveCommand = new RelayCommand(() => list.Remove(FileId));
    }

    /// <summary>並びの位置。行が別の遷移を出すようになっても変わらない。</summary>
    public int Index { get; }

    public long FileId
    {
        get => _fileId;
        private set => SetProperty(ref _fileId, value);
    }

    public string Title
    {
        get => _title;
        private set => SetProperty(ref _title, value);
    }

    public bool CanMoveUp => Index > 0;

    public bool CanMoveDown
    {
        get => _canMoveDown;
        private set => SetProperty(ref _canMoveDown, value);
    }

    public ICommand MoveUpCommand { get; }

    public ICommand MoveDownCommand { get; }

    public ICommand RemoveCommand { get; }

    internal void Read(long fileId, string title, int count)
    {
        FileId = fileId;
        Title = title;
        CanMoveDown = Index + 1 < count;
    }
}
