using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>Blend Tree の子の行 1 つ。作るのは <see cref="BlendTreeInspectorViewModel"/> だけ。断った理由も、そちらに出る。</summary>
public sealed class BlendTreeChildRowViewModel : ObservableObject
{
    private readonly BlendTreeInspectorViewModel _tree;
    private readonly RelayCommand _moveUp;
    private readonly RelayCommand _moveDown;
    private AnimatorMotionReference? _motion;
    private string _motionName = string.Empty;
    private float _threshold;
    private float _x;
    private float _y;
    private float _speed;
    private bool _canEditThreshold;
    private bool _canEditSpeed;
    private bool _is1D;
    private int _count;

    internal BlendTreeChildRowViewModel(BlendTreeInspectorViewModel tree, int index)
    {
        _tree = tree;
        Index = index;
        _moveUp = new RelayCommand(() => _tree.MoveChild(Index, Index - 1), () => Index > 0);
        _moveDown = new RelayCommand(() => _tree.MoveChild(Index, Index + 1), () => Index + 1 < _count);
        RemoveCommand = new RelayCommand(() => _tree.RemoveChild(Index));
    }

    /// <summary>並びの位置。行が別の子を出すようになっても変わらない。</summary>
    public int Index { get; }

    /// <summary>空なら None。木なら木の名前。引けなければ Missing。</summary>
    public string MotionName
    {
        get => _motionName;
        private set => SetProperty(ref _motionName, value);
    }

    /// <summary>真ならしきい値、偽なら位置を使う。</summary>
    public bool Is1D
    {
        get => _is1D;
        private set => SetProperty(ref _is1D, value);
    }

    public float Threshold
    {
        get => _threshold;
        set
        {
            if (!value.Equals(_threshold))
            {
                _tree.SetThreshold(Index, value);
            }
            // 断られた値と、並べ直しで別の子の行になったあとの入力を、欄から消す。
            OnPropertyChanged();
        }
    }

    public bool CanEditThreshold
    {
        get => _canEditThreshold;
        private set => SetProperty(ref _canEditThreshold, value);
    }

    public float X
    {
        get => _x;
        set => SetPosition(new GraphPosition(value, _y), nameof(X));
    }

    public float Y
    {
        get => _y;
        set => SetPosition(new GraphPosition(_x, value), nameof(Y));
    }

    public float Speed
    {
        get => _speed;
        set
        {
            if (!value.Equals(_speed))
            {
                _tree.SetChild("Set Motion Speed", Index, child => child with { Speed = value });
            }
            OnPropertyChanged();
        }
    }

    /// <summary>クリップのときだけ真。木と空の子では、Speed を使わない。</summary>
    public bool CanEditSpeed
    {
        get => _canEditSpeed;
        private set => SetProperty(ref _canEditSpeed, value);
    }

    public IRelayCommand MoveUpCommand => _moveUp;

    public IRelayCommand MoveDownCommand => _moveDown;

    public IRelayCommand RemoveCommand { get; }

    public bool CanAcceptMotion(AssetDragData? data)
    {
        return AnimatorGraphInspectorViewModel.AcceptsMotion(data);
    }

    /// <summary>null で空にする。受けない種類なら、何もしない。</summary>
    public void AssignMotion(AssetDragData? data)
    {
        if (data is not null && !CanAcceptMotion(data))
        {
            return;
        }
        var motion = AnimatorGraphInspectorViewModel.ToMotion(data);
        if (motion != _motion)
        {
            _tree.SetMotion(Index, motion);
        }
    }

    public AssetPickerViewModel CreateMotionPicker()
    {
        return _tree.CreateMotionPicker(AssignMotion);
    }

    internal void Read(BlendTreeData tree, string motionName)
    {
        var child = tree.Children[Index];
        _motion = child.Motion;
        MotionName = motionName;
        Is1D = tree.Type == BlendTreeType.Simple1D;
        CanEditThreshold = Is1D && !tree.AutomaticThresholds;
        CanEditSpeed = child.Motion is { Guid.Length: > 0 };
        // 変わらない値は知らせない。ほかの編集で、入力中の文字が消えるため。
        SetProperty(ref _threshold, child.Threshold, nameof(Threshold));
        SetProperty(ref _x, child.Position.X, nameof(X));
        SetProperty(ref _y, child.Position.Y, nameof(Y));
        SetProperty(ref _speed, child.Speed, nameof(Speed));
        if (_count != tree.Children.Count)
        {
            _count = tree.Children.Count;
            _moveDown.NotifyCanExecuteChanged();
        }
    }

    private void SetPosition(GraphPosition position, string property)
    {
        if (!position.Equals(new GraphPosition(_x, _y)))
        {
            _tree.SetChild("Set Position", Index, child => child with { Position = position });
        }
        OnPropertyChanged(property);
    }
}
