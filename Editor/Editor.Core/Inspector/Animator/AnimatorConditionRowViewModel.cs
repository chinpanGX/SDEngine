using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>条件の行 1 つ。作るのは <see cref="AnimatorTransitionInspectorViewModel"/> だけ。断った理由も、そちらに出る。</summary>
public sealed class AnimatorConditionRowViewModel : ObservableObject
{
    private readonly AnimatorTransitionInspectorViewModel _transition;
    private AnimatorConditionData _condition = new(string.Empty, default, 0);
    private AnimatorParameterType? _type;
    private IReadOnlyList<string> _parameterNames = [];
    private IReadOnlyList<AnimatorConditionMode> _allowedModes = [];
    private IReadOnlyList<string> _parameters = [];
    private IReadOnlyList<string> _modes = [];
    private int _count;
    private bool _isReplacing;

    internal AnimatorConditionRowViewModel(AnimatorTransitionInspectorViewModel transition, int index)
    {
        _transition = transition;
        Index = index;
        MoveUpCommand = new RelayCommand(() => Move(-1));
        MoveDownCommand = new RelayCommand(() => Move(1));
        RemoveCommand = new RelayCommand(
            () => _transition.EditCondition("Delete Condition", (data, owner, at) => AnimatorControllerEdit.RemoveCondition(data, owner, at, Index)));
    }

    /// <summary>並びの位置。行が別の条件を出すようになっても変わらない。</summary>
    public int Index { get; }

    /// <summary>Controller のパラメータの名前。今の値が無いときだけ、最後にその名前と印を出す。</summary>
    public IReadOnlyList<string> Parameters => _parameters;

    public int ParameterIndex
    {
        get => _isReplacing ? -1
            : _type is null ? _parameterNames.Count
            : _parameterNames.TakeWhile(name => name != _condition.Parameter).Count();
        set
        {
            if (value < 0 || value >= _parameterNames.Count || value == ParameterIndex)
            {
                return;
            }
            var parameter = _parameterNames[value];
            if (parameter != _condition.Parameter)
            {
                _transition.EditCondition(
                    "Set Condition Parameter",
                    (data, owner, at) => AnimatorControllerEdit.SetConditionParameter(data, owner, at, Index, parameter));
            }
            OnPropertyChanged();
        }
    }

    /// <summary>比べ方の表示の文字。</summary>
    public IReadOnlyList<string> Modes => _modes;

    /// <summary>ファイルの比べ方が、パラメータの種類で使えなければ -1。</summary>
    public int ModeIndex
    {
        get => _isReplacing ? -1 : _allowedModes.ToList().IndexOf(_condition.Mode);
        set
        {
            if (value < 0 || value >= _allowedModes.Count || value == ModeIndex)
            {
                return;
            }
            SetCondition("Set Condition Mode", _condition with { Mode = _allowedModes[value] });
            OnPropertyChanged();
        }
    }

    public bool HasMode => _type is not (null or AnimatorParameterType.Trigger);

    /// <summary>Int では、小数を 0 の側へ切り捨てる。ファイルの値が小数でも、出すだけでは値を変えない。</summary>
    public float Threshold
    {
        get => Displayed(_condition.Threshold);
        set
        {
            var threshold = Displayed(value);
            if (!threshold.Equals(Threshold))
            {
                SetCondition("Set Condition Threshold", _condition with { Threshold = threshold });
            }
            // 断られた値と、切り捨てた小数を、欄から消す。
            OnPropertyChanged();
        }
    }

    public bool HasThreshold => _type is AnimatorParameterType.Float or AnimatorParameterType.Int;

    public bool IsInteger => _type is AnimatorParameterType.Int;

    public bool CanMoveUp => Index > 0;

    public bool CanMoveDown => Index + 1 < _count;

    public ICommand MoveUpCommand { get; }

    public ICommand MoveDownCommand { get; }

    public ICommand RemoveCommand { get; }

    internal void Read(AnimatorControllerData data, AnimatorConditionData condition, int count)
    {
        var threshold = Threshold;
        _condition = condition;
        _count = count;
        _type = data.Parameters.FirstOrDefault(parameter => parameter.Name == condition.Parameter)?.Type;
        _parameterNames = [.. data.Parameters.Select(parameter => parameter.Name)];
        _allowedModes = _type is { } type ? AnimatorControllerEdit.AllowedModes(type) : [];
        _isReplacing = true;
        if (AnimatorGraphInspectorViewModel.Replace(
            ref _parameters,
            _type is null ? [.. _parameterNames, condition.Parameter + AnimatorGraphInspectorViewModel.MissingMark] : _parameterNames))
        {
            OnPropertyChanged(nameof(Parameters));
        }
        if (AnimatorGraphInspectorViewModel.Replace(ref _modes, [.. _allowedModes.Select(ModeText)]))
        {
            OnPropertyChanged(nameof(Modes));
        }
        _isReplacing = false;
        // 選択肢を入れ替えると ComboBox の選択が外れるので、添字が同じでも読み直させる。
        OnPropertyChanged(nameof(ParameterIndex));
        OnPropertyChanged(nameof(ModeIndex));
        OnPropertyChanged(nameof(HasMode));
        OnPropertyChanged(nameof(HasThreshold));
        OnPropertyChanged(nameof(IsInteger));
        OnPropertyChanged(nameof(CanMoveDown));
        // 変わらないのに知らせると、ほかの編集の Undo で、入力中の文字が消える。
        if (!threshold.Equals(Threshold))
        {
            OnPropertyChanged(nameof(Threshold));
        }
    }

    private static string ModeText(AnimatorConditionMode mode)
    {
        return mode switch
        {
            AnimatorConditionMode.If => "true",
            AnimatorConditionMode.IfNot => "false",
            _ => mode.ToString(),
        };
    }

    // 0 を足すのは、-0.5 が -0 になり、ファイルに -0 と書かれるのを防ぐため。
    private float Displayed(float threshold)
    {
        return IsInteger ? MathF.Truncate(threshold) + 0f : threshold;
    }

    private void Move(int step)
    {
        _transition.EditCondition(
            "Reorder Conditions", (data, owner, at) => AnimatorControllerEdit.MoveCondition(data, owner, at, Index, Index + step));
    }

    private void SetCondition(string name, AnimatorConditionData condition)
    {
        _transition.EditCondition(name, (data, owner, at) => AnimatorControllerEdit.SetCondition(data, owner, at, Index, condition));
    }
}
