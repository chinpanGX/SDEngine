using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>Animator Controller の状態 1 つの Inspector。状態は番号で覚える。</summary>
public sealed class AnimatorStateInspectorViewModel : AnimatorGraphInspectorViewModel
{
    private readonly long _state;
    private readonly AssetReferenceCatalog? _assets;
    private readonly Action<long>? _openBlendTree;
    private string _name = string.Empty;
    private AnimatorMotionReference? _motion;
    private string _motionName = None;
    private float _speed;
    private IReadOnlyList<string> _speedParameters = [];
    private IReadOnlyList<string?> _speedValues = [];
    private int _speedParameterIndex;
    private bool _loop;
    private bool _hasBlendTree;

    /// <param name="assets">Motion の名前を引く窓口。null のときは、名前の代わりに GUID を出す。</param>
    /// <param name="selectTransition">遷移の一覧で選んだ遷移を、図の選択にする。</param>
    /// <param name="openBlendTree">状態の番号を受けて、木の図を開く。</param>
    public AnimatorStateInspectorViewModel(
        AnimatorControllerDocument document, UndoStack undo, long state, AssetReferenceCatalog? assets,
        Action<TransitionOwner, long> selectTransition, Action<long>? openBlendTree = null)
        : base(document, undo)
    {
        _state = state;
        _assets = assets;
        _openBlendTree = openBlendTree;
        Transitions = new AnimatorTransitionListViewModel(document, undo, TransitionOwner.State(state), selectTransition);
        Reload();
    }

    /// <summary>空の文字は捨てる。ほかの状態と重なる名前には、番号を付ける。</summary>
    public string Name
    {
        get => _name;
        set
        {
            if (value.Length > 0 && value != _name)
            {
                var others = Document.Data.States.Where(state => state.FileId != _state).Select(state => state.Name);
                var name = AnimatorControllerEdit.MakeUniqueName(value, others);
                if (name != _name)
                {
                    EditState("Rename State", state => state with { Name = name });
                }
            }
            OnPropertyChanged();
        }
    }

    /// <summary>空なら None。木なら木の名前。引けなければ Missing。</summary>
    public string MotionName
    {
        get => _motionName;
        private set => SetProperty(ref _motionName, value);
    }

    /// <summary>Motion が木。無い木を指すものでは偽。</summary>
    public bool HasBlendTree
    {
        get => _hasBlendTree;
        private set => SetProperty(ref _hasBlendTree, value);
    }

    public float Speed
    {
        get => _speed;
        set
        {
            if (!value.Equals(_speed))
            {
                EditState("Set Speed", state => state with { Speed = value });
            }
            // 断られた値を、欄から消す。
            OnPropertyChanged();
        }
    }

    /// <summary>先頭は None。あとは Float のパラメータ。今の値が使えないときだけ、最後にそれを理由と一緒に出す。</summary>
    public IReadOnlyList<string> SpeedParameters => _speedParameters;

    public int SpeedParameterIndex
    {
        get => _speedParameterIndex;
        set
        {
            if (value < 0 || value >= _speedValues.Count || value == _speedParameterIndex)
            {
                return;
            }
            var parameter = _speedValues[value];
            EditState("Set Speed Parameter", state => state with { SpeedParameter = parameter });
            OnPropertyChanged();
        }
    }

    public bool Loop
    {
        get => _loop;
        set
        {
            if (value != _loop)
            {
                EditState("Set Loop", state => state with { Loop = value });
            }
        }
    }

    public AnimatorTransitionListViewModel Transitions { get; }

    protected override bool HasTarget => Document.Data.States.Any(state => state.FileId == _state);

    public bool CanAcceptMotion(AssetDragData? data)
    {
        return AcceptsMotion(data);
    }

    /// <summary>null で空にする。受けない種類なら、何もしない。</summary>
    public void AssignMotion(AssetDragData? data)
    {
        if (data is not null && !CanAcceptMotion(data))
        {
            return;
        }
        var motion = ToMotion(data);
        if (motion != _motion)
        {
            EditState("Set Motion", state => state with { Motion = motion });
        }
    }

    public AssetPickerViewModel CreateMotionPicker()
    {
        return AssetPickerViewModel.ForAssets(AssetTypeResolver.AnimationClip, _assets, AssignMotion);
    }

    /// <summary>Motion を新しい木に替えて、木の図を開く。再生中でも、パラメータが要れば足す。</summary>
    public void CreateBlendTree()
    {
        var newTree = Document.NewFileId();
        Edit("Create Blend Tree", data => BlendTreeEdit.Create(data, _state, newTree));
        OpenBlendTree();
    }

    public void OpenBlendTree()
    {
        _openBlendTree?.Invoke(_state);
    }

    public override void Dispose()
    {
        Transitions.Dispose();
        base.Dispose();
    }

    protected override void Refresh()
    {
        var data = Document.Data;
        var state = data.States.First(other => other.FileId == _state);
        SetProperty(ref _name, state.Name, nameof(Name));
        _motion = state.Motion;
        MotionName = MotionNameOf(data, _assets, state.Motion);
        HasBlendTree = BlendTreeEdit.TreeOf(data, state.Motion) is not null;
        SetProperty(ref _speed, state.Speed, nameof(Speed));
        SetProperty(ref _loop, state.Loop, nameof(Loop));

        List<string?> values = [null, .. data.Parameters.Where(parameter => parameter.Type == AnimatorParameterType.Float).Select(parameter => parameter.Name)];
        List<string> names = [None, .. values.Skip(1).Select(name => name!)];
        var index = values.IndexOf(state.SpeedParameter);
        if (index < 0)
        {
            index = values.Count;
            values.Add(state.SpeedParameter);
            var exists = data.Parameters.Any(parameter => parameter.Name == state.SpeedParameter);
            names.Add(state.SpeedParameter + (exists ? "（Float でない）" : MissingMark));
        }
        _speedValues = values;
        if (Replace(ref _speedParameters, names))
        {
            _speedParameterIndex = -1;
            OnPropertyChanged(nameof(SpeedParameters));
        }
        _speedParameterIndex = index;
        // 選択肢を入れ替えると ComboBox の選択が外れるので、添字が同じでも読み直させる。
        OnPropertyChanged(nameof(SpeedParameterIndex));
    }

    private void EditState(string name, Func<AnimatorStateData, AnimatorStateData> change)
    {
        Edit(name, data => AnimatorControllerEdit.SetState(data, _state, change));
    }
}
