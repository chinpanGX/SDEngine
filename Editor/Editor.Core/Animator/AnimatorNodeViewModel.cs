using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Animator;

public enum AnimatorNodeKind
{
    State,
    Entry,
    AnyState,
    Exit,
}

/// <summary>Animator の図の箱 1 つ。</summary>
public sealed class AnimatorNodeViewModel : ObservableObject
{
    private readonly AnimatorWindowViewModel _owner;
    private string _name = string.Empty;
    private double _x;
    private double _y;
    private bool _isDefault;
    private bool _isRenaming;
    private bool _isActive;
    private bool _isNext;
    private double? _progress;

    internal AnimatorNodeViewModel(AnimatorWindowViewModel owner, AnimatorNodeKind kind, long fileId)
    {
        _owner = owner;
        Kind = kind;
        FileId = fileId;
    }

    public AnimatorNodeKind Kind { get; }

    /// <summary>状態でなければ 0。</summary>
    public long FileId { get; }

    /// <summary>UI Automation で箱を探すための名前。</summary>
    public string AutomationId => Kind == AnimatorNodeKind.State ? $"Animator.Node.{FileId}" : $"Animator.Node.{Kind}";

    /// <summary>状態でなければ "Entry"、"Any State"、"Exit"。</summary>
    public string Name
    {
        get => _name;
        private set => SetProperty(ref _name, value);
    }

    /// <summary>箱の左上。図の座標。ドラッグ中に画面が書く。文書は変わらない。</summary>
    public double X
    {
        get => _x;
        set => SetProperty(ref _x, value);
    }

    public double Y
    {
        get => _y;
        set => SetProperty(ref _y, value);
    }

    public double Width => Kind == AnimatorNodeKind.State ? AnimatorGraphGeometry.StateWidth : AnimatorGraphGeometry.FixedNodeWidth;

    public double Height => Kind == AnimatorNodeKind.State ? AnimatorGraphGeometry.StateHeight : AnimatorGraphGeometry.FixedNodeHeight;

    public bool IsDefault
    {
        get => _isDefault;
        private set => SetProperty(ref _isDefault, value);
    }

    /// <summary>再生中の、今の状態。</summary>
    public bool IsActive
    {
        get => _isActive;
        private set
        {
            if (SetProperty(ref _isActive, value))
            {
                OnPropertyChanged(nameof(ItemStatus));
            }
        }
    }

    /// <summary>再生中の、遷移の行き先。同じ状態への遷移では、<see cref="IsActive"/> も真。</summary>
    public bool IsNext
    {
        get => _isNext;
        private set => SetProperty(ref _isNext, value);
    }

    /// <summary>進みの帯の長さ。0〜1。今の状態でも行き先でもなければ null で、帯を出さない。</summary>
    public double? Progress
    {
        get => _progress;
        private set
        {
            if (SetProperty(ref _progress, value))
            {
                OnPropertyChanged(nameof(ProgressWidth));
            }
        }
    }

    /// <summary>進みの帯の幅。図の座標。帯を出さないときは 0。</summary>
    public double ProgressWidth => Width * (Progress ?? 0);

    /// <summary>UI Automation で読む印。今の状態なら "Active"、ほかは空。</summary>
    public string ItemStatus => IsActive ? "Active" : string.Empty;

    /// <summary>状態でなければ、真にならない。</summary>
    public bool IsRenaming
    {
        get => _isRenaming;
        set => SetProperty(ref _isRenaming, value && Kind == AnimatorNodeKind.State);
    }

    /// <summary>名前の入力を終えて、名前を変える。空なら前の名前のまま。同じ名前がほかにあれば、番号を付ける。</summary>
    public void CommitName(string text)
    {
        IsRenaming = false;
        _owner.RenameState(this, text);
    }

    internal void ReadLive(bool isActive, bool isNext, double? progress)
    {
        IsActive = isActive;
        IsNext = isNext;
        Progress = progress;
    }

    internal void Read(string name, GraphPosition position, bool isDefault)
    {
        Name = name;
        X = position.X;
        Y = position.Y;
        IsDefault = isDefault;
    }
}
