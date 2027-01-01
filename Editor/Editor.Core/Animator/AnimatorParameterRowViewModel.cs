using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Animator;

/// <summary>Animator のパラメータの行 1 つ。</summary>
public sealed class AnimatorParameterRowViewModel : ObservableObject
{
    private readonly AnimatorWindowViewModel _owner;
    private string _name = string.Empty;
    private AnimatorParameterType _type;
    private double _number;
    private bool _bool;
    private bool _isRenaming;

    internal AnimatorParameterRowViewModel(AnimatorWindowViewModel owner)
    {
        _owner = owner;
    }

    public string Name
    {
        get => _name;
        private set
        {
            if (SetProperty(ref _name, value))
            {
                OnPropertyChanged(nameof(AutomationId));
            }
        }
    }

    /// <summary>UI Automation で行を探すための名前。</summary>
    public string AutomationId => $"Animator.Parameter.{Name}";

    public AnimatorParameterType Type
    {
        get => _type;
        private set
        {
            if (SetProperty(ref _type, value))
            {
                OnPropertyChanged(nameof(IsNumber));
                OnPropertyChanged(nameof(IsInteger));
                OnPropertyChanged(nameof(IsBool));
            }
        }
    }

    /// <summary>初めの値が数の欄（Float と Int）。偽なら、チェックボックス（Bool と Trigger）。</summary>
    public bool IsNumber => Type is AnimatorParameterType.Float or AnimatorParameterType.Int;

    public bool IsInteger => Type == AnimatorParameterType.Int;

    /// <summary>初めの値がチェックボックス（Bool と Trigger）。</summary>
    public bool IsBool => !IsNumber;

    public bool IsRenaming
    {
        get => _isRenaming;
        set => SetProperty(ref _isRenaming, value);
    }

    /// <summary>
    /// Float と Int の初めの値。ほかの種類では 0 で、書いても何もしない。Int は、0 の側へ切り捨てる。
    /// 断ったときと、切り捨てた値が今と同じときは、欄を今の値に戻すために、変更を知らせる。
    /// </summary>
    public double NumberValue
    {
        get => _number;
        set
        {
            if (!_owner.SetParameterNumber(this, value))
            {
                OnPropertyChanged();
            }
        }
    }

    /// <summary>Bool と Trigger の初めの値。ほかの種類では偽で、書いても何もしない。</summary>
    public bool BoolValue
    {
        get => _bool;
        set => _owner.SetParameterBool(this, value);
    }

    /// <summary>名前の入力を終えて、名前を変える。空なら前の名前のまま。同じ名前がほかにあれば、番号を付ける。</summary>
    public void CommitName(string text)
    {
        IsRenaming = false;
        _owner.RenameParameter(this, text);
    }

    internal void Read(AnimatorParameterData parameter)
    {
        Name = parameter.Name;
        Type = parameter.Type;
        SetProperty(
            ref _number,
            parameter.Type switch
            {
                AnimatorParameterType.Float => parameter.DefaultFloat,
                AnimatorParameterType.Int => parameter.DefaultInt,
                _ => 0,
            },
            nameof(NumberValue));
        SetProperty(
            ref _bool, parameter.Type is AnimatorParameterType.Bool or AnimatorParameterType.Trigger && parameter.DefaultBool, nameof(BoolValue));
    }
}
